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

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

#include <algorithm>

using namespace test;

namespace {
  using A = Algorithm;

  // A gigabyte of input of which only the first megabyte is there to be read. Reading any further is a crash,
  // which is how these tests tell that the parser gives up on input that goes on and on.
  class Endless {
    static constexpr size_t k_size = size_t{1} << 30;
    static constexpr size_t k_committed = size_t{1} << 20;

    uint8_t* _data;

  public:
    // Starts with the head, the rest is the pattern over and over
    Endless(std::string_view head, std::string_view pattern)
        : _data(static_cast<uint8_t*>(VirtualAlloc(nullptr, k_size, MEM_RESERVE, PAGE_NOACCESS))) {
      if (!_data || !VirtualAlloc(_data, k_committed, MEM_COMMIT, PAGE_READWRITE))
        return;
      std::copy(head.begin(), head.end(), _data);
      for (auto i = head.size(); i < k_committed; ++i)
        _data[i] = static_cast<uint8_t>(pattern[(i - head.size()) % pattern.size()]);
    }

    ~Endless() {
      if (_data)
        VirtualFree(_data, 0, MEM_RELEASE);
    }

    Endless(const Endless&) = delete;
    Endless& operator=(const Endless&) = delete;

    [[nodiscard]] sumfile::Result Parse(const Options& options = {}) const {
      // Without the address space for it, as may be in 32 bits, there is nothing to test
      if (!_data)
        return {};
      return sumfile::Parse({_data, k_size}, options, [](const sumfile::Entry&) {});
    }
  };

  void CheckEndless(const char* what, std::string_view head, std::string_view pattern) {
    const Endless input{head, pattern};
    Check(what, input.Parse().status == sumfile::Status::NotRecognized);
    Check(what, input.Parse(k_lenient).status == sumfile::Status::NotRecognized);
  }

  void TestEndless() {
    using namespace std::string_literals;
    const auto entry = k_md5 + "  a.txt\n";
    CheckEndless("spaces", "", " ");
    CheckEndless("line ends", "", "\n");
    CheckEndless("blank lines", "", "   \r\n");
    CheckEndless("comments", "", "# nothing\n");
    CheckEndless("letters", "", "a");
    CheckEndless("words", "", "lorem ipsum\n");
    CheckEndless("zeros", "", "\0"s);
    CheckEndless("spaces after an entry", entry, " ");
    CheckEndless("line ends after an entry", entry, "\n");
    CheckEndless("comments after an entry", entry, "; nothing\n");
    CheckEndless("words after an entry", entry, "lorem ipsum\n");
    CheckEndless("a name that does not end", k_md5 + "  ", "a");
    CheckEndless("a digest that does not end", "", "0");
    CheckEndless("a value that does not end", "Name: a.txt\nHash: ABCD\n", "      ABCD\n");
    CheckEndless("a listing that does not end", "a.txt: ABCD\n", "       ABCD\n");
    CheckEndless("a table that does not start", "", "Scanning\n");
    CheckEndless("a table that does not end", "Hash  Name\n----  ----\n", "      folder\n");
    CheckEndless("properties of nothing", "", "Size: 5\n");
    CheckEndless("a signature that does not end", "-----BEGIN PGP SIGNATURE-----\n", "iQEzBAEBCAAdFiEE\n");
    CheckEndless("UTF-16 spaces", "\xFF\xFE", " \0"s);
    CheckEndless("UTF-16 line ends after an entry", ToUtf16(entry, false, true), "\n\0"s);
  }

