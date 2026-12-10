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
#include <SumFile.h>

#include <cstdio>
#include <cstdlib>
#include <string>

// A libFuzzer target. Besides whatever the sanitizers find, it stops at a result that does not hold what the
// parser promises of it. It takes other options than the rest and so is not part of the build, but is built in
// this folder with
//
//   clang-cl /std:c++23preview /EHsc /O1 /MT -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined
//     /D_DISABLE_STRING_ANNOTATION /D_DISABLE_VECTOR_ANNOTATION /I.. ..\*.cpp Fuzz.cpp
//
// The two definitions are for the standard library to match the fuzzer, which is built without them.
namespace {
  [[noreturn]] void Fail(const char* what) {
    std::fprintf(stderr, "sumfile: %s\n", what);
    std::abort();
  }

  // What came out of a run, to compare runs by
  struct Outcome {
    sumfile::Status status{};
    sumfile::Format format{};
    size_t entries{};
    uint64_t sum{};

    bool operator==(const Outcome&) const = default;
  };

  Outcome Run(std::span<const uint8_t> data, const sumfile::Options& options) {
    Outcome outcome;
    const auto mix = [&](uint64_t value) { outcome.sum = (outcome.sum ^ value) * 0x100000001B3; };

    const auto result = sumfile::Parse(data, options, [&](const sumfile::Entry& entry) {
      const auto raw = entry.name.raw;
      if (!raw.empty() && (raw.data() < data.data() || raw.data() + raw.size() > data.data() + data.size()))
        Fail("a name that is not of the input");
      if (entry.digest.size < 4 || entry.digest.size > sumfile::k_max_digest_size)
        Fail("a digest of no size");
      if (const auto size = sumfile::DigestSize(entry.algorithm); size != 0 && size != entry.digest.size)
        Fail("a digest of another size than those of its algorithm");

      if (entry.name.encoding == sumfile::Encoding::Bytes) {
        for (const auto c : entry.name.Bytes())
          mix(static_cast<uint8_t>(c));
      } else {
        for (const auto c : entry.name.Utf16())
          mix(c);
      }
      mix(static_cast<uint64_t>(entry.algorithm));
      for (const auto byte : entry.digest.View())
        mix(byte);
      ++outcome.entries;
    });

    if (result.entries != outcome.entries)
      Fail("another number of entries than was said");
    if ((result.status == sumfile::Status::Ok) != (outcome.entries != 0))
      Fail("entries of what is no checksum file, or none of what is one");
    if (outcome.entries > options.limits.max_entries)
      Fail("more entries than there may be");
    if ((result.format == sumfile::Format::None) != (outcome.entries == 0))
      Fail("a format without entries, or entries without one");
    outcome.status = result.status;
    outcome.format = result.format;
    return outcome;
  }
} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  const std::span input{data, size};

  const auto strict = Run(input, {});
  const auto lenient = Run(input, {.lenient = true, .limits = {}});
  if (strict != Run(input, {}))
    Fail("another result for the same input");
  if (strict.status == sumfile::Status::Ok && strict != lenient)
    Fail("another result for skipping lines of input that has none to skip");

  // The limits are far away for input of the size a fuzzer comes up with, so these bring them near
  const sumfile::Limits limits{.max_line_length = 16 + size % 64, .max_gap = 32 + size % 128, .max_entries = 1 + size % 4};
  Run(input, {.lenient = false, .limits = limits});
  Run(input, {.lenient = true, .limits = limits});

  for (const auto encoding : {sumfile::Encoding::Bytes, sumfile::Encoding::Utf16LE, sumfile::Encoding::Utf16BE}) {
    size_t digits = 0;
    sumfile::FindDigests(input, encoding, [&](const sumfile::Digest& digest) {
      if (digest.size < 4 || digest.size > sumfile::k_max_digest_size)
        Fail("a digest of no size in text");
      digits += 2 * digest.size;
    });
    // A digit is found at most twice: in the digest of its word, and in the one that the word is a group of
    if (digits > 2 * size)
      Fail("more digests than the text has digits for");
  }
  return 0;
}
