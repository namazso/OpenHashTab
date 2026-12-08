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

file(GLOB FILES CONFIGURE_DEPENDS *.cpp *.rc *.manifest)

configure_file(Version.h.in Version.h @ONLY)

add_library(OpenHashTab SHARED ${FILES})

target_include_directories(OpenHashTab PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set_target_properties(OpenHashTab PROPERTIES OUTPUT_NAME "OpenHashTab64")
else()
        set_target_properties(OpenHashTab PROPERTIES OUTPUT_NAME "OpenHashTab32")
endif()

target_link_libraries(OpenHashTab PRIVATE
        Localization
        LegacyAlgorithms
        ctre
        tiny-json
        delayimp.lib
        ntdll.lib
        winhttp.lib
        )

target_compile_definitions(OpenHashTab PRIVATE
        UNICODE
        _UNICODE
        _WINDLL
        )

target_compile_options(OpenHashTab PRIVATE
        /EHsc
        )

target_link_options(OpenHashTab PRIVATE
        /EXPORT:DllCanUnloadNow
        /EXPORT:DllGetClassObject
        /EXPORT:StandaloneEntryW
        /DELAYLOAD:winhttp.dll
        )

target_precompile_headers(OpenHashTab PRIVATE stdafx.h)
