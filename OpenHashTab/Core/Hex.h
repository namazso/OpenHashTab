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
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

template <typename Char>
std::basic_string<Char> HashBytesToString(std::span<const uint8_t> hash, bool upper = true) {
  const auto digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
  std::basic_string<Char> str;
  str.reserve(hash.size() * 2);
  for (const auto byte : hash) {
    str.push_back(static_cast<Char>(digits[byte >> 4]));
    str.push_back(static_cast<Char>(digits[byte & 0xF]));
  }
  return str;
}

// Parses hex byte pairs (allowing spaces between bytes); returns empty on invalid input.
template <typename Char>
std::vector<uint8_t> HashStringToBytes(std::basic_string_view<Char> str) {
  const auto digit = [](Char ch) -> int {
    if (ch >= '0' && ch <= '9')
      return ch - '0';
    if (ch >= 'a' && ch <= 'f')
      return ch - 'a' + 0xA;
    if (ch >= 'A' && ch <= 'F')
      return ch - 'A' + 0xA;
    return -1;
  };

  std::vector<uint8_t> res;
  size_t i = 0;
  while ((i = str.find_first_not_of(Char(' '), i)) != str.npos) {
    if (str.size() - i < 2)
      return {};
    const auto high = digit(str[i]);
    const auto low = digit(str[i + 1]);
    if (high < 0 || low < 0)
      return {};
    res.push_back(static_cast<uint8_t>(high << 4 | low));
    i += 2;
  }
  return res;
}
