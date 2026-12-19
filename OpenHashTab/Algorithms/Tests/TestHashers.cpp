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
#include "Harness.h"

using namespace test;

namespace {
  std::string Content(size_t size) {
    std::string content(size, '\0');
    auto state = static_cast<uint32_t>(size) * 2654435761u + 1;
    for (auto& c : content) {
      state = state * 1664525 + 1013904223;
      c = static_cast<char>(state >> 24);
    }
    return content;
  }

  // Sizes around block boundaries plus large inputs to hit bulk fast paths.
  constexpr size_t k_sizes[] = {0, 1, 2, 3, 4, 7, 8, 9, 15, 16, 17, 31, 32, 33, 47, 48, 49, 55, 56, 57, 63, 64, 65, 111, 112, 113, 119, 120, 127, 128, 129, 143, 144, 145, 255, 256, 257, 1000, 4095, 4096, 5552, 5553, 16383, 16384, 16385, 40000, 70001, 300000, 1100003};

  TEST(Hashers, Table) {
    for (const auto& level : Levels())
      for (size_t i = 0; i < level.algorithms.size(); ++i) {
        const auto& algorithm = level.algorithms[i];
        EXPECT_EQ(algorithm.id, i) << level.name << ": table order doesn't match id";
        EXPECT_TRUE(algorithm.digest_size >= 4 && algorithm.digest_size <= HashAlgorithm::k_max_digest_size) << level.name << ": " << algorithm.name << " digest size out of range";
        EXPECT_FALSE(algorithm.extensions.empty()) << level.name << ": " << algorithm.name << " has no file extension";
      }
  }

  TEST(Hashers, Pieces) {
    static constexpr size_t k_single[] = {1};
    static constexpr size_t k_uneven[] = {1, 63, 3, 64, 129, 7, 1000, 65, 4096, 31, 20000, 5};
    for (const auto& level : Levels())
      for (const auto& algorithm : level.algorithms)
        for (const auto size : k_sizes) {
          const auto content = Content(size);
          const auto whole = Hash(algorithm, content);
          EXPECT_EQ(Hash(algorithm, content, k_uneven), whole) << level.name << ": " << algorithm.name << " (" << size << " bytes, uneven chunks)";
          if (size <= 4096)
            EXPECT_EQ(Hash(algorithm, content, k_single), whole) << level.name << ": " << algorithm.name << " (" << size << " bytes, 1 byte at a time)";
        }
  }

  TEST(Hashers, Levels) {
    const auto levels = Levels();
    for (const auto size : k_sizes) {
      const auto content = Content(size);
      for (const auto& level : levels)
        for (const auto& algorithm : level.algorithms)
          EXPECT_EQ(Hash(algorithm, content), Hash(levels.front().algorithms[algorithm.id], content)) << algorithm.name << " (" << size << " bytes): " << level.name << " != " << levels.front().name;
    }
  }
} // namespace
