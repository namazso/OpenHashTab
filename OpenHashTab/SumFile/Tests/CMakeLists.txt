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

add_executable(SumFileTests
        Harness.cpp
        TestFind.cpp
        TestLimits.cpp
        TestOthers.cpp
        TestSums.cpp
        TestTables.cpp
        TestTools.cpp
        )

target_link_libraries(SumFileTests PRIVATE SumFile)

target_compile_options(SumFileTests PRIVATE /EHsc)

# Not next to what gets installed
set_target_properties(SumFileTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

add_test(NAME SumFile COMMAND SumFileTests)
