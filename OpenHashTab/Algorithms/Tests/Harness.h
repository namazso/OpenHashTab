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
#include <Dispatch.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test {
  struct Level {
    const char* name;
    std::span<const HashAlgorithm, HashAlgorithm::k_count> algorithms;
  };

  // All ISA levels this CPU can run, up to the dispatched one.
  inline std::vector<Level> Levels() {
#if defined(_M_X64)
    static constexpr std::pair<const char*, const HashAlgorithm* (*)()> k_levels[] = {
      {"v1", get_algorithms_v1},
      {"v2", get_algorithms_v2},
      {"v3", get_algorithms_v3},
      {"v4", get_algorithms_v4},
    };
    std::vector<Level> levels;
    for (const auto& [name, get] : k_levels) {
      levels.push_back({
        name,
        std::span<const HashAlgorithm, HashAlgorithm::k_count>{get(), HashAlgorithm::k_count}
      });
      if (get() == HashAlgorithm::All().data())
        break;
    }
    return levels;
#else
    return {
      {"only", HashAlgorithm::All()}
    };
#endif
  }

  // Returns lowercase hex digest; when pieces is non-empty, feeds data in repeating chunk sizes.
  inline std::string Hash(const HashAlgorithm& algorithm, std::string_view data, std::span<const size_t> pieces = {}) {
    Hasher hasher{algorithm};
    if (pieces.empty())
      hasher.Update(data.data(), data.size());
    for (size_t offset = 0, i = 0; !pieces.empty() && offset < data.size(); ++i) {
      const auto size = std::min(pieces[i % pieces.size()], data.size() - offset);
      hasher.Update(data.data() + offset, size);
      offset += size;
    }

    uint8_t digest[HashAlgorithm::k_max_digest_size];
    hasher.Finish(digest);

    static constexpr char k_digits[] = "0123456789abcdef";
    std::string hex;
    for (const auto byte : std::span{digest, algorithm.digest_size}) {
      hex += k_digits[byte >> 4];
      hex += k_digits[byte & 15];
    }
    return hex;
  }
} // namespace test
