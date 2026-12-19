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

#include "Harness.h"

#include <algorithm>
#include <memory>
#include <ostream>

void PrintTo(const Verification& verification, std::ostream* out) {
  *out << "matched {";
  for (const auto& algorithm : HashAlgorithm::All())
    if (verification.matched[algorithm.id])
      *out << ' ' << algorithm.name;
  *out << " }" << (verification.mismatched ? ", mismatched" : "");
}

namespace test {
  engine::Digests Digests(std::initializer_list<std::pair<HashAlgorithm::Id, uint8_t>> filled) {
    uint64_t stored = 0;
    size_t size = 0;
    for (const auto& [id, byte] : filled) {
      stored |= uint64_t{1} << id;
      size += HashAlgorithm::All()[id].digest_size;
    }

    // Digests expects bytes packed in HashAlgorithm::Id order.
    auto bytes = std::make_shared<uint8_t[]>(size);
    auto next = bytes.get();
    for (const auto& algorithm : HashAlgorithm::All())
      for (const auto& [id, byte] : filled)
        if (id == algorithm.id)
          next = std::fill_n(next, algorithm.digest_size, byte);
    return {stored, stored, std::move(bytes)};
  }

  std::string Hex(uint8_t byte, size_t size, bool upper) {
    const auto digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    std::string hex;
    for (size_t i = 0; i < size; ++i) {
      hex += digits[byte >> 4];
      hex += digits[byte & 0xF];
    }
    return hex;
  }

  Verification Matched(std::initializer_list<HashAlgorithm::Id> algorithms, bool mismatched) {
    Verification verification;
    verification.matched = Selection(algorithms);
    verification.mismatched = mismatched;
    return verification;
  }

  HashAlgorithm::Selection Selection(std::initializer_list<HashAlgorithm::Id> algorithms) {
    HashAlgorithm::Selection selection{};
    for (const auto id : algorithms)
      selection[id] = true;
    return selection;
  }
} // namespace test
