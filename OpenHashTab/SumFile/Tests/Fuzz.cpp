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

// Standalone libFuzzer target (not part of the normal build) that checks parser invariants.
// Build from this directory with:
//
//   clang-cl /std:c++23preview /EHsc /O1 /MT -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined
//     /D_DISABLE_STRING_ANNOTATION /D_DISABLE_VECTOR_ANNOTATION /I.. ..\*.cpp Fuzz.cpp
//
// The two _DISABLE_*_ANNOTATION defines match the prebuilt fuzzer runtime's STL ABI.
namespace {
  [[noreturn]] void Fail(const char* what) {
    std::fprintf(stderr, "sumfile: %s\n", what);
    std::abort();
  }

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

  // Use small, input-derived limits so fuzzing actually exercises limit enforcement.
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
    // Each input digit can appear at most twice: once in a grouped digest and once as a standalone word.
    if (digits > 2 * size)
      Fail("more digests than the text has digits for");
  }
  return 0;
}
