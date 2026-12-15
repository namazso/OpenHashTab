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

#include <AlgorithmSelection.h>

using namespace test;

namespace {
  DigestSizes Sizes(std::initializer_list<size_t> sizes) {
    DigestSizes set;
    for (const auto size : sizes)
      set.Add(size);
    return set;
  }

  // The selection along with every algorithm that has digests of one of the sizes.
  HashAlgorithm::Selection WithSizes(HashAlgorithm::Selection selection, std::initializer_list<size_t> sizes) {
    for (const auto& algorithm : HashAlgorithm::All())
      if (std::ranges::find(sizes, algorithm.digest_size) != sizes.end())
        selection[algorithm.id] = true;
    return selection;
  }

  constexpr AutoenableOptions k_always{.if_none = false, .exclusive = false};
  constexpr AutoenableOptions k_if_none{.if_none = true, .exclusive = false};
  constexpr AutoenableOptions k_exclusive{.if_none = false, .exclusive = true};
  constexpr AutoenableOptions k_exclusive_if_none{.if_none = true, .exclusive = true};

  TEST(AlgorithmSelection, DigestSizes) {
    auto sizes = Sizes({16, 32, HashAlgorithm::k_max_digest_size, HashAlgorithm::k_max_digest_size + 1, 100000});
    EXPECT_TRUE(sizes.Contains(16) && sizes.Contains(32) && sizes.Contains(HashAlgorithm::k_max_digest_size)) << "sizes that were added";
    EXPECT_FALSE(sizes.Contains(20) || sizes.Contains(0)) << "sizes that were not";
    EXPECT_FALSE(sizes.Contains(HashAlgorithm::k_max_digest_size + 1) || sizes.Contains(100000)) << "sizes that no digest has";
    sizes.Remove(16);
    sizes.Remove(100000);
    EXPECT_TRUE(!sizes.Contains(16) && sizes.Contains(32)) << "a size that was removed";
  }

  TEST(AlgorithmSelection, EnableBySize) {
    const auto md5 = Selection({HashAlgorithm::Md5});
    auto algorithms = md5;
    EnableBySize(algorithms, Sizes({20, 32}));
    EXPECT_EQ(algorithms, WithSizes(md5, {20, 32})) << "all algorithms of the sizes, along with what there was";
    EXPECT_TRUE(algorithms[HashAlgorithm::Sha1] && algorithms[HashAlgorithm::Sha256] && algorithms[HashAlgorithm::Blake3]) << "of which there are several for a size";
    EXPECT_FALSE(algorithms[HashAlgorithm::Md4] || algorithms[HashAlgorithm::Sha512]) << "and none of another";

    algorithms = md5;
    EnableBySize(algorithms, Sizes({}));
    EXPECT_EQ(algorithms, md5) << "no sizes";
    EnableBySize(algorithms, Sizes({5, 1000}));
    EXPECT_EQ(algorithms, md5) << "sizes that no algorithm has";
  }

  TEST(AlgorithmSelection, Autoenable) {
    const auto enabled = Selection({HashAlgorithm::Md5, HashAlgorithm::Sha1});

    EXPECT_EQ(Autoenable(enabled, Sizes({32}), k_always), WithSizes(enabled, {32})) << "a size: all of its algorithms";
    EXPECT_EQ(Autoenable(enabled, Sizes({16}), k_always), WithSizes(enabled, {16})) << "a size of an enabled algorithm: the others of it too";
    EXPECT_EQ(Autoenable(enabled, Sizes({}), k_always), enabled) << "no sizes";
    EXPECT_EQ(Autoenable(enabled, Sizes({5}), k_always), enabled) << "a size that no algorithm has";

    EXPECT_EQ(Autoenable(enabled, Sizes({32}), k_if_none), WithSizes(enabled, {32})) << "if none: a size that no enabled algorithm has";
    EXPECT_EQ(Autoenable(enabled, Sizes({16}), k_if_none), enabled) << "if none: a size that an enabled algorithm has";
    EXPECT_EQ(Autoenable(enabled, Sizes({16, 32}), k_if_none), WithSizes(enabled, {32})) << "if none: one size of each";

    EXPECT_EQ(Autoenable(enabled, Sizes({32}), k_exclusive), WithSizes({}, {32})) << "exclusive: nothing but the algorithms of the size";
    EXPECT_EQ(Autoenable(enabled, Sizes({16, 32}), k_exclusive), WithSizes({}, {16, 32})) << "exclusive: sizes";
    EXPECT_EQ(Autoenable(enabled, Sizes({}), k_exclusive), enabled) << "exclusive: no sizes, so nothing to be left with";
    EXPECT_EQ(Autoenable(enabled, Sizes({5}), k_exclusive), enabled) << "exclusive: a size that no algorithm has";

    EXPECT_EQ(Autoenable(enabled, Sizes({16}), k_exclusive_if_none), enabled) << "exclusive, if none: nothing to enable, so nothing is disabled either";
    EXPECT_EQ(
      Autoenable(enabled, Sizes({16, 32}), k_exclusive_if_none),
      WithSizes(Selection({HashAlgorithm::Md5}), {32})
    ) << "exclusive, if none: what is enabled of a size stays as it is, other sizes go";
  }
} // namespace
