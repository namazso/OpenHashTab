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
// Generated from the keys of ../Localization/strings.json.
#include <StringIds.h>

#include <format>
#include <string>

// Returns the localized string (falling back to English). Never null; lives for the module's lifetime.
const wchar_t* GetString(StringId id);

// GetString() without accelerator mnemonics (e.g. '&' or "(&X)").
std::wstring GetPlainString(StringId id);

// Formats with a localized format string; Localization.cpp checks the argument types at compile time.
template <typename... Args>
std::wstring FormatString(StringId id, const Args&... args) {
  return std::vformat(GetString(id), std::make_wformat_args(args...));
}
