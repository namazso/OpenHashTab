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
  std::basic_string<Char> text;
  text.reserve(hash.size() * 2);
  for (const auto byte : hash) {
    text.push_back(static_cast<Char>(digits[byte >> 4]));
    text.push_back(static_cast<Char>(digits[byte & 0xF]));
  }
  return text;
}

// Parses hex byte pairs (allowing spaces between bytes); returns empty on invalid input.
template <typename Char>
std::vector<uint8_t> HashStringToBytes(std::basic_string_view<Char> text) {
  const auto digit = [](Char c) -> int {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 0xA;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 0xA;
    return -1;
  };

  std::vector<uint8_t> bytes;
  size_t i = 0;
  while ((i = text.find_first_not_of(Char(' '), i)) != text.npos) {
    if (text.size() - i < 2)
      return {};
    const auto high = digit(text[i]);
    const auto low = digit(text[i + 1]);
    if (high < 0 || low < 0)
      return {};
    bytes.push_back(static_cast<uint8_t>(high << 4 | low));
    i += 2;
  }
  return bytes;
}
