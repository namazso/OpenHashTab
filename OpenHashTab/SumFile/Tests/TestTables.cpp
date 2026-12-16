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

using namespace test;

namespace {
  using A = Algorithm;

  std::string Pad(std::string text, size_t width) {
    text.resize(std::max(text.size(), width), ' ');
    return text;
  }

  // Formats one Get-FileHash table row with fixed column widths.
  std::string Row(const std::string& algorithm, const std::string& hash, const std::string& path) {
    return Pad(algorithm, 16) + Pad(hash, 71) + path + "\n";
  }

  TEST(Tables, Table) {
    const auto header = "\n" + Row("Algorithm", "Hash", "Path") + Row("---------", "----", "----");
    Accept(
      "Get-FileHash",
      header + Row("SHA256", Upper(k_sha256), "C:\\Users\\me\\a b.txt") + Row("MD5", Upper(k_md5), "C:\\Users\\me\\c.txt") + "\n\n",
      Format::Table,
      Sum{"C:\\Users\\me\\a b.txt", A::Sha256, k_sha256},
      Sum{"C:\\Users\\me\\c.txt", A::Md5, k_md5}
    );
    Accept(
      "Get-FileHash, name cut off",
      header + Row("SHA256", Upper(k_sha256), "C:\\Users\\me\\Downloads\\ubuntu-22...") + Row("SHA256", Upper(k_sha256), "C:\\Users\\me\\Downloads\\ubuntu-2\xE2\x80\xA6") + "\n",
      Format::Table,
      Sum{"", A::Sha256, k_sha256},
      Sum{"", A::Sha256, k_sha256}
    );
    Accept("two tables", header + Row("MD5", k_md5, "a.txt") + "\n" + header + Row("SHA1", k_sha1, "b.txt"), Format::Table, Sum{"a.txt", A::Md5, k_md5}, Sum{"b.txt", A::Sha1, k_sha1});
    Accept(
      "name first",
      "Path          Hash\n----          ----\nC:\\a b.txt    " + k_md5 + "\nC:\\\xC3\xA9\xC3\xA9\xC3\xA9.txt    " + k_sha1 + "\n",
      Format::Table,
      Sum{"C:\\a b.txt", A::Unknown, k_md5},
      Sum{"C:\\\xC3\xA9\xC3\xA9\xC3\xA9.txt", A::Unknown, k_sha1}
    );
    Accept(
      "columns of algorithms",
      "Name      MD5                              SHA1\n----      ---                              ----\na b.txt   " + k_md5 + " " + k_sha1 + "\n",
      Format::Table,
      Sum{"a b.txt", A::Md5, k_md5},
      Sum{"a b.txt", A::Sha1, k_sha1}
    );

    const std::string before = "\n7-Zip 19.00 (x64) : Copyright (c) 1999-2018 Igor Pavlov : 2019-02-21\n\nScanning\n2 files, 5 bytes (1 KiB)\n\n";
    const std::string after = "\nFiles: 2\nSize: 5\n\nCRC32  for data:              3610A686\n\nEverything is Ok\n";
    Accept(
      "7z h",
      before + "CRC32             Size  Name\n-------- -------------  ------------\n                        dir\n3610A686             5  dir\\a b.txt\n00000000             0  c.txt\n-------- -------------  ------------\n3610A686             5  \n" + after,
      Format::Table,
      Sum{"dir\\a b.txt", A::Crc32, k_crc32_hello},
      Sum{"c.txt", A::Crc32, k_crc32}
    );
    Accept(
      "7z h -scrcSHA256",
      before + "SHA256                                                                    Size  Name\n---------------------------------------------------------------- -------------  ------------\n" + Upper(k_sha256_hello) + "             5  a.txt\n---------------------------------------------------------------- -------------  ------------\n" + Upper(k_sha256_hello) + "             5  \n" + after,
      Format::Table,
      Sum{"a.txt", A::Sha256, k_sha256_hello}
    );

    Accept(
      "name that goes on",
      header + Row("MD5", k_md5, "C:\\a folder") + Row("", "", "with a file.txt") + Row("SHA1", k_sha1, "b.txt"),
      Format::Table,
      Sum{"", A::Md5, k_md5},
      Sum{"b.txt", A::Sha1, k_sha1}
    );
    Accept(
      "hash that goes on",
      header + Row("SHA512", k_sha512.substr(0, 70), "a.txt") + Row("", k_sha512.substr(70), "") + Row("MD5", k_md5.substr(0, 31), "b.txt") + Row("", k_md5.substr(31), ""),
      Format::Table,
      Sum{"a.txt", A::Sha512, k_sha512},
      Sum{"b.txt", A::Md5, k_md5}
    );
    Reject("hash that goes on to no digest", header + Row("SHA256", k_sha256, "a.txt") + Row("", "abc", ""));
    Reject("hash that goes on, but not in hex", header + Row("SHA256", k_sha256_base64, "a.txt") + Row("", "abcd", ""));
    Reject("hash cut off", header + Row("SHA256", "E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B785...", "a.txt"));
    Reject("no column of hashes", "Name   Length\n----   ------\na.txt  5\n");
    Reject("hash of another algorithm", header + Row("MD5", k_sha1, "a.txt"));
    Reject("no rows", header);
  }

