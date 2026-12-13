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
  // Valid hex digest sizes in bytes: 32-bit multiples (avoids plain numbers/dates) plus 33 for K12-264.
  constexpr bool IsDigestSize(size_t size) {
    return size >= 4 && size <= k_max_digest_size && (size % 4 == 0 || size == 33);
  }

  bool DecodeHex(const Text& text, Range range, Digest& digest);

  // RFC 4648, uniform case, optional padding.
  bool DecodeBase32(const Text& text, Range range, Digest& digest);

  // RFC 4648 standard or URL-safe alphabet; unpadded only for >= 32-byte digests.
  bool DecodeBase64(const Text& text, Range range, Digest& digest);

  bool DecodeDigest(const Text& text, Range range, Digest& digest);

  // Decodes a digest with an optional algorithm prefix (e.g. "sha256:<hex>", "sha256-<b64>", "XXH3_<hex>").
  bool DecodeToken(const Text& text, Range range, Algorithm& algorithm, Digest& digest);

  // Hex ignoring blanks and line breaks.
  bool DecodeWrappedHex(const Text& text, Range range, Digest& digest);

  // Accumulates hex in uniform 2-, 4-, or 8-digit groups across lines (e.g. gpg, certutil).
  class HexGroups {
    Digest _digest;
    uint16_t _digits{};
    uint16_t _groups{};
    uint16_t _group{};
    bool _uniform{true};

    void EndGroup(size_t digits);

  public:
    // Caller must validate range with IsHexGroups first.
    void Append(const Text& text, Range range);

    [[nodiscard]] bool Finish(Digest& digest) const;
  };

  // True if range contains only hex digits (at least one) and group separators (blanks, ':', '-').
  bool IsHexGroups(const Text& text, Range range);

  bool DecodeHexGroups(const Text& text, Range range, Digest& digest);

  // Matches case- and punctuation-insensitively; returns Algorithm::Unknown if not found.
  Algorithm FindAlgorithm(const Text& text, Range range);

  // True if digest.size matches algorithm (or the algorithm has no fixed size).
  bool Fits(Algorithm algorithm, const Digest& digest);

  // Classification of a property key or table column header.
  enum class Field : uint8_t {
    Other,
    Name,      // filename (preferred less than Path)
    Path,      // full file path
    Algorithm, // algorithm name for a Hash field
    Hash,      // generic hash value (algorithm specified elsewhere)
    Digest,    // hash value whose header names the algorithm (e.g. "SHA256")
  };

  struct FieldKind {
    Field field{};
    Algorithm algorithm{};
  };

  FieldKind ClassifyField(const Text& text, Range range);
} // namespace sumfile::detail
