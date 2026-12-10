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

add_executable(HashEngineTests
        Harness.cpp
        TestHashing.cpp
        TestListing.cpp
        TestModule.cpp
        TestPort.cpp
        TestSessions.cpp
        TestWorkers.cpp
        )

target_link_libraries(HashEngineTests PRIVATE HashEngine phnt)

target_compile_options(HashEngineTests PRIVATE /EHsc)

# Not next to what gets installed
set_target_properties(HashEngineTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

# An engine in a module, as the one of the shell extension is, for the tests to load and unload
add_library(HashEngineTestModule MODULE Module.cpp)

target_link_libraries(HashEngineTestModule PRIVATE HashEngine)

target_compile_options(HashEngineTestModule PRIVATE /EHsc)

set_target_properties(HashEngineTestModule PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        )

add_dependencies(HashEngineTests HashEngineTestModule)

add_test(NAME HashEngine COMMAND HashEngineTests)
