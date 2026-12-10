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

  // The name of a case, and where it is. Made from the name where it is given, so that failures point there
  // instead of into the harness.
  struct What {
    const char* name;
    std::source_location where;

    What(const char* name, std::source_location where = std::source_location::current()) // NOLINT(google-explicit-constructor)
        : name(name)
        , where(where) {}
  };

  struct Sum {
    // In UTF-8, whatever the encoding of the input was
    std::string name;
    Algorithm algorithm;
    // In lower case hex
    std::string digest;

    bool operator==(const Sum&) const = default;
  };

  struct Parsed {
    sumfile::Result result;
    std::vector<Sum> sums;
  };

  Parsed Parse(std::string_view bytes, const Options& options = {});

  void AcceptAll(const Options& options, What what, std::string_view text, Format format, const std::vector<Sum>& sums);

  void AcceptAllBytes(const Options& options, What what, std::string_view bytes, Format format, const std::vector<Sum>& sums);

  // The text is UTF-8 with "\n" at the end of its lines. It is also tried with the other line ends and in the
  // other encodings, with and without a byte order mark, and has to come out the same in all of them.
  template <std::same_as<Sum>... Sums>
  void Accept(What what, std::string_view text, Format format, const Sums&... sums) {
    AcceptAll({}, what, text, format, {sums...});
  }

  template <std::same_as<Sum>... Sums>
  void AcceptWith(const Options& options, What what, std::string_view text, Format format, const Sums&... sums) {
    AcceptAll(options, what, text, format, {sums...});
  }

  void Reject(What what, std::string_view text, const Options& options = {});

  // The same for input that is to be taken as it is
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

  // What FindDigests is to find in the text, in lower case hex. The text is UTF-8 and is also tried as UTF-16.
  template <std::convertible_to<std::string>... Digests>
  void Find(What what, std::string_view text, const Digests&... digests) {
    FindAll(what, text, {std::string(digests)...});
  }

  std::string ToUtf16(std::string_view utf8, bool big_endian, bool mark);

  constexpr Options k_lenient{.lenient = true, .limits = {}};
} // namespace test
