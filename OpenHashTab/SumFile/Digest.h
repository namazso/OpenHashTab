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
#include "Text.h"

namespace sumfile::detail {
  // Sizes in bytes that hex digits are taken for a digest at. Whole 32 bit words rule out most numbers and
  // dates that are not one, 33 is K12-264.
  constexpr bool IsDigestSize(size_t size) {
    return size >= 4 && size <= k_max_digest_size && (size % 4 == 0 || size == 33);
  }

  bool DecodeHex(const Text& text, Range range, Digest& digest);

  // RFC 4648, in one case throughout, padded or not
  bool DecodeBase32(const Text& text, Range range, Digest& digest);

  // RFC 4648, of either alphabet. Padding can only be left out by the longer digests.
  bool DecodeBase64(const Text& text, Range range, Digest& digest);

  // A digest in whichever of the above it is
  bool DecodeDigest(const Text& text, Range range, Digest& digest);

  // A digest that may name its algorithm in front, as in "sha256:<hex>", "sha256-<base64>" or "XXH3_<hex>"
  bool DecodeToken(const Text& text, Range range, Algorithm& algorithm, Digest& digest);

  // Hex digits with the blanks and line breaks that a value wrapped over several lines has in it
  bool DecodeWrappedHex(const Text& text, Range range, Digest& digest);

  // Hex digits that may come in groups, as gpg and certutil print them, and over several lines. A group is 2, 4 or
  // 8 digits and all are of the same size, which keeps a digest next to a name in hex from being taken for one.
  class HexGroups {
    Digest _digest;
    uint16_t _digits{};
    uint16_t _groups{};
    uint16_t _group{};
    bool _uniform{true};

    void EndGroup(size_t digits);

  public:
    // Only for what IsHexGroups is true for
    void Append(const Text& text, Range range);

    [[nodiscard]] bool Finish(Digest& digest) const;
  };

  // Whether it is hex digits, at least one, and nothing else but what separates groups of them
  bool IsHexGroups(const Text& text, Range range);

  bool DecodeHexGroups(const Text& text, Range range, Digest& digest);

  // Algorithm::Unknown if it is not the name of one. Names are matched without regard to case and punctuation.
  Algorithm FindAlgorithm(const Text& text, Range range);

  // False if the algorithm is one with digests of another size
  bool Fits(Algorithm algorithm, const Digest& digest);

  // What a property or a column is, going by its name
  enum class Field : uint8_t {
    Other,
    Name,      // the file, possibly without where it is
    Path,      // the file with where it is
    Algorithm, // name of the algorithm that Hash is of
    Hash,      // digest of an algorithm that is named elsewhere, if at all
    Digest,    // digest of the algorithm the field is named after
  };

  struct FieldKind {
    Field field{};
    Algorithm algorithm{};
  };

  FieldKind ClassifyField(const Text& text, Range range);
} // namespace sumfile::detail
