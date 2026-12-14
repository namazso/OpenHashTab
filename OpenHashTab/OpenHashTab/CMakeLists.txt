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

add_library(OpenHashTab SHARED
        Coordinator.cpp
        Exporter.cpp
        FileList.cpp
        MainDialog.cpp
        OpenHashTab.cpp
        Settings.cpp
        SettingsDialog.cpp
        Standalone.cpp
        SumFileParser.cpp
        Verify.cpp
        https.cpp
        updatecheck.cpp
        utl.cpp
        virustotal.cpp
        OpenHashTab.rc
        )

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set_target_properties(OpenHashTab PROPERTIES OUTPUT_NAME "OpenHashTab64")
else()
        set_target_properties(OpenHashTab PROPERTIES OUTPUT_NAME "OpenHashTab32")
endif()

set_target_properties(OpenHashTab PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PACKAGED_OUTPUT_DIRECTORY})

target_link_libraries(OpenHashTab PRIVATE
        Algorithms
        HashEngine
        Json
        Localization
        NtFile
        SumFile
        Version
        delayimp.lib
        ntdll.lib
        winhttp.lib
        )

target_compile_definitions(OpenHashTab PRIVATE
        UNICODE
        _UNICODE
        _WINDLL
        )

target_link_options(OpenHashTab PRIVATE
        /EXPORT:DllCanUnloadNow
        /EXPORT:DllGetClassObject
        /EXPORT:StandaloneEntryW
        /DELAYLOAD:winhttp.dll
        # OpenHashTab.rc embeds the complete manifest
        /MANIFEST:NO
        )

target_precompile_headers(OpenHashTab PRIVATE stdafx.h)

add_subdirectory(Tests)