  void TestLimitValues() {
    Options options;
    options.limits.max_line_length = 64;
    AcceptBytesWith(options, "line of the longest length", k_md5 + "  " + std::string(30, 'a') + "\n", Format::Sums, Sum{std::string(30, 'a'), A::Unknown, k_md5});
    AcceptBytesWith(options, "line of the longest length, no line end", k_md5 + "  " + std::string(30, 'a'), Format::Sums, Sum{std::string(30, 'a'), A::Unknown, k_md5});
    RejectBytes("line too long", k_md5 + "  " + std::string(31, 'a') + "\n", options);
    RejectBytes("line too long, no line end", k_md5 + "  " + std::string(31, 'a'), options);
    RejectBytes("line too long after an entry", k_md5 + "  a\n#" + std::string(64, ' ') + "\n", options);
    RejectBytes("line too long that is to be skipped", k_md5 + "  a\n" + std::string(65, 'x') + "\n", {.lenient = true, .limits = options.limits});
    AcceptBytesWith(options, "units, not bytes", ToUtf16(k_md5 + "  " + std::string(30, 'a') + "\n", false, false), Format::Sums, Sum{std::string(30, 'a'), A::Unknown, k_md5});

    options = {};
    options.limits.max_gap = 100;
    const auto entry = k_md5 + "  a\n";
    const Sum sum{"a", A::Unknown, k_md5};
    AcceptBytesWith(options, "gap of the longest length", std::string(100, '\n') + entry + "#" + std::string(98, ' ') + "\n" + entry, Format::Sums, sum, sum);
    RejectBytes("gap too long at the begin", std::string(101, '\n') + entry, options);
    RejectBytes("gap too long in between", entry + "#" + std::string(99, ' ') + "\n" + entry, options);
    RejectBytes("gap too long at the end", entry + std::string(101, '\n'), options);
    RejectBytes("gap too long of lines to be skipped", entry + std::string(51, 'x') + "\n" + std::string(49, 'x') + "\n" + entry, {.lenient = true, .limits = options.limits});
    AcceptBytesWith(options, "entries of any length", std::string(40, ' ') + k_md5 + "  " + std::string(200, 'a') + "\n", Format::Sums, Sum{std::string(200, 'a'), A::Unknown, k_md5});

    options = {};
    options.limits.max_entries = 3;
    AcceptBytesWith(options, "as many entries as there may be", entry + entry + entry, Format::Sums, sum, sum, sum);
    size_t calls = 0;
    const auto many = entry + entry + entry + entry;
    const auto result = sumfile::Parse({reinterpret_cast<const uint8_t*>(many.data()), many.size()}, options, [&](const sumfile::Entry&) { ++calls; });
    Check("too many entries", result.status == sumfile::Status::TooManyEntries && result.format == Format::None && calls == 0);
  }

  void TestLenient() {
    const auto slackware =
      "These are the MD5 message digests for the files in this directory.\nIf you want to test your files, use 'md5sum' and compare the values to\nthe ones listed here.\n\nTo test all these files, use this command:\n\ntail +13 CHECKSUMS.md5 | md5sum --check | less\n\n"
      "'md5sum' can be found in the GNU coreutils package on ftp.gnu.org in\n/pub/gnu, or at any GNU mirror site.\n\nMD5 message digest                Filename\n"
      + k_md5 + "  ./ANNOUNCE.14_2\n" + k_sha1 + "  ./BOOTING.TXT\n";
    Reject("Slackware, to the letter", slackware);
    AcceptWith(k_lenient, "Slackware", slackware, Format::Sums, Sum{"./ANNOUNCE.14_2", A::Unknown, k_md5}, Sum{"./BOOTING.TXT", A::Unknown, k_sha1});
    AcceptWith(k_lenient, "other lines in between", k_md5 + "  a\nsize 5\n\n" + k_sha1 + "  b\n???\n", Format::Sums, Sum{"a", A::Unknown, k_md5}, Sum{"b", A::Unknown, k_sha1});
    AcceptWith(
      k_lenient,
      "a line that is of another format",
      "deadbeef is not it\na.bin 3610A686\nb.bin 00000000\n",
      Format::Sfv,
      Sum{"a.bin", A::Unknown, k_crc32_hello},
      Sum{"b.bin", A::Unknown, k_crc32}
    );
    AcceptWith(
      k_lenient,
      "entries of several lines",
      "Digests of the release:\na.txt: CF83E135 7EEFB8BD F1542850 D66D8007 D620E405 0B5715DC 83F4A921 D36CE9CE\n       47D0D13C 5D85F2B0 FF8318D2 877EEC2F 63B931BD 47417A81 A538327A F927DA3E\n",
      Format::Listing,
      Sum{"a.txt", A::Unknown, k_sha512}
    );
    AcceptWith(
      k_lenient,
      "certutil with a note",
      "Downloaded yesterday\nSHA256 hash of a.txt:\n" + k_sha256 + "\nCertUtil: -hashfile command completed successfully.\n",
      Format::CertUtil,
      Sum{"a.txt", A::Sha256, k_sha256}
    );
    AcceptWith(
      k_lenient,
      "a table with a note",
      "Hash  Name\n----  ----\n" + k_md5 + "  a.txt\nnot a row\n" + k_sha1 + "  b.txt\n",
      Format::Table,
      Sum{"a.txt", A::Unknown, k_md5},
      Sum{"b.txt", A::Unknown, k_sha1}
    );
    Reject("nothing of an entry", "hello\nworld\n", k_lenient);
    Reject("binary", std::string("\x7F"
                                 "ELF\x02\x01\x01\0\0\0",
                                 10)
                       + k_md5 + "  a\n",
           k_lenient);
  }
} // namespace

void test::TestLimits() {
  TestEndless();
  TestLimitValues();
  TestLenient();
}
