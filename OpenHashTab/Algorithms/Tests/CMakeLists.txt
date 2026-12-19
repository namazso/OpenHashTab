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

add_executable(AlgorithmsTests
        TestHashers.cpp
        TestVectors.cpp
        )

target_compile_options(AlgorithmsTests PRIVATE ${WARNING_OPTIONS})

target_link_libraries(AlgorithmsTests PRIVATE Algorithms WindowsFallbacks GTest::gtest_main)

gtest_discover_tests(AlgorithmsTests TEST_PREFIX Algorithms.)
