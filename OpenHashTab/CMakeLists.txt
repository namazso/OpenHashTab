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

# Force UTF-8 for rc (see CMake #25012, LLVM #63426)
# https://gitlab.kitware.com/cmake/cmake/-/issues/25012
# https://github.com/llvm/llvm-project/issues/63426
set(CMAKE_RC_FLAGS "-C65001")

include(FetchContent)

# phnt isn't released standalone, so pin a System Informer commit.
FetchContent_Declare(
        phnt
        URL https://github.com/winsiderss/systeminformer/archive/25572e34946cda6ec0b58fcfc23278028e51cdba.tar.gz
        URL_HASH SHA256=fcd9b8fd9067da97059723b20531e2ae2b7897d0135955f869e5457de9f88bdb
        SOURCE_SUBDIR phnt
        EXCLUDE_FROM_ALL
        SYSTEM
)

FetchContent_Declare(
        tiny-json
        URL https://github.com/rafagafe/tiny-json/archive/025cdde5f2574290d8b2a8524bc257db2829bb7c.tar.gz
        URL_HASH SHA256=af663dcb8a49f472be11864e22b55e6501b4b6bbe7f7b0d8a51a20cfa9b2a522
)

FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/releases/download/v1.18.0/googletest-1.18.0.tar.gz
        URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
        EXCLUDE_FROM_ALL
        SYSTEM
)

set(BUILD_GMOCK OFF)
set(INSTALL_GTEST OFF)

FetchContent_MakeAvailable(phnt tiny-json googletest)

# GTest suites use global constructors and exit-time destructors.
target_compile_options(gtest INTERFACE -Wno-global-constructors -Wno-exit-time-destructors)

include(GoogleTest)

# Defer test discovery to ctest time so cross-builds don't try to execute target binaries.
set(CMAKE_GTEST_DISCOVER_TESTS_DISCOVERY_MODE PRE_TEST)

target_compile_definitions(phnt INTERFACE PHNT_VERSION=PHNT_WINDOWS_7)

add_library(tiny-json STATIC ${tiny-json_SOURCE_DIR}/tiny-json.c)
target_include_directories(tiny-json SYSTEM PUBLIC ${tiny-json_SOURCE_DIR})

set(WARNING_OPTIONS
        -Wall
        -Wpedantic
        -Wno-c++98-compat
        -Wno-c++98-compat-pedantic
        -Wno-pre-c++17-compat
        -Wno-unsafe-buffer-usage
        -Wno-old-style-cast
        -Wno-shadow-field-in-constructor
        -Wno-language-extension-token
        -Wno-ctad-maybe-unsupported
        -Wno-switch-default
        -Wno-padded
        -Wno-nrvo
        -Wno-lifetime-safety-suggestions
        -Wno-lifetime-safety-invalidation
)

add_subdirectory(Algorithms)

add_compile_options(
        ${WARNING_OPTIONS}
        $<$<CONFIG:Debug>:-fsanitize=undefined>
        $<$<CONFIG:Debug>:-fsanitize-trap>
)

add_subdirectory(Localization)

add_subdirectory(Version)

add_subdirectory(NtFile)

add_subdirectory(HashEngine)

add_subdirectory(SumFile)

add_subdirectory(Benchmark)

add_subdirectory(OpenHashTab)

add_subdirectory(StandaloneStub)
