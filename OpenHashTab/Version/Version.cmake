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

if (GIT_EXECUTABLE)
    execute_process(
            COMMAND "${GIT_EXECUTABLE}" describe --tags --always --dirty
            WORKING_DIRECTORY "${SOURCE_DIR}"
            OUTPUT_VARIABLE OHT_VERSION
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
    )
endif ()
if (NOT OHT_VERSION)
    set(OHT_VERSION "(unknown)")
endif ()
if (OHT_VERSION MATCHES "^v?([0-9]+)[.]([0-9]+)[.]([0-9]+)")
    set(OHT_VERSION_MAJOR ${CMAKE_MATCH_1})
    set(OHT_VERSION_MINOR ${CMAKE_MATCH_2})
    set(OHT_VERSION_PATCH ${CMAKE_MATCH_3})
else ()
    set(OHT_VERSION_MAJOR 0)
    set(OHT_VERSION_MINOR 0)
    set(OHT_VERSION_PATCH 0)
endif ()
set(OHT_VERSION_NUMBER "${OHT_VERSION_MAJOR}.${OHT_VERSION_MINOR}.${OHT_VERSION_PATCH}")

configure_file("${INPUT}" "${OUTPUT}" @ONLY)
