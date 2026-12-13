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
#include "SumFile.h"

#include <string_view>

namespace sumfile::detail {
  using Pos = size_t;

  struct Range {
    Pos begin{};
    Pos end{};

    [[nodiscard]] constexpr size_t Size() const { return end - begin; }

    [[nodiscard]] constexpr bool Empty() const { return begin == end; }
  };

  // Code-unit view over the input (bytes or 16-bit UTF-16 units).
  // All format syntax is ASCII; non-ASCII units (>= 0x80) only appear inside filenames.
  class Text {
    const uint8_t* _data{};
    size_t _size{};
    Encoding _encoding{};
    uint8_t _shift{}; // log2 of unit size (0 or 1)
    uint8_t _high{};  // high-byte offset within a 16-bit unit

  public:
    Text() = default;

    // Drops a trailing odd byte in UTF-16 input.
    Text(std::span<const uint8_t> bytes, Encoding encoding)
        : _data(bytes.data())
        , _size(bytes.size() >> (encoding != Encoding::Bytes))
        , _encoding(encoding)
        , _shift(encoding != Encoding::Bytes)
        , _high(encoding == Encoding::Utf16LE) {}

    [[nodiscard]] size_t Size() const { return _size; }

    [[nodiscard]] Encoding GetEncoding() const { return _encoding; }

    [[nodiscard]] bool IsWide() const { return _shift != 0; }

    [[nodiscard]] uint32_t operator[](Pos i) const {
      if (!_shift)
        return _data[i];
      const auto unit = _data + 2 * i;
      return static_cast<uint32_t>(unit[_high]) << 8 | unit[_high ^ 1];
    }

    [[nodiscard]] std::span<const uint8_t> Bytes(Range range) const {
      return {_data + (range.begin << _shift), range.Size() << _shift};
    }
  };

  constexpr bool IsBlank(uint32_t c) {
    return c == ' ' || c == '\t' || c == '\v' || c == '\f';
  }

  constexpr bool IsDigit(uint32_t c) {
    return c >= '0' && c <= '9';
  }

  constexpr bool IsUpper(uint32_t c) {
    return c >= 'A' && c <= 'Z';
  }

  constexpr bool IsLower(uint32_t c) {
    return c >= 'a' && c <= 'z';
  }

  constexpr bool IsAlpha(uint32_t c) {
    return IsUpper(c) || IsLower(c);
  }

  constexpr bool IsAlnum(uint32_t c) {
    return IsAlpha(c) || IsDigit(c);
  }

  constexpr uint32_t ToLower(uint32_t c) {
    return IsUpper(c) ? c + ('a' - 'A') : c;
  }

  constexpr int HexValue(uint32_t c) {
    if (IsDigit(c))
      return static_cast<int>(c - '0');
    const auto lower = c | 0x20;
    return lower >= 'a' && lower <= 'f' ? static_cast<int>(lower - 'a' + 10) : -1;
  }

  constexpr bool IsHex(uint32_t c) {
    return HexValue(c) >= 0;
  }

  inline Pos SkipBlanks(const Text& text, Pos i, Pos end) {
    while (i < end && IsBlank(text[i]))
      ++i;
    return i;
  }

  inline Pos SkipBlanksBack(const Text& text, Pos begin, Pos end) {
    while (end > begin && IsBlank(text[end - 1]))
      --end;
    return end;
  }

  inline Range Trim(const Text& text, Range range) {
    const auto begin = SkipBlanks(text, range.begin, range.end);
    return {begin, SkipBlanksBack(text, begin, range.end)};
  }

  inline Pos TokenEnd(const Text& text, Pos i, Pos end) {
    while (i < end && !IsBlank(text[i]))
      ++i;
    return i;
  }

  inline Pos TokenBegin(const Text& text, Pos begin, Pos end) {
    while (end > begin && !IsBlank(text[end - 1]))
      --end;
    return end;
  }

  inline Pos Find(const Text& text, Range range, uint32_t c) {
    auto i = range.begin;
    while (i < range.end && text[i] != c)
      ++i;
    return i;
  }

  inline bool StartsWith(const Text& text, Range range, std::string_view prefix) {
    if (range.Size() < prefix.size())
      return false;
    for (size_t i = 0; i < prefix.size(); ++i)
      if (text[range.begin + i] != static_cast<uint8_t>(prefix[i]))
        return false;
    return true;
  }

  inline bool EndsWith(const Text& text, Range range, std::string_view suffix) {
    return range.Size() >= suffix.size() && StartsWith(text, {range.end - suffix.size(), range.end}, suffix);
  }

  // prefix must be lowercase ASCII.
  inline bool StartsWithNoCase(const Text& text, Range range, std::string_view prefix) {
    if (range.Size() < prefix.size())
      return false;
    for (size_t i = 0; i < prefix.size(); ++i)
      if (ToLower(text[range.begin + i]) != static_cast<uint8_t>(prefix[i]))
        return false;
    return true;
  }

  inline bool EqualsNoCase(const Text& text, Range range, std::string_view lower) {
    return range.Size() == lower.size() && StartsWithNoCase(text, range, lower);
  }
} // namespace sumfile::detail
