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
#include "Digest.h"

using namespace sumfile;
using namespace sumfile::detail;

namespace {
  // Standard digest sizes used for base32/base64 to avoid matching ordinary words.
  constexpr bool IsCommonDigestSize(size_t size) {
    return size == 16 || size == 20 || size == 24 || size == 28 || size == 32 || size == 48 || size == 64;
  }

  constexpr bool IsGroupSeparator(uint32_t c) {
    return IsBlank(c) || c == ':' || c == '-';
  }

  struct Key {
    std::array<char, 24> chars{};
    size_t size{};

    [[nodiscard]] std::string_view View() const { return {chars.data(), size}; }
  };

  // Strips allowed punctuation and lowercases into key; fails on other chars or overflow.
  bool Normalize(const Text& text, Range range, Key& key) {
    for (auto i = range.begin; i < range.end; ++i) {
      const auto c = text[i];
      if (IsAlnum(c)) {
        if (key.size == key.chars.size())
          return false;
        key.chars[key.size++] = static_cast<char>(ToLower(c));
      } else if (c != ' ' && c != '-' && c != '_' && c != '/' && c != '(' && c != ')') {
        return false;
      }
    }
    return key.size != 0;
  }

  struct AlgorithmName {
    std::string_view key;
    Algorithm algorithm;
  };

