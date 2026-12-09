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
#include "Text.h"

using namespace sumfile;
using namespace sumfile::detail;

namespace {
  // Of the shortest digest
  constexpr size_t k_min_digits = 8;

  constexpr bool IsWordChar(uint32_t c) {
    return IsAlnum(c) || c == '_';
  }

  struct Word {
    Pos end{};
    // Hex digits, an even number of them and the letters in one case, so that it may be bytes of a digest
    bool hex{true};
    bool lower{};
    bool upper{};
  };

  Word ReadWord(const Text& text, Pos begin) {
    Word word;
    for (word.end = begin; word.end < text.Size() && IsWordChar(text[word.end]); ++word.end) {
      const auto c = text[word.end];
      word.hex = word.hex && IsHex(c);
      word.lower = word.lower || IsLower(c);
      word.upper = word.upper || IsUpper(c);
    }
    word.hex = word.hex && (word.end - begin) % 2 == 0 && !(word.lower && word.upper);
    return word;
  }

  // Between two groups of a digest are spaces, or a colon or a dash if the groups are single bytes. Returns the end
  // of that if it is at i, otherwise i.
  Pos SkipGap(const Text& text, Pos i, size_t group_size) {
    auto next = i;
    while (next < text.Size() && text[next] == ' ')
      ++next;
    if (next == i && group_size == 2 && i < text.Size() && (text[i] == ':' || text[i] == '-'))
      ++next;
    return next;
  }
} // namespace

void sumfile::FindDigests(std::span<const uint8_t> data, Encoding encoding, DigestCallback* callback, void* context) {
  const Text text{data, encoding};

  // The range is groups and what is between them. Nothing is reported if that is more than a digest can be.
  const auto report = [&](Range range) {
    Digest digest;
    size_t digits = 0;
    for (auto i = range.begin; i < range.end; ++i) {
      const auto value = HexValue(text[i]);
      if (value < 0)
        continue;
      if (digits == 2 * k_max_digest_size)
        return;
      auto& byte = digest.bytes[digits / 2];
      byte = static_cast<uint8_t>(digits % 2 ? byte | value : value << 4);
      ++digits;
    }
    digest.size = static_cast<uint8_t>(digits / 2);
    callback(context, digest);
  };

  for (Pos i = 0; i < text.Size();) {
    if (!IsWordChar(text[i])) {
      ++i;
      continue;
    }
    const auto first = ReadWord(text, i);
    if (!first.hex) {
      i = first.end;
      continue;
    }

    // The groups of a digest are of one size and in one case. That mostly tells them from what is next to them:
    // another digest, or a word that happens to be made of hex digits.
    const auto group_size = first.end - i;
    Range run{i, first.end};
    size_t groups = 1;
    auto lower = first.lower;
    auto upper = first.upper;
    for (;;) {
      const auto next = SkipGap(text, run.end, group_size);
      if (next == run.end || next == text.Size() || !IsWordChar(text[next]))
        break;
      const auto word = ReadWord(text, next);
      if (!word.hex || word.end - next != group_size || (lower && word.upper) || (upper && word.lower))
        break;
      run.end = word.end;
      ++groups;
      lower = lower || word.lower;
      upper = upper || word.upper;
    }

    // Only the first word is given up on if the run is too short. One of the others may begin a run of groups
    // that could not go with it, as the digits in "ab 12 EF 01 23" do.
    if (groups * group_size < k_min_digits) {
      i = first.end;
      continue;
    }

    report(run);
    if (groups > 1 && group_size >= k_min_digits)
      for (auto begin = run.begin; begin < run.end; begin = SkipGap(text, begin + group_size, group_size))
        report({begin, begin + group_size});
    i = run.end;
  }
}
