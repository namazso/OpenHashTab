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

add_library(WindowsSupport INTERFACE)

target_include_directories(WindowsSupport INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(WindowsSupport INTERFACE phnt)

# ARM64 Windows already has all the APIs we shim here.
if (CMAKE_C_COMPILER_ARCHITECTURE_ID STREQUAL "ARM64")
    add_library(WindowsFallbacks INTERFACE)
else ()
    # OBJECT library so our fallback symbols beat the import libraries during linking.
    add_library(WindowsFallbacks OBJECT Fallbacks.cpp)

    target_link_libraries(WindowsFallbacks PRIVATE WindowsSupport)
endif ()
