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
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <type_traits>

// Parser of textual checksum files. It reads the file as one slice of bytes and keeps no state that grows with it:
// names are handed out as slices of the input, and nothing is handed out before the whole input is known to be a
// checksum file of one format.
namespace sumfile {
  // A longer run of digits is not taken for a digest
  inline constexpr size_t k_max_digest_size = 128;

  enum class Encoding : uint8_t {
    // UTF-8, or any other encoding that has ASCII as it is. Which one is for the caller to find out.
    Bytes,
    Utf16LE,
    Utf16BE,
  };

  // In the order they are preferred when the input fits several of them equally well
  enum class Format : uint8_t {
    None,
    CertUtil,   // certutil -hashfile
    Table,      // columns under a header and a rule of dashes: Get-FileHash, 7z h
    Delimited,  // delimited columns under a header: Export-Csv, hashdeep, NSRL
    Properties, // "key: value" lines: Format-List, the 7-Zip checksum dialog, HashMyFiles
    Links,      // ed2k and magnet links
    Digests,    // nothing but digests
    Sums,       // digest first: md5sum, md5 -r, fciv, corz. Or tagged: md5, openssl dgst, cksum
    Listing,    // "name: digest": gpg --print-md
    Sfv,        // name first: SFV, rhash with several algorithms
  };

  // What the input says a digest is of. Those of a variable size tell the variants apart by the size of the digest.
  enum class Algorithm : uint8_t {
    Unknown,
    Adler32,
    Aich,
    Blake2b,
    Blake2bp,
    Blake2s,
    Blake2sp,
    Blake3,
    Btih,
    Crc32,
    Crc32c,
    Crc64,
    Ed2k,
    Ed2kOld,
    EdonR256,
    EdonR512,
    Gost94,
    Has160,
    K12,
    Md2,
    Md4,
    Md5,
    QuickXor,
    Ripemd160,
    Sha1,
    Sha224,
    Sha256,
    Sha384,
    Sha512,
    Sha512_224,
    Sha512_256,
    Sha3,
    Sha3_224,
    Sha3_256,
    Sha3_384,
    Sha3_512,
    Shake128,
    Shake256,
    Sm3,
    Snefru128,
    Snefru256,
    Streebog256,
    Streebog512,
    Tiger,
    Tth,
    Whirlpool,
    Xxh32,
    Xxh64,
    Xxh3_64,
    Xxh3_128,
  };

  struct Digest {
    uint8_t size{};
    std::array<uint8_t, k_max_digest_size> bytes{};

    [[nodiscard]] std::span<const uint8_t> View() const { return {bytes.data(), size}; }
  };

  // A file name as the input has it
  struct Name {
    enum class Escape : uint8_t {
      None,
      Backslash,   // \\, \n and \r, as md5sum writes them
      Percent,     // %XX of UTF-8
      PercentPlus, // the same, and + is a space
      Quote,       // "" is a quote
      Wrap,        // goes on in the next line, after up to `indent` blanks
    };

    // In the encoding of the input, so of 16 bit units if that is UTF-16
    std::span<const uint8_t> raw;
    Encoding encoding{};
    Escape escape{};
    uint16_t indent{};

    // Entries of formats that do not name the file, or name it in a way that is of no use, have no name
    [[nodiscard]] bool Empty() const { return raw.empty(); }

    // The name with the escapes resolved. Only for Encoding::Bytes, and still in the encoding of the input.
    [[nodiscard]] std::string Bytes() const;

    // The name with the escapes resolved. Only for the UTF-16 encodings.
    [[nodiscard]] std::u16string Utf16() const;
  };

  struct Entry {
    Name name;
    Algorithm algorithm{};
    Digest digest;
  };

  // In code units of the input, which are bytes unless it is UTF-16
  struct Limits {
    size_t max_line_length = 0x20000;
    // Comments, blank lines and whatever else is no entry may not take more than this between two entries
    size_t max_gap = 0x40000;
    size_t max_entries = 0x100000;
  };

  struct Options {
    // Skip the lines that the format has no use for instead of taking them as a sign of the input being something
    // else. This is how md5sum -c reads, and for input that is known to be a checksum file by other means. Input
    // that has no such line gives the same either way.
    bool lenient{};
    Limits limits;
  };

  enum class Status : uint8_t {
    Ok,
    NotRecognized,
    TooManyEntries,
  };

  struct Result {
    Status status{Status::NotRecognized};
    Format format{};
    Encoding encoding{};
    size_t entries{};
  };

  using EntryCallback = void(void* context, const Entry& entry);

  // The callback is only called if the result is Status::Ok, once for each of Result::entries, in the order of the
  // input. A line with several digests of a file gives an entry for each.
  Result Parse(std::span<const uint8_t> data, const Options& options, EntryCallback* callback, void* context);

  template <typename Fn>
    requires std::is_invocable_v<Fn&, const Entry&>
  Result Parse(std::span<const uint8_t> data, const Options& options, Fn&& fn) {
    return Parse(
      data,
      options,
      [](void* context, const Entry& entry) { (*static_cast<std::remove_reference_t<Fn>*>(context))(entry); },
      const_cast<void*>(static_cast<const void*>(&fn))
    );
  }

  using DigestCallback = void(void* context, const Digest& digest);

  // Finds what may be a digest in text that is no checksum file, like a sentence or what was copied from a page,
  // and calls back for each in the order of the text. A digest is 4 to k_max_digest_size bytes in hex, written as
  //  - a word, or
  //  - words of one size with only spaces between them, as tools print the bytes of a digest apart or in groups.
  //    Single bytes may have a colon or a dash between them instead, as the fingerprint of a certificate has.
  //    Words that are long enough for a digest are also found by themselves, after it.
  // A word ends at anything but an ASCII letter, a digit or an underscore, and has an even number of digits. The
  // letters of a digest are all in one case.
  //
  // The encoding is not detected, as such text may be too short to tell it by.
  void FindDigests(std::span<const uint8_t> data, Encoding encoding, DigestCallback* callback, void* context);

  template <typename Fn>
    requires std::is_invocable_v<Fn&, const Digest&>
  void FindDigests(std::span<const uint8_t> data, Encoding encoding, Fn&& fn) {
    FindDigests(
      data,
      encoding,
      [](void* context, const Digest& digest) { (*static_cast<std::remove_reference_t<Fn>*>(context))(digest); },
      const_cast<void*>(static_cast<const void*>(&fn))
    );
  }

  // Size in bytes of the digests of an algorithm, 0 if it varies or is not known
  size_t DigestSize(Algorithm algorithm);
} // namespace sumfile
