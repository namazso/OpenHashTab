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
#include <WindowsSupport.h>

#include "SumfileParser.h"

#include <HashAlgorithm.h>
#include <SumFile.h>

#include <optional>
#include <ranges>

namespace {
  struct KnownAlgorithm {
    // Shared names (e.g. K12, BLAKE3) are disambiguated by digest size.
    sumfile::Algorithm name;
    HashAlgorithm::Id id;
  };

  constexpr KnownAlgorithm k_algorithms[] = {
    {      sumfile::Algorithm::Crc32,       HashAlgorithm::Crc32},
    {      sumfile::Algorithm::Crc64,       HashAlgorithm::Crc64},
    {      sumfile::Algorithm::Cksum,       HashAlgorithm::Cksum},
    {    sumfile::Algorithm::Adler32,     HashAlgorithm::Adler32},
    { sumfile::Algorithm::Fletcher32,  HashAlgorithm::Fletcher32},
    { sumfile::Algorithm::Fletcher64,  HashAlgorithm::Fletcher64},
    {      sumfile::Algorithm::Xxh32,       HashAlgorithm::Xxh32},
    {      sumfile::Algorithm::Xxh64,       HashAlgorithm::Xxh64},
    {    sumfile::Algorithm::Xxh3_64,     HashAlgorithm::Xxh3_64},
    {   sumfile::Algorithm::Xxh3_128,    HashAlgorithm::Xxh3_128},
    {        sumfile::Algorithm::Md2,         HashAlgorithm::Md2},
    {        sumfile::Algorithm::Md4,         HashAlgorithm::Md4},
    {        sumfile::Algorithm::Md5,         HashAlgorithm::Md5},
    {  sumfile::Algorithm::Ripemd160,   HashAlgorithm::Ripemd160},
    {       sumfile::Algorithm::Sha0,        HashAlgorithm::Sha0},
    {       sumfile::Algorithm::Sha1,        HashAlgorithm::Sha1},
    {     sumfile::Algorithm::Sha224,      HashAlgorithm::Sha224},
    {     sumfile::Algorithm::Sha256,      HashAlgorithm::Sha256},
    {     sumfile::Algorithm::Sha384,      HashAlgorithm::Sha384},
    {     sumfile::Algorithm::Sha512,      HashAlgorithm::Sha512},
    {    sumfile::Algorithm::Blake2b,     HashAlgorithm::Blake2b},
    {    sumfile::Algorithm::Blake2s,     HashAlgorithm::Blake2s},
    {   sumfile::Algorithm::Blake2bp,    HashAlgorithm::Blake2bp},
    {   sumfile::Algorithm::Blake2sp,    HashAlgorithm::Blake2sp},
    {   sumfile::Algorithm::Sha3_224,    HashAlgorithm::Sha3_224},
    {   sumfile::Algorithm::Sha3_256,    HashAlgorithm::Sha3_256},
    {   sumfile::Algorithm::Sha3_384,    HashAlgorithm::Sha3_384},
    {   sumfile::Algorithm::Sha3_512,    HashAlgorithm::Sha3_512},
    {        sumfile::Algorithm::K12,     HashAlgorithm::K12_264},
    {        sumfile::Algorithm::K12,     HashAlgorithm::K12_256},
    {        sumfile::Algorithm::K12,     HashAlgorithm::K12_512},
    {     sumfile::Algorithm::Blake3,      HashAlgorithm::Blake3},
    {     sumfile::Algorithm::Blake3,  HashAlgorithm::Blake3_512},
    {sumfile::Algorithm::Streebog256, HashAlgorithm::Streebog256},
    {sumfile::Algorithm::Streebog512, HashAlgorithm::Streebog512},
    {        sumfile::Algorithm::Sm3,         HashAlgorithm::Sm3},
    {      sumfile::Algorithm::Tiger,       HashAlgorithm::Tiger},
    {  sumfile::Algorithm::Whirlpool,   HashAlgorithm::Whirlpool},
    {  sumfile::Algorithm::Snefru128,   HashAlgorithm::Snefru128},
    {  sumfile::Algorithm::Snefru256,   HashAlgorithm::Snefru256},
    { sumfile::Algorithm::Haval128_3,  HashAlgorithm::Haval128_3},
    { sumfile::Algorithm::Haval256_3,  HashAlgorithm::Haval256_3},
    { sumfile::Algorithm::Haval256_5,  HashAlgorithm::Haval256_5},
    {   sumfile::Algorithm::Skein256,    HashAlgorithm::Skein256},
    {   sumfile::Algorithm::Skein512,    HashAlgorithm::Skein512},
    {  sumfile::Algorithm::Skein1024,   HashAlgorithm::Skein1024},
    {       sumfile::Algorithm::Mdc2,        HashAlgorithm::Mdc2},
    {       sumfile::Algorithm::Ed2k,        HashAlgorithm::Ed2k},
    {    sumfile::Algorithm::Ed2kOld,     HashAlgorithm::Ed2kOld},
    {       sumfile::Algorithm::Btv2,        HashAlgorithm::Btv2},
    {   sumfile::Algorithm::QuickXor,    HashAlgorithm::QuickXor},
  };

  // Returns nullopt if the algorithm/size isn't supported.
  std::optional<HashAlgorithm::Id> FindAlgorithm(sumfile::Algorithm algorithm, size_t size) {
    for (const auto& known : k_algorithms)
      if (known.name == algorithm && HashAlgorithm::All()[known.id].digest_size == size)
        return known.id;
    return std::nullopt;
  }

  std::wstring ToWide(const std::string& bytes, UINT code_page) {
    const auto size = MultiByteToWideChar(code_page, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(code_page, 0, bytes.data(), static_cast<int>(bytes.size()), wide.data(), size);
    return wide;
  }

  bool IsUtf8(const std::string& bytes) {
    return bytes.empty() || 0 != MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
  }
} // namespace

FileSumList ParseSumfile(std::span<const uint8_t> data, bool lenient, std::optional<HashAlgorithm::Id> untagged) {
  FileSumList output;
  // Raw byte filenames for non-UTF-16 files; encoding is decided after scanning all entries.
  std::vector<std::string> names;
  auto utf8 = true;

  sumfile::Parse(data, {.lenient = lenient, .limits = {}}, [&](const sumfile::Entry& entry) {
    std::optional<HashAlgorithm::Id> algorithm;
    if (entry.algorithm != sumfile::Algorithm::Unknown) {
      algorithm = FindAlgorithm(entry.algorithm, entry.digest.size);
      // Skip entries for algorithms we don't support.
      if (!algorithm)
        return;
    }

    const auto hash = entry.digest.View();
    if (!algorithm && untagged && HashAlgorithm::All()[*untagged].digest_size == hash.size())
      algorithm = untagged;
    auto& sum = output.emplace_back();
    sum.expected.hash.assign(hash.begin(), hash.end());
    sum.expected.algorithm = algorithm;
    if (entry.name.encoding == sumfile::Encoding::Bytes) {
      const auto& name = names.emplace_back(entry.name.Bytes());
      utf8 = utf8 && IsUtf8(name);
    } else {
      const auto name = entry.name.Utf16();
      sum.name.assign(name.begin(), name.end());
    }
  });

  // Fall back to the system ANSI code page if any filename isn't valid UTF-8.
  for (auto&& [sum, name] : std::views::zip(output, names))
    sum.name = ToWide(name, utf8 ? CP_UTF8 : CP_ACP);
  return output;
}
