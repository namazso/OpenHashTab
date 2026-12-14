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
#include <HashAlgorithm.h>
#include <HashEngine.h>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

struct ExpectedHash {
  std::vector<uint8_t> hash;
  // Explicit algorithm from the sumfile, or nullopt to match by digest length.
  std::optional<HashAlgorithm::Id> algorithm;
};

struct Verification {
  enum class Verdict : uint8_t {
    Unchecked, // No comparable expected hashes.
    Match,
    Mismatch,
  };

  HashAlgorithm::Selection matched{};
  // True if an expected hash didn't match any digest (ignores duplicates for already-matched algorithms).
  bool mismatched{};

  // Mismatch takes precedence over partial matches.
  [[nodiscard]] Verdict GetVerdict() const;

  bool operator==(const Verification&) const = default;
};

Verification Verify(const engine::Digests& digests, std::span<const ExpectedHash> expected);