  TEST(Tables, Delimited) {
    Accept(
      "Export-Csv",
      "#TYPE Microsoft.PowerShell.Commands.FileHashInfo\n\"Algorithm\",\"Hash\",\"Path\"\n\"SHA256\",\"" + Upper(k_sha256) + "\",\"C:\\Users\\me\\a, b.txt\"\n\"MD5\",\"" + Upper(k_md5) + "\",\"C:\\Users\\me\\say \"\"hi\"\".txt\"\n",
      Format::Delimited,
      Sum{"C:\\Users\\me\\a, b.txt", A::Sha256, k_sha256},
      Sum{"C:\\Users\\me\\say \"hi\".txt", A::Md5, k_md5}
    );
    Accept(
      "hashdeep",
      "%%%% HASHDEEP-1.0\n%%%% size,md5,sha256,filename\n## Invoked from: C:\\Users\\me\n## C:\\> hashdeep a.txt\n## \n5," + k_md5_hello + "," + k_sha256_hello + ",C:\\Users\\me\\a, b.txt\n",
      Format::Delimited,
      Sum{"C:\\Users\\me\\a, b.txt", A::Md5, k_md5_hello},
      Sum{"C:\\Users\\me\\a, b.txt", A::Sha256, k_sha256_hello}
    );
    Accept(
      "NSRL",
      "\"SHA-1\",\"MD5\",\"CRC32\",\"FileName\",\"FileSize\",\"ProductCode\",\"OpSystemCode\",\"SpecialCode\"\n\"" + Upper(k_sha1_hello) + "\",\"" + Upper(k_md5_hello) + "\",\"3610A686\",\"a.txt\",5,1,\"358\",\"\"\n",
      Format::Delimited,
      Sum{"a.txt", A::Sha1, k_sha1_hello},
      Sum{"a.txt", A::Md5, k_md5_hello},
      Sum{"a.txt", A::Crc32, k_crc32_hello}
    );
    Accept("tabs", "Name\tSHA256\tSize\na b.txt\t" + k_sha256 + "\t5\n\t" + k_sha256 + "\t\n", Format::Delimited, Sum{"a b.txt", A::Sha256, k_sha256}, Sum{"", A::Sha256, k_sha256});
    Accept(
      "semicolons",
      "File;MD5;SHA1\na.txt;" + k_md5 + ";\nb.txt; " + k_md5 + " ;" + k_sha1 + "\n",
      Format::Delimited,
      Sum{"a.txt", A::Md5, k_md5},
      Sum{"b.txt", A::Md5, k_md5},
      Sum{"b.txt", A::Sha1, k_sha1}
    );
    Accept("name last and not in quotes", "hash,path\n" + k_md5 + ",a, b, c.txt\n", Format::Delimited, Sum{"a, b, c.txt", A::Unknown, k_md5});
    Accept(
      "name starting with #",
      "Name,MD5\n#1 hit.mp3," + k_md5 + "\n\"#2 hit.mp3\"," + k_md5_hello + "\n# comment, not a row\n#\n",
      Format::Delimited,
      Sum{"#1 hit.mp3", A::Md5, k_md5},
      Sum{"#2 hit.mp3", A::Md5, k_md5_hello}
    );

    Reject("no column of hashes", "name,size\na.txt,5\n");
    Reject("too few fields", "name,md5,sha1\na.txt," + k_md5 + "\n");
    Reject("too many fields", "md5,name,size\n" + k_md5 + ",a.txt,5,6\n");
    Reject("quote that does not end", "name,md5\n\"a.txt," + k_md5 + "\n");
    Reject("something after a quote", "name,md5\n\"a\".txt," + k_md5 + "\n");
    Reject("hash that is none", "name,md5\na.txt,none\n");
    Reject("no rows", "name,md5\n");
  }

