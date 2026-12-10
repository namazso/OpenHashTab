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

find_package(Git QUIET)

add_custom_target(UpdateVersion
        COMMAND "${CMAKE_COMMAND}"
        "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
        "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
        "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/Version.h.in"
        "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/Version.h"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/Version.cmake"
        BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/Version.h"
        COMMENT "Updating the version"
        VERBATIM
)

add_library(Version INTERFACE)

target_include_directories(Version INTERFACE ${CMAKE_CURRENT_BINARY_DIR})

add_dependencies(Version UpdateVersion)
