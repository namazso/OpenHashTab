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

// Precompiled header. Keep Windows/NT include order intact to avoid macro conflicts.

#ifndef STRICT
#define STRICT
#endif

#define NOMINMAX

#include <WinSDKVer.h>

// Windows 7
#define _WIN32_WINNT 0x0601

#include <SDKDDKVer.h>

#define ISOLATION_AWARE_ENABLED   1
#define SIDEBYSIDE_COMMONCONTROLS 1

#include <ntstatus.h>

#define WIN32_NO_STATUS

#include "resource.h"

// Windows
#include <Windows.h>

#include <winternl.h>

#include <windowsx.h>

#include <CommCtrl.h>
#include <oaidl.h>
#include <ocidl.h>
#include <Shlwapi.h>
#include <shobjidl.h>
#include <winhttp.h>
#include <WinUser.h>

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
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
