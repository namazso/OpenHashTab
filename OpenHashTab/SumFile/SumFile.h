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

// Zero-copy, fixed-memory parser for text checksum files.
// Emits entries only after validating the whole input against a single format.
namespace sumfile {
  inline constexpr size_t k_max_digest_size = 128;

  enum class Encoding : uint8_t {
    Bytes, // UTF-8 or any ASCII-compatible 8-bit encoding
    Utf16LE,
    Utf16BE,
  };

  // Ordered by tie-break priority when multiple formats match equally well.
  enum class Format : uint8_t {
    None,
    CertUtil,   // certutil -hashfile
    Table,      // fixed columns under dashed header: Get-FileHash, 7z h
    Delimited,  // CSV/TSV with header: Export-Csv, hashdeep, NSRL
    Properties, // "key: value" blocks: Format-List, 7-Zip dialog, HashMyFiles
    Links,      // ed2k and magnet links
    Digests,    // bare digests only
    Sums,       // digest-first (md5sum, fciv, corz) or tagged (BSD, openssl dgst)
    Listing,    // "name: digest": gpg --print-md
    Sfv,        // name-first: SFV, multi-hash rhash
  };

  // Variable-length algorithms (e.g. BLAKE2b, SHAKE) distinguish variants by digest size.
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
    Btv2,
    Cksum,
    Crc32,
    Crc32c,
    Crc64,
    Ed2k,
    Ed2kOld,
    EdonR256,
    EdonR512,
    Fletcher32,
    Fletcher64,
    Gost94,
    Has160,
    Haval128_3,
    Haval256_3,
    Haval256_5,
    K12,
    Md2,
    Md4,
    Md5,
    Mdc2,
    QuickXor,
    Ripemd160,
    Sha0,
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
    Skein256,
    Skein512,
    Skein1024,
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

  struct Name {
    enum class Escape : uint8_t {
      None,
      Backslash,   // \\, \n, \r (md5sum)
      Percent,     // UTF-8 %XX
      PercentPlus, // UTF-8 %XX, with '+' as space
      Quote,       // doubled "" quotes
      Wrap,        // wrapped continuation lines with up to indent leading blanks
    };

    std::span<const uint8_t> raw; // slice of input in encoding
    Encoding encoding{};
    Escape escape{};
    uint16_t indent{};

    [[nodiscard]] bool Empty() const { return raw.empty(); }

    // Unescapes the name (requires Encoding::Bytes; preserves input encoding).
    [[nodiscard]] std::string Bytes() const;

    // Unescapes the name (requires UTF-16 encoding).
    [[nodiscard]] std::u16string Utf16() const;
  };

  struct Entry {
    Name name;
    Algorithm algorithm{};
    Digest digest;
  };

  // Sizes are in input code units (bytes, or 16-bit units for UTF-16).
  struct Limits {
    size_t max_line_length = 0x20000;
    size_t max_gap = 0x40000; // max non-entry text allowed between entries
    size_t max_entries = 0x100000;
  };

  struct Options {
    // Skip unrecognized lines instead of rejecting the file (like md5sum -c).
    // Has no effect on strictly valid input.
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

  // Invokes callback in input order only when returning Status::Ok (once per digest).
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

  // Extracts hex digests (4..k_max_digest_size bytes, uniform case) from free-form text in input order.
  // Matches standalone hex words and uniformly grouped hex (space-separated, or ':'/'-' for single bytes);
  // groups large enough to be digests are also emitted individually. Encoding is passed explicitly.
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

  // Digest size in bytes, or 0 for unknown/variable-length algorithms.
  size_t DigestSize(Algorithm algorithm);
} // namespace sumfile
