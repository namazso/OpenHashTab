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
#include "../Verify.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <initializer_list>
#include <memory>
#include <ostream>
#include <utility>

// GTest printer (ADL).
void PrintTo(const Verification& verification, std::ostream* out);

void PrintTo(const Verification& verification, std::ostream* out) {
  *out << "matched {";
  for (const auto& algorithm : HashAlgorithm::All())
    if (verification.matched[algorithm.id])
      *out << ' ' << algorithm.name;
  *out << " }" << (verification.mismatched ? ", mismatched" : "");
}

namespace {
  using Verdict = Verification::Verdict;

  // Builds Digests filled with one repeated byte per algorithm.
  engine::Digests Digests(std::initializer_list<std::pair<HashAlgorithm::Id, uint8_t>> filled) {
    uint32_t stored = 0;
    size_t size = 0;
    for (const auto& [id, byte] : filled) {
      stored |= 1u << id;
      size += HashAlgorithm::All()[id].digest_size;
    }

    auto bytes = std::make_shared<uint8_t[]>(size);
    auto next = bytes.get();
    for (const auto& algorithm : HashAlgorithm::All())
      for (const auto& [id, byte] : filled)
        if (id == algorithm.id)
          next = std::fill_n(next, algorithm.digest_size, byte);
    return {stored, stored, std::move(bytes)};
  }

  ExpectedHash Expected(size_t size, uint8_t byte, std::optional<HashAlgorithm::Id> algorithm = {}) {
    return {std::vector<uint8_t>(size, byte), algorithm};
  }

  Verification Matched(std::initializer_list<HashAlgorithm::Id> algorithms, bool mismatched = false) {
    Verification verification;
    for (const auto id : algorithms)
      verification.matched[id] = true;
    verification.mismatched = mismatched;
    return verification;
  }

  void Check(
    const char* what,
    const engine::Digests& digests,
    std::initializer_list<ExpectedHash> expected,
    const Verification& wanted,
    Verdict verdict
  ) {
    const auto verification = Verify(digests, expected);
    EXPECT_EQ(verification, wanted) << what;
    EXPECT_EQ(verification.GetVerdict(), verdict) << what;
  }

  const auto k_digests = Digests({
    {   HashAlgorithm::Md5, 0xA1},
    {  HashAlgorithm::Sha1, 0xB2},
    {HashAlgorithm::Sha256, 0xC3},
    {HashAlgorithm::Blake3, 0xD4},
  });

  TEST(Verify, Unchecked) {
    Check("nothing expected", k_digests, {}, {}, Verdict::Unchecked);
    Check("no digests", {}, {Expected(16, 0xA1)}, {}, Verdict::Unchecked);
    Check("hash of a size no digest has", k_digests, {Expected(64, 0xA1)}, {}, Verdict::Unchecked);
    Check("hash of an algorithm that was not hashed with", k_digests, {Expected(32, 0xC3, HashAlgorithm::Sha3_256)}, {}, Verdict::Unchecked);
    Check("hash of the size of no algorithm", k_digests, {Expected(0, 0)}, {}, Verdict::Unchecked);
  }

  TEST(Verify, Match) {
    Check("hash", k_digests, {Expected(16, 0xA1)}, Matched({HashAlgorithm::Md5}), Verdict::Match);
    Check("hash that names the algorithm", k_digests, {Expected(20, 0xB2, HashAlgorithm::Sha1)}, Matched({HashAlgorithm::Sha1}), Verdict::Match);
    Check("hash that is of one of the algorithms of its size", k_digests, {Expected(32, 0xD4)}, Matched({HashAlgorithm::Blake3}), Verdict::Match);
    Check(
      "hashes of several algorithms",
      k_digests,
      {Expected(16, 0xA1), Expected(32, 0xC3), Expected(32, 0xD4, HashAlgorithm::Blake3)},
      Matched({HashAlgorithm::Md5, HashAlgorithm::Sha256, HashAlgorithm::Blake3}),
      Verdict::Match
    );
    Check("along with what can't be compared", k_digests, {Expected(64, 0xEE), Expected(16, 0xA1)}, Matched({HashAlgorithm::Md5}), Verdict::Match);

    // eD2k equals MD4 for small files.
    const auto same = Digests({
      { HashAlgorithm::Md4, 0xA1},
      {HashAlgorithm::Ed2k, 0xA1},
      { HashAlgorithm::Md5, 0xB2},
    });
    Check("hash that several algorithms have", same, {Expected(16, 0xA1)}, Matched({HashAlgorithm::Md4, HashAlgorithm::Ed2k}), Verdict::Match);
  }

  TEST(Verify, Mismatch) {
    Check("hash", k_digests, {Expected(16, 0xEE)}, Matched({}, true), Verdict::Mismatch);
    Check("hash that names the algorithm", k_digests, {Expected(32, 0xEE, HashAlgorithm::Sha256)}, Matched({}, true), Verdict::Mismatch);
    Check("hash of another algorithm than it names", k_digests, {Expected(32, 0xD4, HashAlgorithm::Sha256)}, Matched({}, true), Verdict::Mismatch);
    Check("along with what can't be compared", k_digests, {Expected(64, 0xEE), Expected(16, 0xEE)}, Matched({}, true), Verdict::Mismatch);
  }

  TEST(Verify, SeveralOfAKind) {
    Check("wrong and right", k_digests, {Expected(16, 0xEE), Expected(16, 0xA1)}, Matched({HashAlgorithm::Md5}), Verdict::Match);
    Check("right and wrong", k_digests, {Expected(16, 0xA1), Expected(16, 0xEE)}, Matched({HashAlgorithm::Md5}), Verdict::Match);
    Check(
      "wrong for the algorithm it names, right without a name",
      k_digests,
      {Expected(32, 0xEE, HashAlgorithm::Sha256), Expected(32, 0xC3)},
      Matched({HashAlgorithm::Sha256}),
      Verdict::Match
    );
    Check("wrong, and right for one of the algorithms of the size", k_digests, {Expected(32, 0xEE), Expected(32, 0xD4)}, Matched({HashAlgorithm::Blake3}), Verdict::Match);
    Check(
      "wrong for the algorithm it names, right for another of the size",
      k_digests,
      {Expected(32, 0xEE, HashAlgorithm::Sha256), Expected(32, 0xD4)},
      Matched({HashAlgorithm::Blake3}, true),
      Verdict::Mismatch
    );
  }

  TEST(Verify, SeveralKinds) {
    Check("right and wrong", k_digests, {Expected(16, 0xA1), Expected(32, 0xEE)}, Matched({HashAlgorithm::Md5}, true), Verdict::Mismatch);
    Check("wrong and right", k_digests, {Expected(16, 0xEE), Expected(32, 0xC3)}, Matched({HashAlgorithm::Sha256}, true), Verdict::Mismatch);
    Check(
      "right and wrong, with the algorithms named",
      k_digests,
      {Expected(16, 0xA1, HashAlgorithm::Md5), Expected(32, 0xEE, HashAlgorithm::Sha256)},
      Matched({HashAlgorithm::Md5}, true),
      Verdict::Mismatch
    );
    Check("both wrong", k_digests, {Expected(16, 0xEE), Expected(32, 0xEE)}, Matched({}, true), Verdict::Mismatch);
  }
} // namespace
