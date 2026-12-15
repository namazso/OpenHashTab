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

#include "Verify.h"

#include <algorithm>
#include <array>

Verification::Verdict Verification::GetVerdict() const {
  if (mismatched)
    return Verdict::Mismatch;
  return std::ranges::contains(matched, true) ? Verdict::Match : Verdict::Unchecked;
}

Verification Verify(const engine::Digests& digests, std::span<const ExpectedHash> expected) {
  Verification result;
  if (expected.empty())
    return result;

  // Cache spans since Digests::operator[] scans linearly.
  std::array<std::span<const uint8_t>, HashAlgorithm::k_count> digest_of;
  for (const auto& algorithm : HashAlgorithm::All())
    digest_of[algorithm.id] = digests[algorithm.id];

  const auto is_for = [&](const ExpectedHash& hash, HashAlgorithm::Id algorithm) {
    const auto digest = digest_of[algorithm];
    return !digest.empty() && digest.size() == hash.hash.size() && (!hash.algorithm || *hash.algorithm == algorithm);
  };

  for (const auto& algorithm : HashAlgorithm::All())
    result.matched[algorithm.id] = std::ranges::any_of(expected, [&](const ExpectedHash& hash) {
      return is_for(hash, algorithm.id) && std::ranges::equal(digest_of[algorithm.id], hash.hash);
    });

  result.mismatched = std::ranges::any_of(expected, [&](const ExpectedHash& hash) {
    auto compared = false;
    for (const auto& algorithm : HashAlgorithm::All()) {
      if (!is_for(hash, algorithm.id))
        continue;
      if (result.matched[algorithm.id])
        return false;
      compared = true;
    }
    return compared;
  });
  return result;
}
