//    Copyright 2019-2025 namazso <admin@namazso.eu>
//    This file is part of OpenHashTab.
//
//    OpenHashTab is free software: you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation, either version 3 of the License, or
//    (at your option) any later version.
//
//    OpenHashTab is distributed in the hope that it will be useful,
//    but WITHOUT ANY WARRANTY; without even the implied warranty of
//    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//    GNU General Public License for more details.
//
//    You should have received a copy of the GNU General Public License
//    along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.
#pragma once
#include <NtFile.h>

#include <vector>

// Runs the hash dialog as a standalone window until closed.
int RunStandaloneDialog(const std::vector<nt::Path>& paths, HWND parent, int show_cmd);

// rundll32 OpenHashTab.dll,StandaloneEntry <args>
extern "C" int APIENTRY StandaloneEntryW(
  _In_opt_ HWND parent,
  _In_ HINSTANCE instance,
  _In_ LPCWSTR command_line,
  _In_ int show_cmd
);
