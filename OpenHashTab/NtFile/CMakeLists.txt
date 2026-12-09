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

FetchContent_MakeAvailable(phnt)

# Only what Windows 7 has is declared, so that using anything newer does not compile.
target_compile_definitions(phnt INTERFACE PHNT_VERSION=PHNT_WINDOWS_7)

add_library(NtFile STATIC
        File.cpp
        Path.cpp
        )

target_include_directories(NtFile PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(NtFile PRIVATE phnt PUBLIC ntdll.lib)

target_compile_options(NtFile PRIVATE /EHsc)

add_subdirectory(Tests)
