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

# The dll exports nothing of what is tested, so the sources of that are built once more
add_executable(FileListTests
        TestFileList.cpp
        ../FileList.cpp
        ../SumFileParser.cpp
        )

target_link_libraries(FileListTests PRIVATE
        Algorithms
        HashEngine
        NtFile
        SumFile
        )

target_compile_definitions(FileListTests PRIVATE
        UNICODE
        _UNICODE
        )

target_compile_options(FileListTests PRIVATE /EHsc)

target_precompile_headers(FileListTests PRIVATE ../stdafx.h)

# Not next to what gets installed
set_target_properties(FileListTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

add_test(NAME FileList COMMAND FileListTests)