  TEST(Tables, Bytes) {
    AcceptBytes("name in another encoding", k_md5 + "  caf\xE9.txt\n", Format::Sums, Sum{"caf\xE9.txt", A::Unknown, k_md5});
    AcceptBytes("end of file of DOS", "a.bin 3610A686\r\n\x1A", Format::Sfv, Sum{"a.bin", A::Unknown, k_crc32_hello});
    AcceptBytes("files appended to each other", "\xEF\xBB\xBF" + k_md5 + "  a\r\n\xEF\xBB\xBF" + k_sha1 + "  b\r\n", Format::Sums, Sum{"a", A::Unknown, k_md5}, Sum{"b", A::Unknown, k_sha1});
    AcceptBytes(
      "UTF-16 files appended to each other",
      ToUtf16(k_md5 + "  a\n", false, true) + ToUtf16(k_sha1 + "  b\n", false, true),
      Format::Sums,
      Sum{"a", A::Unknown, k_md5},
      Sum{"b", A::Unknown, k_sha1}
    );
    AcceptBytes("UTF-16 with a byte too many", ToUtf16(k_md5 + "  a\n", false, true) + "\n", Format::Sums, Sum{"a", A::Unknown, k_md5});
    AcceptBytes("UTF-16 that starts beyond ASCII", ToUtf16("\xE5\x90\x8D\xE5\x89\x8D.rar 3610A686\n", true, false), Format::Sfv, Sum{"\xE5\x90\x8D\xE5\x89\x8D.rar", A::Unknown, k_crc32_hello});

    using namespace std::string_literals;
    RejectBytes("zero", k_md5 + "  a\0b\n"s);
    RejectBytes("control character", k_md5 +
                                       "  a\x01"
                                       "b\n");
    RejectBytes("end of file of DOS in the middle", k_md5 + "  a\n\x1A" + k_md5 + "  b\n");
    RejectBytes("UTF-32", "\xFF\xFE\0\0"s + "d\0\0\0"s);
    RejectBytes("UTF-16 with a zero", ToUtf16(k_md5 + "  a\n", false, true) + "\0\0"s);
    RejectBytes("zeros everywhere", std::string(64, '\0'));

    // Windows filenames can contain unpaired UTF-16 surrogates; preserve them verbatim.
    const auto lone = ToUtf16(k_md5 + "  ", false, true) + "\x00\xD8"s + ToUtf16(".txt\n", false, false);
    std::u16string name;
    const auto result = sumfile::Parse({reinterpret_cast<const uint8_t*>(lone.data()), lone.size()}, {}, [&](const sumfile::Entry& entry) {
      name = entry.name.Utf16();
    });
    EXPECT_TRUE(result.status == sumfile::Status::Ok && result.encoding == sumfile::Encoding::Utf16LE && name == u"\xD800.txt") << "unpaired surrogate";
  }
} // namespace
