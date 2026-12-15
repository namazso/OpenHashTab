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

add_executable(StandaloneStub StandaloneStub.cpp StandaloneStub.rc)

target_link_libraries(StandaloneStub PRIVATE OpenHashTab Version WindowsSupport)
target_link_options(StandaloneStub PRIVATE
        /subsystem:windows
        # StandaloneStub.rc embeds the complete manifest
        /MANIFEST:NO
        )

set_target_properties(StandaloneStub PROPERTIES OUTPUT_NAME "OpenHashTab")

set_target_properties(StandaloneStub PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PACKAGED_OUTPUT_DIRECTORY})
