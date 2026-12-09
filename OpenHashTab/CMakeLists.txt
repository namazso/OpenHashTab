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
        tiny-json
        URL https://github.com/rafagafe/tiny-json/archive/025cdde5f2574290d8b2a8524bc257db2829bb7c.tar.gz
        URL_HASH SHA256=af663dcb8a49f472be11864e22b55e6501b4b6bbe7f7b0d8a51a20cfa9b2a522
)

FetchContent_MakeAvailable(tiny-json)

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

add_subdirectory(NtFile)

add_subdirectory(SumFile)

add_subdirectory(Benchmark)

add_subdirectory(OpenHashTab)

add_subdirectory(StandaloneStub)
