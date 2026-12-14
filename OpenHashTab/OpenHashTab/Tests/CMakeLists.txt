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

# Rebuild the tested units directly since the DLL doesn't export them.
add_executable(FileListTests
        TestFileList.cpp
        TestVerify.cpp
        ../FileList.cpp
        ../SumFileParser.cpp
        ../Verify.cpp
        )

target_link_libraries(FileListTests PRIVATE
        Algorithms
        HashEngine
        NtFile
        SumFile
        GTest::gtest_main
        )

target_compile_definitions(FileListTests PRIVATE
        UNICODE
        _UNICODE
        )

target_precompile_headers(FileListTests PRIVATE ../stdafx.h)

gtest_discover_tests(FileListTests)
