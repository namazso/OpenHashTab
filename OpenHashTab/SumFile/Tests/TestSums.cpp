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

  TEST(Sums, Untagged) {
    Accept("md5sum, text and binary", k_md5 + "  a.txt\n" + k_sha1 + " *b.bin\n", Format::Sums, Sum{"a.txt", A::Unknown, k_md5}, Sum{"b.bin", A::Unknown, k_sha1});
    Accept("md5 -r", k_md5 + " a.txt\n", Format::Sums, Sum{"a.txt", A::Unknown, k_md5});
    Accept("upper case", Upper(k_sha256) + " *A.TXT\n", Format::Sums, Sum{"A.TXT", A::Unknown, k_sha256});
    Accept(
      "name with blanks and beyond ASCII",
      k_md5 + "  My Documents/na\xC3\xAFve \xD1\x84\xD0\xB0\xD0\xB9\xD0\xBB \xE6\x96\x87\xE4\xBB\xB6 \xF0\x9F\x98\x80.txt\n",
      Format::Sums,
      Sum{"My Documents/na\xC3\xAFve \xD1\x84\xD0\xB0\xD0\xB9\xD0\xBB \xE6\x96\x87\xE4\xBB\xB6 \xF0\x9F\x98\x80.txt", A::Unknown, k_md5}
    );
    Accept("blank lines and comments", "\n# one\n; two\n// three\n\n" + k_md5 + "  a.txt\n\n   \n#\n", Format::Sums, Sum{"a.txt", A::Unknown, k_md5});
    Accept("indented", "   " + k_md5 + "  a.txt\n", Format::Sums, Sum{"a.txt", A::Unknown, k_md5});
    Accept("tab", k_md5 + "\ta.txt\n", Format::Sums, Sum{"a.txt", A::Unknown, k_md5});
    Accept("padding", k_md5 + "         a.txt   \n" + k_sha1 + " a.txt\t\n", Format::Sums, Sum{"a.txt", A::Unknown, k_md5}, Sum{"a.txt", A::Unknown, k_sha1});
    Accept("name in quotes", k_md5 + "  \"a b.txt\"\n", Format::Sums, Sum{"a b.txt", A::Unknown, k_md5});
    Accept("standard input", k_md5 + "  -\n" + k_md5 + " *-\n", Format::Sums, Sum{"", A::Unknown, k_md5}, Sum{"", A::Unknown, k_md5});
    Accept("backslashes as they are", k_md5 + " *dir\\sub\\a.txt\n", Format::Sums, Sum{"dir\\sub\\a.txt", A::Unknown, k_md5});
    Accept("name that is a digest", k_md5 + "  " + k_sha256 + "\n", Format::Sums, Sum{k_sha256, A::Unknown, k_md5});
    Accept("name that is a digest, md5 -r", k_md5 + " " + k_sha256 + "\n", Format::Sums, Sum{k_sha256, A::Unknown, k_md5});
    Accept(
      "name that starts with a date",
      k_md5 + "  20240101 notes.txt\n" + k_md5 + " 20240101 notes.txt\n",
      Format::Sums,
      Sum{"20240101 notes.txt", A::Unknown, k_md5},
      Sum{"20240101 notes.txt", A::Unknown, k_md5}
    );
    Accept("name that starts with a digest, md5sum", k_md5 + "  " + k_sha1 + " a.txt\n", Format::Sums, Sum{k_sha1 + " a.txt", A::Unknown, k_md5});
    Accept("CRC32 and a name of hex digits", "deadbeef cafebabe\n", Format::Sums, Sum{"cafebabe", A::Unknown, "deadbeef"});
    Accept("K12-264", std::string(66, 'a') + " *a.txt\n", Format::Sums, Sum{"a.txt", A::Unknown, std::string(66, 'a')});

    Reject("digest of no size", "d41d8cd98f00b204e9800998ecf842  a.txt\n");
    Reject("odd digits", "d41d8cd98f00b204e9800998ecf8427  a.txt\n");
    Reject("number", "1234567890  a.txt\n");
    Reject("no name", k_md5 + "  a.txt\n" + k_md5 + "\n");
    Reject("something else in between", k_md5 + "  a.txt\nhello world\n" + k_md5 + "  b.txt\n");
    Reject("prose", "The quick brown fox jumps over the lazy dog.\n");
  }

  TEST(Sums, Escaped) {
    Accept("escaped name", "\\" + k_md5 + "  a\\\\b\\nc\\rd.txt\n", Format::Sums, Sum{"a\\b\nc\rd.txt", A::Unknown, k_md5});
    Accept("md5sum on Windows", "\\" + k_md5 + " *C:\\\\Users\\\\me\\\\a.txt\n", Format::Sums, Sum{"C:\\Users\\me\\a.txt", A::Unknown, k_md5});
    Accept("escaped and tagged", "\\MD5 (a\\\\b) = " + k_md5 + "\n", Format::Sums, Sum{"a\\b", A::Md5, k_md5});
    Reject("escape that is none", "\\" + k_md5 + "  a\\tb.txt\n");
    Reject("escape of nothing", "\\" + k_md5 + "  a.txt\\\n");
    Reject("only the mark", "\\\n");
  }

  TEST(Sums, Tagged) {
    Accept("BSD", "MD5 (a.txt) = " + k_md5 + "\nSHA256 (b (1).txt) = " + k_sha256 + "\n", Format::Sums, Sum{"a.txt", A::Md5, k_md5}, Sum{"b (1).txt", A::Sha256, k_sha256});
    Accept(
      "openssl dgst",
      "MD5(a.txt)= " + k_md5 + "\nSHA2-256(b.txt)= " + k_sha256 + "\nRIPEMD-160(c)= " + k_ripemd160 + "\nSHA3-256(d)= " + k_sha3_256 + "\n",
      Format::Sums,
      Sum{"a.txt", A::Md5, k_md5},
      Sum{"b.txt", A::Sha256, k_sha256},
      Sum{"c", A::Ripemd160, k_ripemd160},
      Sum{"d", A::Sha3_256, k_sha3_256}
    );
    Accept("openssl dgst -c", "MD5(a.txt)= d4:1d:8c:d9:8f:00:b2:04:e9:80:09:98:ec:f8:42:7e\n", Format::Sums, Sum{"a.txt", A::Md5, k_md5});
    Accept("name with what the line is made of", "SHA1 (a) = b) = " + k_sha1 + "\n", Format::Sums, Sum{"a) = b", A::Sha1, k_sha1});
    Accept(
      "algorithms of a size that varies",
      "BLAKE2b (a) = " + k_blake2b + "\nBLAKE2b-256 (a) = " + k_sha256 + "\nSHA512/256 (a) = " + k_sha256 + "\nSHAKE128 (a) = " + k_md5 + "\n",
      Format::Sums,
      Sum{"a", A::Blake2b, k_blake2b},
      Sum{"a", A::Blake2b, k_sha256},
      Sum{"a", A::Sha512_256, k_sha256},
      Sum{"a", A::Shake128, k_md5}
    );
    Accept(
      "Skein by state size",
      "Skein256 (a) = " + k_sha256 + "\nSkein512 (a) = " + k_sha512 + "\nSkein-512-256 (a) = " + k_sha256 + "\nSkein1024 (a) = " + k_sha512 + k_sha512 + "\n",
      Format::Sums,
      Sum{"a", A::Skein256, k_sha256},
      Sum{"a", A::Skein512, k_sha512},
      Sum{"a", A::Skein512, k_sha256},
      Sum{"a", A::Skein1024, k_sha512 + k_sha512}
    );
    Accept(
      "HAVAL size and passes in either order",
      "HAVAL-128/3 (a) = " + k_md5 + "\nhaval_256_3 (a) = " + k_sha256 + "\nHAVAL-5-256 (a) = " + k_sha256 + "\n",
      Format::Sums,
      Sum{"a", A::Haval128_3, k_md5},
      Sum{"a", A::Haval256_3, k_sha256},
      Sum{"a", A::Haval256_5, k_sha256}
    );
    Accept("algorithm that is not known", "FOO-1 (a.txt) = " + k_md5 + "\n", Format::Sums, Sum{"a.txt", A::Unknown, k_md5});
    Accept("cksum --base64", "SHA256 (a.txt) = " + k_sha256_base64 + "\nSHA1 (a.txt) = " + k_sha1_base64 + "\n", Format::Sums, Sum{"a.txt", A::Sha256, k_sha256}, Sum{"a.txt", A::Sha1, k_sha1});
    Accept("mixed with untagged", "MD5 (a.txt) = " + k_md5 + "\n" + k_sha1 + "  a.txt\n", Format::Sums, Sum{"a.txt", A::Md5, k_md5}, Sum{"a.txt", A::Unknown, k_sha1});

    Reject("digest of another algorithm", "MD5 (a.txt) = " + k_sha1 + "\n");
    Reject("no name", "MD5 () = " + k_md5 + "\n");
    Reject("no digest", "MD5 (a.txt) = \n");
    Reject("not closed", "MD5 (a.txt = " + k_md5 + "\n");
  }

  TEST(Sums, Encodings) {
    Accept(
      "base64",
      k_sha256_base64 + "  a.txt\n" + k_md5_hello_base64 + " *b.txt\n" + k_crc32_hello_base64 + "  c\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, k_sha256},
      Sum{"b.txt", A::Unknown, k_md5_hello},
      Sum{"c", A::Unknown, k_crc32_hello}
    );
    Accept(
      "base64 starting with //",
      "/////w==  a.txt\n" + k_crc32_hello_base64 + "  b.txt\n// " + k_crc32_hello_base64 + "  c.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "ffffffff"},
      Sum{"b.txt", A::Unknown, k_crc32_hello}
    );
    Accept(
      "base64 without padding",
      k_sha256_base64url + "  a.txt\n" + k_sha384_base64 + "  a.txt\n" + k_sha512_base64 + "  a.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, k_sha256},
      Sum{"a.txt", A::Unknown, k_sha384},
      Sum{"a.txt", A::Unknown, k_sha512}
    );
    Accept(
      "base32",
      k_sha1_base32 + "  a.txt\n" + k_tth_base32 + "  a.txt\n" + k_md5_base32 + "  a.txt\nlwpnacqdbzryxw3vhjvcj64qbznghohhhzwclnq  a.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, k_sha1},
      Sum{"a.txt", A::Unknown, k_tth},
      Sum{"a.txt", A::Unknown, k_md5},
      Sum{"a.txt", A::Unknown, k_tth}
    );
    Accept(
      "algorithm in front of the digest",
      "sha256:" + k_sha256 + "  a\nXXH3_0123456789abcdef  a\nsha3-256:" + k_sha3_256 + " a\nsha512-" + k_sha512_base64 + "  a\n",
      Format::Sums,
      Sum{"a", A::Sha256, k_sha256},
      Sum{"a", A::Xxh3_64, "0123456789abcdef"},
      Sum{"a", A::Sha3_256, k_sha3_256},
      Sum{"a", A::Sha512, k_sha512}
    );

    // 22-char unpadded base64 looks like ordinary words, so require padding for short digests.
    Reject("word of the size of a digest", "InternationalizationAB  a.txt\n");
    Reject("base64 padded to nothing", "XUFAKrxLKna5cZ2REBfFkg=  a.txt\n");
    Reject("base64 with bits left over", "47DEQpj8HBSa+/TImW+5JCeuQeRkm5NMpJWZG3hSuFV=  a.txt\n");
    Reject("base64 of both alphabets", "47DEQpj8HBSa+_TImW+5JCeuQeRkm5NMpJWZG3hSuFU=  a.txt\n");
    Reject("base32 in both cases", "3I42H3S6NNFQ2MSVX7XZKYAYSCX5qbyj  a.txt\n");
    Reject("algorithm in front of the digest of another", "md5:" + k_sha1 + "  a.txt\n");
  }

  TEST(Sums, Hints) {
    Accept(
      "corz checksum",
      "# made with checksum.. point-and-click hashing for windows (64-bit edition).\n# from corz.org.. http://corz.org/windows/software/checksum/\n#\n#md5#a.txt#2010.07.28@13.45:52\n" + k_md5 + " *a.txt\n#sha1#a.txt#2010.07.28@13.45:52\n" + k_sha1 + " *a.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Md5, k_md5},
      Sum{"a.txt", A::Sha1, k_sha1}
    );
    Accept(
      "OpenHashTab",
      "#gost 2012 (256)#a#1970.01.01@00.00:00\n" + k_sha256 + " *a\n#k12264#a#1970.01.01@00.00:00\n" + std::string(66, '0') + " *a\n#sha3256#a#1970.01.01@00.00:00\n" + k_sha3_256 +
        " *a\n"
        "#xxh364#a#1970.01.01@00.00:00\nXXH3_0123456789ABCDEF *a\n#ed2k (old)#a#1970.01.01@00.00:00\n"
        + k_md4 + " *a\n#blake3512#a#1970.01.01@00.00:00\n" + k_sha512 + " *a\n#quickxorhash#a#1970.01.01@00.00:00\n" + k_sha1 + " *a\n#bittorrent v2#a#1970.01.01@00.00:00\n" + k_sha256 + " *a\n",
      Format::Sums,
      Sum{"a", A::Streebog256, k_sha256},
      Sum{"a", A::K12, std::string(66, '0')},
      Sum{"a", A::Sha3_256, k_sha3_256},
      Sum{"a", A::Xxh3_64, "0123456789abcdef"},
      Sum{"a", A::Ed2kOld, k_md4},
      Sum{"a", A::Blake3, k_sha512},
      Sum{"a", A::QuickXor, k_sha1},
      Sum{"a", A::Btv2, k_sha256}
    );
    Accept(
      "OpenHashTab checksums and legacy hashes",
      "#cksum#a#1970.01.01@00.00:00\n" + k_crc32 + " *a\n#adler32#a#1970.01.01@00.00:00\n" + k_crc32 + " *a\n#fletcher32#a#1970.01.01@00.00:00\n" + k_crc32 + " *a\n#fletcher64#a#1970.01.01@00.00:00\n0123456789abcdef *a\n#md2#a#1970.01.01@00.00:00\n" + k_md5 + " *a\n#mdc2#a#1970.01.01@00.00:00\n" + k_md5 + " *a\n#sha0#a#1970.01.01@00.00:00\n" + k_sha1 + " *a\n#haval256/5#a#1970.01.01@00.00:00\n" + k_sha256 + " *a\n",
      Format::Sums,
      Sum{"a", A::Cksum, k_crc32},
      Sum{"a", A::Adler32, k_crc32},
      Sum{"a", A::Fletcher32, k_crc32},
      Sum{"a", A::Fletcher64, "0123456789abcdef"},
      Sum{"a", A::Md2, k_md5},
      Sum{"a", A::Mdc2, k_md5},
      Sum{"a", A::Sha0, k_sha1},
      Sum{"a", A::Haval256_5, k_sha256}
    );
    Accept(
      "OpenHashTab, as it exports by default",
      "# Generated by OpenHashTab 3.1.0 at 2026-12-08T12:00:00Z\n# https://github.com/namazso/OpenHashTab/\n#\n#sha256#dir\\a b.txt#1970.01.01@00.00:00\n" + Upper(k_sha256) + " *dir/a b.txt\n#sha256#c.txt#1970.01.01@00.00:00\n" + Upper(k_sha256_hello) + " *c.txt\n",
      Format::Sums,
      Sum{"dir/a b.txt", A::Sha256, k_sha256},
      Sum{"c.txt", A::Sha256, k_sha256_hello}
    );
    Accept(
      "OpenHashTab, without all that can be turned off",
      k_md5 + "  dir\\a b.txt\n" + k_md5_hello + "  c.txt\n",
      Format::Sums,
      Sum{"dir\\a b.txt", A::Unknown, k_md5},
      Sum{"c.txt", A::Unknown, k_md5_hello}
    );
    Accept("hint of another size", "#md5#a#1970.01.01@00.00:00\n" + k_sha1 + " *a\n", Format::Sums, Sum{"a", A::Unknown, k_sha1});
    Accept(
      "Gentoo",
      "# BLAKE2B HASH\n" + k_blake2b + "  stage3.tar.xz\n# SHA512 HASH\n" + k_sha512 + "  stage3.tar.xz\n",
      Format::Sums,
      Sum{"stage3.tar.xz", A::Blake2b, k_blake2b},
      Sum{"stage3.tar.xz", A::Sha512, k_sha512}
    );
    Accept(
      "comment that only mentions an algorithm",
      "# MD5 is broken, these are SHA-1\n" + k_sha1 + "  a\n# sha256 of the rest\n" + k_sha256 + "  b\n",
      Format::Sums,
      Sum{"a", A::Unknown, k_sha1},
      Sum{"b", A::Unknown, k_sha256}
    );
    AcceptWith(k_lenient, "heading", "MD5:\n" + k_md5 + "  a\n\n[no heading]\n", Format::Sums, Sum{"a", A::Md5, k_md5});
    Accept(
      "ExactFile",
      "; Checksums generated by ExactFile 1.0.0.15\n; http://www.exactfile.com\n; 2/3/2010 4:08:41 PM\n\n" + k_md5 + " *a.txt\n" + k_sha256 + " ?SHA256*b c.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, k_md5},
      Sum{"b c.txt", A::Sha256, k_sha256}
    );
    Reject("ExactFile with the digest of another algorithm", k_md5 + " ?SHA256*a.txt\n");
  }

  TEST(Sums, SeveralDigests) {
    Accept("fciv", "//\n// File Checksum Integrity Verifier version 2.05.\n//\n" + k_md5 + " c:\\dir\\a.txt\n", Format::Sums, Sum{"c:\\dir\\a.txt", A::Unknown, k_md5});
    Accept(
      "fciv -both",
      "//\n// File Checksum Integrity Verifier version 2.05.\n//\n                MD5                             SHA-1\n-------------------------------------------------------------------------\n" + k_md5 + " " + k_sha1 + " c:\\dir\\a b.txt\n",
      Format::Sums,
      Sum{"c:\\dir\\a b.txt", A::Md5, k_md5},
      Sum{"c:\\dir\\a b.txt", A::Sha1, k_sha1}
    );
    Accept(
      "rhash --simple",
      k_crc32_hello + " " + k_md5_hello + " " + k_sha1_hello + "  a.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, k_crc32_hello},
      Sum{"a.txt", A::Unknown, k_md5_hello},
      Sum{"a.txt", A::Unknown, k_sha1_hello}
    );
  }

  TEST(Sums, Signed) {
    const std::string signature =
      "-----BEGIN PGP SIGNATURE-----\nVersion: GnuPG v2\n\niQEzBAEBCAAdFiEE\n=abcd\n-----END PGP SIGNATURE-----\n";
    Accept("signed in clear text", "-----BEGIN PGP SIGNED MESSAGE-----\nHash: SHA256\n\n" + k_sha256 + " *a.iso\n" + signature, Format::Sums, Sum{"a.iso", A::Unknown, k_sha256});
    Accept(
      "Fedora",
      "-----BEGIN PGP SIGNED MESSAGE-----\nHash: SHA256\n\n# Fedora-Workstation-Live-x86_64-39-1.5.iso: 2105016320 bytes\nSHA256 (Fedora-Workstation-Live-x86_64-39-1.5.iso) = " + k_sha256 + "\n" + signature,
      Format::Sums,
      Sum{"Fedora-Workstation-Live-x86_64-39-1.5.iso", A::Sha256, k_sha256}
    );
    Accept("signature after the sums", k_sha256 + "  a.iso\n" + signature + signature, Format::Sums, Sum{"a.iso", A::Unknown, k_sha256});
    Accept(
      "line with a dash in front",
      "-----BEGIN PGP SIGNED MESSAGE-----\nHash: SHA512\n\n- -a.bin DEADBEEF\nb.bin 00000000\n" + signature,
      Format::Sfv,
      Sum{"-a.bin", A::Unknown, "deadbeef"},
      Sum{"b.bin", A::Unknown, k_crc32}
    );
    Accept(
      "signify",
      "untrusted comment: verify with openbsd-73-base.pub\nRWQS90bYzZ4XFms5z9OodrFABHMQnW6htU+4Tmp88NuQiTEezMm2cQ3K3zm7fxmP/IeGEgKmRgBs4yhfYhiL1GJ4GXZa1p1Cuws=\nSHA256 (bsd) = " + k_sha256 + "\n",
      Format::Sums,
      Sum{"bsd", A::Sha256, k_sha256}
    );
    Reject("only a signature", signature);

    // Armor lines look like valid base64 digests and must be skipped.
    const auto certificate = "-----BEGIN CERTIFICATE-----\n" + k_sha384_base64 + "\n" + k_sha384_base64 + "\n" + k_md5_hello_base64 + "\n-----END CERTIFICATE-----\n";
    Accept("key after the sums", k_sha256 + "  a.iso\n" + certificate, Format::Sums, Sum{"a.iso", A::Unknown, k_sha256});
    Reject("only a certificate", certificate);
    Reject("only a certificate, skipping lines", certificate, k_lenient);
  }
} // namespace