  constexpr AlgorithmName k_algorithm_names[] = {
    {           "adler",     Algorithm::Adler32},
    {         "adler32",     Algorithm::Adler32},
    {            "aich",        Algorithm::Aich},
    {    "bittorrentv2",        Algorithm::Btv2},
    {         "blake2b",     Algorithm::Blake2b},
    {      "blake2b128",     Algorithm::Blake2b},
    {      "blake2b160",     Algorithm::Blake2b},
    {      "blake2b224",     Algorithm::Blake2b},
    {      "blake2b256",     Algorithm::Blake2b},
    {      "blake2b384",     Algorithm::Blake2b},
    {      "blake2b512",     Algorithm::Blake2b},
    {        "blake2bp",    Algorithm::Blake2bp},
    {         "blake2s",     Algorithm::Blake2s},
    {      "blake2s128",     Algorithm::Blake2s},
    {      "blake2s160",     Algorithm::Blake2s},
    {      "blake2s224",     Algorithm::Blake2s},
    {      "blake2s256",     Algorithm::Blake2s},
    {        "blake2sp",    Algorithm::Blake2sp},
    {          "blake3",      Algorithm::Blake3},
    {       "blake3256",      Algorithm::Blake3},
    {       "blake3512",      Algorithm::Blake3},
    {            "btih",        Algorithm::Btih},
    {            "btv2",        Algorithm::Btv2},
    {           "cksum",       Algorithm::Cksum},
    {             "crc",       Algorithm::Crc32},
    {           "crc32",       Algorithm::Crc32},
    {          "crc32c",      Algorithm::Crc32c},
    {           "crc64",       Algorithm::Crc64},
    {         "crc64xz",       Algorithm::Crc64},
    {            "ed2k",        Algorithm::Ed2k},
    {        "ed2khash",        Algorithm::Ed2k},
    {         "ed2kold",     Algorithm::Ed2kOld},
    {         "edonkey",        Algorithm::Ed2k},
    {        "edonr256",    Algorithm::EdonR256},
    {        "edonr512",    Algorithm::EdonR512},
    {      "fletcher32",  Algorithm::Fletcher32},
    {      "fletcher64",  Algorithm::Fletcher64},
    {            "gost",      Algorithm::Gost94},
    {       "gost12256", Algorithm::Streebog256},
    {       "gost12512", Algorithm::Streebog512},
    {     "gost2012256", Algorithm::Streebog256},
    {     "gost2012512", Algorithm::Streebog512},
    {          "gost94",      Algorithm::Gost94},
    { "gost94cryptopro",      Algorithm::Gost94},
    {     "gostr341194",      Algorithm::Gost94},
    {"gostr34112012256", Algorithm::Streebog256},
    {"gostr34112012512", Algorithm::Streebog512},
    {          "has160",      Algorithm::Has160},
    {       "haval1283",  Algorithm::Haval128_3},
    {       "haval2563",  Algorithm::Haval256_3},
    {       "haval2565",  Algorithm::Haval256_5},
    {       "haval3128",  Algorithm::Haval128_3},
    {       "haval3256",  Algorithm::Haval256_3},
    {       "haval5256",  Algorithm::Haval256_5},
    {             "k12",         Algorithm::K12},
    {          "k12256",         Algorithm::K12},
    {          "k12264",         Algorithm::K12},
    {          "k12512",         Algorithm::K12},
    {  "kangarootwelve",         Algorithm::K12},
    {             "md2",         Algorithm::Md2},
    {             "md4",         Algorithm::Md4},
    {             "md5",         Algorithm::Md5},
    {            "mdc2",        Algorithm::Mdc2},
    {     "mdgost12256", Algorithm::Streebog256},
    {     "mdgost12512", Algorithm::Streebog512},
    {        "mdgost94",      Algorithm::Gost94},
    {        "quickxor",    Algorithm::QuickXor},
    {    "quickxorhash",    Algorithm::QuickXor},
    {          "ripemd",   Algorithm::Ripemd160},
    {       "ripemd160",   Algorithm::Ripemd160},
    {          "rmd160",   Algorithm::Ripemd160},
    {             "sha",        Algorithm::Sha1},
    {            "sha0",        Algorithm::Sha0},
    {            "sha1",        Algorithm::Sha1},
    {          "sha224",      Algorithm::Sha224},
    {         "sha2224",      Algorithm::Sha224},
    {          "sha256",      Algorithm::Sha256},
    {         "sha2256",      Algorithm::Sha256},
    {          "sha384",      Algorithm::Sha384},
    {         "sha2384",      Algorithm::Sha384},
    {          "sha512",      Algorithm::Sha512},
    {         "sha2512",      Algorithm::Sha512},
    {       "sha512224",  Algorithm::Sha512_224},
    {      "sha2512224",  Algorithm::Sha512_224},
    {      "sha512t224",  Algorithm::Sha512_224},
    {       "sha512256",  Algorithm::Sha512_256},
    {      "sha2512256",  Algorithm::Sha512_256},
    {      "sha512t256",  Algorithm::Sha512_256},
    {            "sha3",        Algorithm::Sha3},
    {         "sha3224",    Algorithm::Sha3_224},
    {         "sha3256",    Algorithm::Sha3_256},
    {         "sha3384",    Algorithm::Sha3_384},
    {         "sha3512",    Algorithm::Sha3_512},
    {        "shake128",    Algorithm::Shake128},
    {        "shake256",    Algorithm::Shake256},
    {       "skein1024",   Algorithm::Skein1024},
    {   "skein10241024",   Algorithm::Skein1024},
    {    "skein1024512",   Algorithm::Skein1024},
    {        "skein256",    Algorithm::Skein256},
    {     "skein256256",    Algorithm::Skein256},
    {        "skein512",    Algorithm::Skein512},
    {     "skein512256",    Algorithm::Skein512},
    {     "skein512512",    Algorithm::Skein512},
    {             "sm3",         Algorithm::Sm3},
    {       "snefru128",   Algorithm::Snefru128},
    {       "snefru256",   Algorithm::Snefru256},
    {     "streebog256", Algorithm::Streebog256},
    {     "streebog512", Algorithm::Streebog512},
    {           "tiger",       Algorithm::Tiger},
    {        "tiger192",       Algorithm::Tiger},
    {       "tigertree",         Algorithm::Tth},
    {       "treetiger",         Algorithm::Tth},
    {             "tth",         Algorithm::Tth},
    {       "whirlpool",   Algorithm::Whirlpool},
    {          "xxh128",    Algorithm::Xxh3_128},
    {            "xxh3",     Algorithm::Xxh3_64},
    {         "xxh3128",    Algorithm::Xxh3_128},
    {           "xxh32",       Algorithm::Xxh32},
    {          "xxh364",     Algorithm::Xxh3_64},
    {           "xxh64",       Algorithm::Xxh64},
    {       "xxhash128",    Algorithm::Xxh3_128},
    {         "xxhash3",     Algorithm::Xxh3_64},
    {        "xxhash32",       Algorithm::Xxh32},
    {        "xxhash64",       Algorithm::Xxh64},
  };

