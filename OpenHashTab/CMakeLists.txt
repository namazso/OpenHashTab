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

# https://gitlab.kitware.com/cmake/cmake/-/issues/25012
# https://github.com/llvm/llvm-project/issues/63426
set(CMAKE_RC_FLAGS "-C65001")

include(FetchContent)

# phnt is a part of System Informer that is not released by itself, so this is a commit from master.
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

# Tests register themselves with the constructors of globals
target_compile_options(gtest INTERFACE -Wno-global-constructors)

include(GoogleTest)

# Finding the tests means running them, which the build can not do for every processor it builds for, so ctest
# does it before it runs them
set(CMAKE_GTEST_DISCOVER_TESTS_DISCOVERY_MODE PRE_TEST)

target_compile_definitions(phnt INTERFACE PHNT_VERSION=PHNT_WINDOWS_7)

add_library(tiny-json STATIC ${tiny-json_SOURCE_DIR}/tiny-json.c)
target_include_directories(tiny-json PUBLIC ${tiny-json_SOURCE_DIR})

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
