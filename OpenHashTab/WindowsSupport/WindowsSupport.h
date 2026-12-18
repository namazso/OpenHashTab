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

// The only route to the Windows SDK and native API. Source files include this first; headers
// include neither this nor any SDK header and rely on their includer.

#define STRICT
#define UNICODE
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreserved-macro-identifier"
#define _UNICODE
#pragma clang diagnostic pop
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#define ISOLATION_AWARE_ENABLED   1
#define SIDEBYSIDE_COMMONCONTROLS 1

#define PHNT_VERSION PHNT_WINDOWS_7

#include <phnt_windows.h>

#include <phnt.h>

#include <windowsx.h>

#include <CommCtrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <oaidl.h>
#include <ocidl.h>
#include <shellapi.h>
#include <Shlwapi.h>
#include <ShObjIdl.h>
#include <Uxtheme.h>
#include <vssym32.h>
#include <winhttp.h>
#include <WinUser.h>
#include <wrl/client.h>