  Algorithm FindAlgorithm(std::string_view key) {
    for (const auto& name : k_algorithm_names)
      if (name.key == key)
        return name.algorithm;
    return Algorithm::Unknown;
  }

  struct FieldName {
    std::string_view key;
    Field field;
  };

  constexpr FieldName k_field_names[] = {
    {         "path",      Field::Path},
    {     "fullpath",      Field::Path},
    {     "fullname",      Field::Path},
    {     "filepath",      Field::Path},
    {  "literalpath",      Field::Path},
    {         "name",      Field::Name},
    {     "filename",      Field::Name},
    {         "file",      Field::Name},
    {    "algorithm", Field::Algorithm},
    {"hashalgorithm", Field::Algorithm},
    {         "hash",      Field::Hash},
    {     "filehash",      Field::Hash},
    {    "hashvalue",      Field::Hash},
    {     "checksum",      Field::Hash},
    {       "digest",      Field::Hash},
  };
} // namespace

size_t sumfile::DigestSize(Algorithm algorithm) {
  using enum Algorithm;
  switch (algorithm) {
  case Adler32:
  case Cksum:
  case Crc32:
  case Crc32c:
  case Fletcher32:
  case Xxh32:
    return 4;
  case Crc64:
  case Fletcher64:
  case Xxh64:
  case Xxh3_64:
    return 8;
  case Ed2k:
  case Ed2kOld:
  case Haval128_3:
  case Md2:
  case Md4:
  case Md5:
  case Mdc2:
  case Snefru128:
  case Xxh3_128:
    return 16;
  case Aich:
  case Btih:
  case Has160:
  case QuickXor:
  case Ripemd160:
  case Sha0:
  case Sha1:
    return 20;
  case Tiger:
  case Tth:
    return 24;
  case Sha224:
  case Sha512_224:
  case Sha3_224:
    return 28;
  case Blake2sp:
  case Btv2:
  case EdonR256:
  case Gost94:
  case Haval256_3:
  case Haval256_5:
  case Sha256:
  case Sha512_256:
  case Sha3_256:
  case Sm3:
  case Snefru256:
  case Streebog256:
    return 32;
  case Sha384:
  case Sha3_384:
    return 48;
  case EdonR512:
  case Sha512:
  case Sha3_512:
  case Streebog512:
  case Whirlpool:
    return 64;
  case Unknown:
  case Blake2b:
  case Blake2bp:
  case Blake2s:
  case Blake3:
  case K12:
  case Sha3:
  case Shake128:
  case Shake256:
  case Skein256:
  case Skein512:
  case Skein1024:
    break;
  }
  return 0;
}

bool detail::DecodeHex(const Text& text, Range range, Digest& digest) {
  const auto size = range.Size() / 2;
  if (range.Size() % 2 || !IsDigestSize(size))
    return false;
  for (size_t i = 0; i < size; ++i) {
    const auto high = HexValue(text[range.begin + 2 * i]);
    const auto low = HexValue(text[range.begin + 2 * i + 1]);
    if (high < 0 || low < 0)
      return false;
    digest.bytes[i] = static_cast<uint8_t>(high << 4 | low);
  }
  digest.size = static_cast<uint8_t>(size);
  return true;
}

