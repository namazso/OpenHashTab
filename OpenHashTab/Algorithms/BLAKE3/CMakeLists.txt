set(CMAKE_C_STANDARD 11)

add_library(BLAKE3_${ALGORITHMS_LEVEL} OBJECT
        blake3_dispatch.c
        ${blake3_SOURCE_DIR}/c/blake3.c
        ${blake3_SOURCE_DIR}/c/blake3_portable.c
        )

if (ALGORITHMS_LEVEL STREQUAL "x86")
    target_sources(BLAKE3_${ALGORITHMS_LEVEL} PRIVATE ${blake3_SOURCE_DIR}/c/blake3_sse2.c)
elseif (ALGORITHMS_LEVEL STREQUAL "arm64")
    target_sources(BLAKE3_${ALGORITHMS_LEVEL} PRIVATE ${blake3_SOURCE_DIR}/c/blake3_neon.c)
endif ()

target_include_directories(BLAKE3_${ALGORITHMS_LEVEL} SYSTEM PUBLIC ${blake3_SOURCE_DIR}/c)

target_compile_definitions(BLAKE3_${ALGORITHMS_LEVEL} PUBLIC BLAKE3_USE_NEON)
