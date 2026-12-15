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
#include <WindowsSupport.h>

#include "Utf8.h"

std::wstring Utf8ToWide(std::string_view utf8) {
  const auto utf8_size = static_cast<int>(utf8.size());
  // MultiByteToWideChar returns 0 for empty input as well as errors.
  const auto size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), utf8_size, nullptr, 0);
  std::wstring wide;
  if (size > 0)
    wide.resize_and_overwrite(static_cast<size_t>(size), [&](wchar_t* buffer, size_t buffer_size) {
      return MultiByteToWideChar(CP_UTF8, 0, utf8.data(), utf8_size, buffer, static_cast<int>(buffer_size));
    });
  return wide;
}

std::string WideToUtf8(std::wstring_view wide) {
  const auto wide_size = static_cast<int>(wide.size());
  // WideCharToMultiByte returns 0 for empty input as well as errors.
  const auto size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_size, nullptr, 0, nullptr, nullptr);
  std::string utf8;
  if (size > 0)
    utf8.resize_and_overwrite(static_cast<size_t>(size), [&](char* buffer, size_t buffer_size) {
      return WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_size, buffer, static_cast<int>(buffer_size), nullptr, nullptr);
    });
  return utf8;
}