bool detail::DecodeBase32(const Text& text, Range range, Digest& digest) {
  size_t padding = 0;
  while (range.end > range.begin && padding < 6 && text[range.end - 1] == '=') {
    --range.end;
    ++padding;
  }
  const auto bits = range.Size() * 5;
  // Reject trailing orphan symbols, non-8-char padded length, or uncommon digest sizes.
  if (bits % 8 >= 5 || (padding && (range.Size() + padding) % 8) || !IsCommonDigestSize(bits / 8))
    return false;

  uint32_t buffer = 0;
  unsigned buffered = 0;
  size_t size = 0;
  auto upper = false;
  auto lower = false;
  for (auto i = range.begin; i < range.end; ++i) {
    const auto c = text[i];
    uint32_t value;
    if (IsUpper(c)) {
      value = c - 'A';
      upper = true;
    } else if (IsLower(c)) {
      value = c - 'a';
      lower = true;
    } else if (c >= '2' && c <= '7') {
      value = c - '2' + 26;
    } else {
      return false;
    }
    buffer = buffer << 5 | value;
    buffered += 5;
    if (buffered >= 8) {
      buffered -= 8;
      digest.bytes[size++] = static_cast<uint8_t>(buffer >> buffered);
    }
  }
  if ((buffer & ((1u << buffered) - 1)) != 0 || (upper && lower))
    return false;
  digest.size = static_cast<uint8_t>(size);
  return true;
}

bool detail::DecodeBase64(const Text& text, Range range, Digest& digest) {
  size_t padding = 0;
  while (range.end > range.begin && padding < 2 && text[range.end - 1] == '=') {
    --range.end;
    ++padding;
  }
  const auto count = range.Size();
  if (count % 4 == 1)
    return false;
  const auto due = (4 - count % 4) % 4;
  if (padding && padding != due)
    return false;
  const auto size = count * 6 / 8;
  // Unpadded base64 is only accepted for >= 32-byte digests so short words aren't misread.
  if (padding ? !(IsCommonDigestSize(size) || size == 4 || size == 8) : !(size == 32 || size == 48 || size == 64))
    return false;

  uint32_t buffer = 0;
  unsigned buffered = 0;
  size_t decoded = 0;
  auto standard = false;
  auto url = false;
  // Require at least one alphanumeric char so a line of dashes isn't decoded as base64url.
  auto plain = false;
  for (auto i = range.begin; i < range.end; ++i) {
    const auto c = text[i];
    uint32_t value;
    if (IsUpper(c)) {
      value = c - 'A';
      plain = true;
    } else if (IsLower(c)) {
      value = c - 'a' + 26;
      plain = true;
    } else if (IsDigit(c)) {
      value = c - '0' + 52;
      plain = true;
    } else if (c == '+' || c == '/') {
      value = c == '+' ? 62 : 63;
      standard = true;
    } else if (c == '-' || c == '_') {
      value = c == '-' ? 62 : 63;
      url = true;
    } else {
      return false;
    }
    buffer = buffer << 6 | value;
    buffered += 6;
    if (buffered >= 8) {
      buffered -= 8;
      digest.bytes[decoded++] = static_cast<uint8_t>(buffer >> buffered);
    }
  }
  if ((buffer & ((1u << buffered) - 1)) != 0 || (standard && url) || !plain)
    return false;
  digest.size = static_cast<uint8_t>(decoded);
  return true;
}

bool detail::DecodeDigest(const Text& text, Range range, Digest& digest) {
  // Try strictest alphabet first (hex subset of base32 subset of base64).
  return DecodeHex(text, range, digest) || DecodeBase32(text, range, digest) || DecodeBase64(text, range, digest);
}

bool detail::DecodeToken(const Text& text, Range range, Algorithm& algorithm, Digest& digest) {
  // Try every separator position since algorithm names can contain separators (e.g. "sha3-256:").
  const auto limit = range.begin + std::min(range.Size(), 20uz);
  for (auto i = range.begin + 2; i < limit; ++i) {
    const auto c = text[i];
    if (c != ':' && c != '-' && c != '_')
      continue;
    const auto named = FindAlgorithm(text, {range.begin, i});
    if (named != Algorithm::Unknown && DecodeDigest(text, {i + 1, range.end}, digest) && Fits(named, digest)) {
      algorithm = named;
      return true;
    }
  }
  algorithm = Algorithm::Unknown;
  return DecodeDigest(text, range, digest);
}

