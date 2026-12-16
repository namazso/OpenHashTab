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
#include "Samples.h"

#include <ranges>

using namespace test;

namespace {
  std::string Groups(const std::string& digits, size_t size, const std::string& between = " ") {
    return digits | std::views::chunk(size) | std::views::join_with(between) | std::ranges::to<std::string>();
  }

  TEST(Find, Words) {
    // 128 bytes (k_max_digest_size)
    const auto longest = k_sha512 + k_blake2b;
    Find("digest", k_sha256, k_sha256);
    Find("upper case", Upper(k_sha256), k_sha256);
    Find("shortest", k_crc32_hello, k_crc32_hello);
    Find("longest", longest, longest);
    Find("in a sentence", "The SHA-256 of the file is " + k_sha256 + ", please check.", k_sha256);
    Find("in quotes", "\"" + k_md5 + "\"", k_md5);
    Find("in an address", "https://example.com/" + k_sha1 + "/a.iso", k_sha1);
    Find("after a label", "md5=" + k_md5 + ";sha1:" + k_sha1, k_md5, k_sha1);
    Find("lines", k_md5 + "  a.txt\r\n" + k_sha1 + "  b.txt\r\n", k_md5, k_sha1);
    Find("next to what is not ASCII", "\xE6\x96\x87" + k_md5 + "\xC3\xA9", k_md5);
    Find("before words that begin with hex digits", k_md5 + " data can be added, " + k_sha1 + " each", k_md5, k_sha1);
    Find("algorithm prefix", "XXH3_9555e8555c62dcfd *a.txt md5_" + k_md5 + " SHA3_256_" + Upper(k_sha3_256), "9555e8555c62dcfd", k_md5, k_sha3_256);

    Find("nothing", "");
    Find("no digest", "hello world, the cafe is a decade old");
    Find("too short", "3610a6");
    Find("too long", longest + "00");
    Find("odd number of digits", k_md5 + "0");
    Find("both cases", "E3b0C44298fc1c14");
    Find("in a longer word", "x" + k_md5 + " " + k_md5 + "y " + k_md5 + "_ _" + k_md5 + " 0x" + k_md5);
    Find("unknown algorithm prefix", "name_" + k_md5 + " XXH3x_9555e8555c62dcfd");
    Find("algorithm prefix with wrong size", "XXH3_" + k_md5 + " md5_" + k_sha1);
    Find("algorithm prefix in a longer word", "XXH3_9555e8555c62dcfd_ xXXH3_9555e8555c62dcfd XXH3_9555e8555c62dcfdx");
  }

  TEST(Find, Groups) {
    // 128 bytes (k_max_digest_size)
    const auto longest = k_sha512 + k_blake2b;
    Find("bytes", Groups(k_md5, 2), k_md5);
    Find("bytes, as gpg has them", Groups(Upper(k_md5).substr(0, 16), 2) + "  " + Groups(Upper(k_md5).substr(16), 2), k_md5);
    Find("groups of four", Groups(Upper(k_sha1), 4), k_sha1);
    Find(
      "groups of eight",
      Groups(k_sha256, 8),
      k_sha256,
      "e3b0c442",
      "98fc1c14",
      "9afbf4c8",
      "996fb924",
      "27ae41e4",
      "649b934c",
      "a495991b",
      "7852b855"
    );
    Find("colons", "SHA1 Fingerprint=" + Groups(Upper(k_sha1), 2, ":"), k_sha1);
    Find("dashes", Groups(Upper(k_sha256), 2, "-"), k_sha256);
    Find("shortest", "36 10 a6 86", k_crc32_hello);
    Find("longest", Groups(longest, 2), longest);
    Find("spaces at the ends", "  36 10 a6 86  ", k_crc32_hello);
    Find("colon at the end", "36:10:a6:86:", k_crc32_hello);
    Find("digests of a size", k_md5 + " " + k_md5_hello, k_md5 + k_md5_hello, k_md5, k_md5_hello);

    Find("too short", "36 10 a6");
    Find("too long", Groups(longest + "00", 2));
    Find(
      "too long, of digests",
      Groups(k_sha256 + k_sha256_hello + k_sha3_256 + k_sha256 + k_sha256_hello, 64),
      k_sha256,
      k_sha256_hello,
      k_sha3_256,
      k_sha256,
      k_sha256_hello
    );
    Find("tab and line end between bytes", "36 10\ta6 86\n36 10 a6 87 36\r\n10 a6 88", "3610a68736");
    Find("colons between more than bytes", "e3b0:c442:98fc:1c14 " + Groups(k_md5, 16, ":"), "d41d8cd98f00b204", "e9800998ecf8427e");
    Find("identifier with dashes", "550e8400-e29b-41d4-a716-446655440000", "550e8400", "446655440000");

    // Groups with different lengths or letter case don't merge.
    Find("digests of two sizes", "a.bin " + k_crc32_hello + " " + k_md5 + " " + k_sha1, k_crc32_hello, k_md5, k_sha1);
    Find("groups of two sizes", "e3b0c442 98fc " + Groups(k_md5, 2) + " d41d8cd9", "e3b0c442", k_md5, "d41d8cd9");
    Find("word of hex digits in front", "de " + k_sha256 + " be " + k_md5, k_sha256, k_md5);
    Find("word of hex digits in front of bytes", "de " + Groups(Upper(k_md5), 2), k_md5);
    Find("cases next to each other", "AB CD EF 01 ab cd ef 02", "abcdef01", "abcdef02");
    Find("digits that could go with either case", "ab 12 EF 01 23", "12ef0123");
  }
} // namespace
