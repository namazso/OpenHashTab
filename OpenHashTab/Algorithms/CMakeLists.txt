# Copyright 2019-2025 namazso <admin@namazso.eu>
# This file is part of OpenHashTab.
#
# OpenHashTab is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# OpenHashTab is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.

if (CMAKE_C_COMPILER_ARCHITECTURE_ID STREQUAL "X86")
    set(LEVELS x86)
elseif (CMAKE_C_COMPILER_ARCHITECTURE_ID MATCHES "^(x64|ARM64EC)$")
    set(LEVELS v1 v2 v3 v4)
    set(LEVEL_OPTIONS_v1 /clang:-march=x86-64)
    set(LEVEL_OPTIONS_v2 /clang:-march=x86-64-v2 /clang:-mtune=generic)
    set(LEVEL_OPTIONS_v3 /clang:-march=x86-64-v3)
    set(LEVEL_OPTIONS_v4 /clang:-march=x86-64-v4 /clang:-mno-gather)
elseif (CMAKE_C_COMPILER_ARCHITECTURE_ID STREQUAL "ARM64")
    set(LEVELS arm64)
else ()
    message(FATAL_ERROR "Unsupported architecture ${CMAKE_C_COMPILER_ARCHITECTURE_ID}")
endif ()

set(COMPONENTS
        XKCP
        xxHash
        BLAKE3
        firstparty
)

add_subdirectory(BoringSSL)

include(FetchContent)

# Fetch sources once; each component builds them per ISA level.
FetchContent_Declare(
        blake3
        URL https://github.com/BLAKE3-team/BLAKE3/archive/refs/tags/1.8.9.tar.gz
        URL_HASH SHA256=e5c4e4cc0cf38530aa34ed9db3579e0bcfb8a130029f724196a7e8ec9be69748
)

# XKCP doesn't publish releases, so pin a commit.
FetchContent_Declare(
        xkcp
        URL https://github.com/XKCP/XKCP/archive/d789b57c26dd7d5f628f7527c2bd006bc33b6a93.tar.gz
        URL_HASH SHA256=46089d678147f0abee156272d4cc75303b723176bf4e2edc32a3df84013f54e4
)

FetchContent_Declare(
        xxhash
        URL https://github.com/Cyan4973/xxHash/archive/refs/tags/v0.8.4.tar.gz
        URL_HASH SHA256=5738270935e7c3d38a79b3adf7c9692566ce7895a25f67de43ad52ab504acd32
)

FetchContent_MakeAvailable(blake3 xkcp xxhash)

add_library(Algorithms STATIC Dispatch.cpp)

target_include_directories(Algorithms PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(Algorithms PRIVATE crypto)

target_compile_options(Algorithms PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${WARNING_OPTIONS}>")

if ("v1" IN_LIST LEVELS)
    target_sources(Algorithms PRIVATE
            ${blake3_SOURCE_DIR}/c/blake3_sse2_x86-64_windows_gnu.S
            ${blake3_SOURCE_DIR}/c/blake3_sse41_x86-64_windows_gnu.S
            ${blake3_SOURCE_DIR}/c/blake3_avx2_x86-64_windows_gnu.S
            ${blake3_SOURCE_DIR}/c/blake3_avx512_x86-64_windows_gnu.S
    )
endif ()

get_filename_component(TOOLCHAIN_DIR "${CMAKE_C_COMPILER}" DIRECTORY)
find_program(LLVM_READOBJ llvm-readobj HINTS "${TOOLCHAIN_DIR}" REQUIRED)

separate_arguments(C_FLAGS NATIVE_COMMAND "${CMAKE_C_FLAGS}")
if (CMAKE_C_COMPILER_TARGET)
    list(PREPEND C_FLAGS "--target=${CMAKE_C_COMPILER_TARGET}")
endif ()

foreach (ALGORITHMS_LEVEL IN LISTS LEVELS)
    set(ENTRY "get_algorithms_${ALGORITHMS_LEVEL}")
    set(TARGETS "Hashers_${ALGORITHMS_LEVEL}")

    add_library(Hashers_${ALGORITHMS_LEVEL} OBJECT Hashers.cpp)
    target_compile_definitions(Hashers_${ALGORITHMS_LEVEL} PRIVATE "ALGORITHMS_ENTRY=${ENTRY}")
    target_compile_options(Hashers_${ALGORITHMS_LEVEL} PRIVATE ${WARNING_OPTIONS})
    target_link_libraries(Hashers_${ALGORITHMS_LEVEL} PRIVATE crypto)

    foreach (COMPONENT IN LISTS COMPONENTS)
        add_subdirectory(${COMPONENT} "${ALGORITHMS_LEVEL}/${COMPONENT}")
        target_link_libraries(Hashers_${ALGORITHMS_LEVEL} PRIVATE "${COMPONENT}_${ALGORITHMS_LEVEL}")
        list(APPEND TARGETS "${COMPONENT}_${ALGORITHMS_LEVEL}")
    endforeach ()

    set(OBJECTS "")
    foreach (TARGET IN LISTS TARGETS)
        target_compile_options(${TARGET} PRIVATE
                /GR-
                /GS-
                /EHs-c-
                /guard:cf,nochecks
                ${LEVEL_OPTIONS_${ALGORITHMS_LEVEL}}
        )
        target_compile_definitions(${TARGET} PRIVATE _NO_CRT_STDIO_INLINE=)
        list(APPEND OBJECTS "$<TARGET_OBJECTS:${TARGET}>")
    endforeach ()

    set(RESPONSE_FILE "${CMAKE_CURRENT_BINARY_DIR}/${ALGORITHMS_LEVEL}.rsp")
    set(BITCODE "${CMAKE_CURRENT_BINARY_DIR}/${ALGORITHMS_LEVEL}.bc")
    set(OBJECT "${CMAKE_CURRENT_BINARY_DIR}/${ALGORITHMS_LEVEL}.obj")

    file(GENERATE OUTPUT "${RESPONSE_FILE}" CONTENT "\"$<JOIN:${OBJECTS},\"\n\">\"\n")

    # Link each ISA level into one isolated object exporting only its entry point,
    # keeping higher-ISA instructions from leaking across levels.
    add_custom_command(
            OUTPUT "${BITCODE}"
            COMMAND "${CMAKE_LINKER}"
            /lldemit:llvm
            /dll
            /noentry
            /nodefaultlib
            /force:unresolved
            "/export:${ENTRY}"
            "/out:${BITCODE}"
            "@${RESPONSE_FILE}"
            DEPENDS ${OBJECTS} "${RESPONSE_FILE}"
            COMMENT "Merging ${ALGORITHMS_LEVEL} algorithms"
            VERBATIM
    )

    add_custom_command(
            OUTPUT "${OBJECT}"
            COMMAND "${CMAKE_C_COMPILER}" ${C_FLAGS} /c /O2 "${BITCODE}" "/Fo${OBJECT}"
            COMMAND "${CMAKE_COMMAND}"
            "-DLLVM_READOBJ=${LLVM_READOBJ}"
            "-DOBJECT=${OBJECT}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckInitializers.cmake"
            DEPENDS "${BITCODE}" "${CMAKE_CURRENT_SOURCE_DIR}/CheckInitializers.cmake"
            COMMENT "Compiling ${ALGORITHMS_LEVEL} algorithms"
            VERBATIM
    )

    target_sources(Algorithms PRIVATE "${OBJECT}")
endforeach ()

add_subdirectory(Tests)
