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

// Precompiled header. Keep Windows/NT/ATL include order intact to avoid macro conflicts.

#ifndef STRICT
#define STRICT
#endif

#define NOMINMAX

// Avoid clash with Windows SDK's Unknown identifier.
#define Unknown Unknown_FROM_WINDOWS

#include <WinSDKVer.h>

// Windows 7
#define _WIN32_WINNT 0x0601

#include <SDKDDKVer.h>

#define ISOLATION_AWARE_ENABLED   1
#define SIDEBYSIDE_COMMONCONTROLS 1

#include <ntstatus.h>

#define WIN32_NO_STATUS

// ATL
#define _ATL_APARTMENT_THREADED
#define _ATL_NO_AUTOMATIC_NAMESPACE
#define _ATL_CSTRING_EXPLICIT_CONSTRUCTORS
#define ATL_NO_ASSERT_ON_DESTROY_NONEXISTENT_WINDOW

#include "resource.h"

// Windows
#include <Windows.h>

#include <winternl.h>

#include <windowsx.h>

#include <atlbase.h>
#include <atlcom.h>
#include <atlctl.h>
#include <CommCtrl.h>
#include <oaidl.h>
#include <ocidl.h>
#include <shobjidl.h>
#include <VersionHelpers.h>
#include <winhttp.h>
#include <WinUser.h>

#undef Unknown

#include <NtFile.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cctype>
#include <charconv>
#include <concepts>
#include <cstdint>
#include <deque>
#include <expected>
#include <format>
#include <future>
#include <iterator>
#include <memory>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

EXTERN_C const IID LIBID_OpenHashTabLib;
EXTERN_C const IID IID_IOpenHashTabShlExt;
EXTERN_C const IID CLSID_OpenHashTabShlExt;

// Redefine CONTAINING_RECORD to preserve cv-qualifiers via std::add_pointer_t.
#undef CONTAINING_RECORD
#define CONTAINING_RECORD(address, type, field) \
  ((std::add_pointer_t<type>)((ULONG_PTR)(address) - offsetof(type, field)))
