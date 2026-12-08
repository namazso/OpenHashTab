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

FetchContent_Declare(
        ctre
        URL https://github.com/hanickadot/compile-time-regular-expressions/archive/e34c26ba149b9fd9c34aa0f678e39739641a0d1e.tar.gz
        URL_HASH SHA256=2bf1482da366c7f0461e5cbbdb7a65474cdefe0eb7f8d994c6d79121f09e1806
        EXCLUDE_FROM_ALL
        SYSTEM
)

FetchContent_Declare(
        concurrentqueue
        URL https://github.com/cameron314/concurrentqueue/archive/a989e7e55335ffb231be81bf8575b89fb392c6e3.tar.gz
        URL_HASH SHA256=4016e89548f64bfc04e910d4f960fcab88708aef1d1b6656c761dc596fc6b5a5
        EXCLUDE_FROM_ALL
        SYSTEM
)

FetchContent_Declare(
        tiny-json
        URL https://github.com/rafagafe/tiny-json/archive/025cdde5f2574290d8b2a8524bc257db2829bb7c.tar.gz
        URL_HASH SHA256=af663dcb8a49f472be11864e22b55e6501b4b6bbe7f7b0d8a51a20cfa9b2a522
)

set(CTRE_BUILD_TESTS OFF)
set(CTRE_BUILD_PACKAGE OFF)

FetchContent_MakeAvailable(ctre concurrentqueue tiny-json)

add_library(tiny-json STATIC ${tiny-json_SOURCE_DIR}/tiny-json.c)
target_include_directories(tiny-json PUBLIC ${tiny-json_SOURCE_DIR})

add_compile_options(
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
        $<$<CONFIG:Debug>:-fsanitize=undefined>
        $<$<CONFIG:Debug>:-fsanitize-trap>
)

add_subdirectory(Localization)

add_subdirectory(LegacyAlgorithms)

add_subdirectory(Benchmark)

add_subdirectory(OpenHashTab)

add_subdirectory(StandaloneStub)
