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

cmake_minimum_required(VERSION 3.28)

find_package(Git QUIET)
if (Git_FOUND)
    execute_process(
            COMMAND "${GIT_EXECUTABLE}" describe --tags --always --dirty
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            OUTPUT_VARIABLE OHT_VERSION
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
    )
endif ()
if (NOT OHT_VERSION)
    set(OHT_VERSION "(unknown)")
endif ()
if (OHT_VERSION MATCHES "^v?([0-9]+[.][0-9]+[.][0-9]+)")
    set(OHT_VERSION_NUMBER ${CMAKE_MATCH_1})
else ()
    set(OHT_VERSION_NUMBER 0.0.0)
endif ()

project(OpenHashTab VERSION ${OHT_VERSION_NUMBER} LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_options(
        "$<$<COMPILE_LANGUAGE:C,CXX>:-flto;/guard:cf;/Zi>"
)

add_link_options(
        /BREPRO
        /PDBALTPATH:%_PDB%
        /FILEALIGN:0x1000
        /cetcompat
        /guard:cf
        /OPT:REF
        /OPT:ICF=10
        /DEBUG
)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

add_subdirectory(Algorithms)

add_subdirectory(OpenHashTab)
