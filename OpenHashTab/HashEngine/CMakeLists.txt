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

# The switches are over all values of an enum instead, so that the compiler tells when one is missing
add_compile_options(-Wno-switch-default)

add_library(HashEngine STATIC
        Device.cpp
        Engine.cpp
        File.cpp
        Resolver.cpp
        Root.cpp
        Session.cpp
        )

target_include_directories(HashEngine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(HashEngine PRIVATE phnt PUBLIC Algorithms NtFile ntdll.lib)

target_compile_options(HashEngine PRIVATE /EHsc)

add_subdirectory(Tests)

add_subdirectory(Benchmark)
