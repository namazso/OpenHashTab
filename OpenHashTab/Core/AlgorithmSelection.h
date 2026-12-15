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

#include <bitset>
#include <cstddef>

// Set of digest lengths (in bytes) seen for unnamed hashes.
class DigestSizes {
  std::bitset<HashAlgorithm::k_max_digest_size + 1> _sizes;

public:
  // Out-of-range sizes are ignored.
  void Add(size_t size) {
    if (size < _sizes.size())
      _sizes.set(size);
  }

  void Remove(size_t size) {
    if (size < _sizes.size())
      _sizes.reset(size);
  }

  [[nodiscard]] bool Contains(size_t size) const { return size < _sizes.size() && _sizes.test(size); }
};

// Enables all algorithms whose digest size is in sizes.
void EnableBySize(HashAlgorithm::Selection& algorithms, const DigestSizes& sizes);

struct AutoenableOptions {
  // Skip sizes that already have an enabled algorithm.
  bool if_none{};
  // Disable algorithms whose digest size wasn't found.
  bool exclusive{};
};

// Auto-enables algorithms matching found digest sizes (e.g. from the clipboard).
// No-op (even with exclusive) if nothing new would be enabled.
[[nodiscard]] HashAlgorithm::Selection Autoenable(
  HashAlgorithm::Selection algorithms,
  const DigestSizes& found,
  const AutoenableOptions& options
);