bool detail::DecodeWrappedHex(const Text& text, Range range, Digest& digest) {
  size_t digits = 0;
  for (auto i = range.begin; i < range.end; ++i) {
    const auto c = text[i];
    if (IsBlank(c) || c == '\r' || c == '\n')
      continue;
    const auto value = HexValue(c);
    if (value < 0 || digits == 2 * k_max_digest_size)
      return false;
    auto& byte = digest.bytes[digits / 2];
    byte = static_cast<uint8_t>(digits % 2 ? byte | value : value << 4);
    ++digits;
  }
  if (digits % 2 || !IsDigestSize(digits / 2))
    return false;
  digest.size = static_cast<uint8_t>(digits / 2);
  return true;
}

void HexGroups::EndGroup(size_t digits) {
  if (digits == 0)
    return;
  if (_groups == 0)
    _group = static_cast<uint16_t>(digits);
  else if (digits != _group)
    _uniform = false;
  if (_groups != UINT16_MAX)
    ++_groups;
}

void HexGroups::Append(const Text& text, Range range) {
  size_t digits = 0;
  for (auto i = range.begin; i < range.end; ++i) {
    const auto value = HexValue(text[i]);
    if (value < 0) {
      EndGroup(digits);
      digits = 0;
      continue;
    }
    // Saturate count at max + 1 to flag overflow without writing past the buffer.
    if (_digits < 2 * k_max_digest_size) {
      auto& byte = _digest.bytes[_digits / 2];
      byte = static_cast<uint8_t>(_digits % 2 ? byte | value : value << 4);
    }
    if (_digits <= 2 * k_max_digest_size)
      ++_digits;
    if (digits != UINT16_MAX)
      ++digits;
  }
  EndGroup(digits);
}

bool HexGroups::Finish(Digest& digest) const {
  const size_t size = _digits / 2;
  if (_digits % 2 || !IsDigestSize(size))
    return false;
  // Require uniform 2/4/8-digit groups and >= 16 bytes so adjacent short digests/hex names aren't merged.
  if (_groups > 1 && (!_uniform || (_group != 2 && _group != 4 && _group != 8) || size < 16))
    return false;
  digest = _digest;
  digest.size = static_cast<uint8_t>(size);
  return true;
}

bool detail::IsHexGroups(const Text& text, Range range) {
  auto any = false;
  for (auto i = range.begin; i < range.end; ++i) {
    const auto c = text[i];
    if (IsHex(c))
      any = true;
    else if (!IsGroupSeparator(c))
      return false;
  }
  return any;
}

bool detail::DecodeHexGroups(const Text& text, Range range, Digest& digest) {
  if (!IsHexGroups(text, range))
    return false;
  HexGroups groups;
  groups.Append(text, range);
  return groups.Finish(digest);
}

Algorithm detail::FindAlgorithm(const Text& text, Range range) {
  Key key;
  return Normalize(text, range, key) ? ::FindAlgorithm(key.View()) : Algorithm::Unknown;
}

bool detail::Fits(Algorithm algorithm, const Digest& digest) {
  const auto size = DigestSize(algorithm);
  return size == 0 || size == digest.size;
}

FieldKind detail::ClassifyField(const Text& text, Range range) {
  Key key;
  if (!Normalize(text, range, key))
    return {};
  for (const auto& name : k_field_names)
    if (name.key == key.View())
      return {name.field, Algorithm::Unknown};
  const auto algorithm = ::FindAlgorithm(key.View());
  return algorithm == Algorithm::Unknown ? FieldKind{} : FieldKind{Field::Digest, algorithm};
}
