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
#include <SumFile.h>

#include <gtest/gtest.h>

#include <concepts>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace test {
  using sumfile::Algorithm;
  using sumfile::Format;
  using sumfile::Options;

  // Captures the test case name and caller source location for accurate failure reporting.
  struct What {
    const char* name;
    std::source_location where;

    What(const char* name, std::source_location where = std::source_location::current()) // NOLINT(google-explicit-constructor)
        : name(name)
        , where(where) {}
  };

  struct Sum {
    std::string name; // normalized to UTF-8
    Algorithm algorithm;
    std::string digest; // lowercase hex

    bool operator==(const Sum&) const = default;
  };

  struct Parsed {
    sumfile::Result result;
    std::vector<Sum> sums;
  };

  Parsed Parse(std::string_view bytes, const Options& options = {});

  void AcceptAll(const Options& options, What what, std::string_view text, Format format, const std::vector<Sum>& sums);

  void AcceptAllBytes(const Options& options, What what, std::string_view bytes, Format format, const std::vector<Sum>& sums);

  // Runs a UTF-8 '\n'-delimited test case across all line-ending, BOM, and UTF-16 variants.
  template <std::same_as<Sum>... Sums>
  void Accept(What what, std::string_view text, Format format, const Sums&... sums) {
    AcceptAll({}, what, text, format, {sums...});
  }

  template <std::same_as<Sum>... Sums>
  void AcceptWith(const Options& options, What what, std::string_view text, Format format, const Sums&... sums) {
    AcceptAll(options, what, text, format, {sums...});
  }

  void Reject(What what, std::string_view text, const Options& options = {});

  // Same as Accept/Reject, but passes raw bytes as-is without encoding/newline variants.
  template <std::same_as<Sum>... Sums>
  void AcceptBytes(What what, std::string_view bytes, Format format, const Sums&... sums) {
    AcceptAllBytes({}, what, bytes, format, {sums...});
  }

  template <std::same_as<Sum>... Sums>
  void AcceptBytesWith(const Options& options, What what, std::string_view bytes, Format format, const Sums&... sums) {
    AcceptAllBytes(options, what, bytes, format, {sums...});
  }

  void RejectBytes(What what, std::string_view bytes, const Options& options = {});

  void FindAll(What what, std::string_view text, const std::vector<std::string>& digests);

  // Verifies FindDigests output (lowercase hex) for UTF-8 and UTF-16 variants of text.
  template <std::convertible_to<std::string>... Digests>
  void Find(What what, std::string_view text, const Digests&... digests) {
    FindAll(what, text, {std::string(digests)...});
  }

  std::string ToUtf16(std::string_view utf8, bool big_endian, bool mark);

  constexpr Options k_lenient{.lenient = true, .limits = {}};
} // namespace test
