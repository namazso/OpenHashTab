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
#include "SumFileParser.h"

#include <HashAlgorithm.h>
#include <SumFile.h>

namespace {
  struct KnownAlgorithm {
    // What a sumfile names it. Those that share a name are told apart by the size of the digest.
    sumfile::Algorithm name;
    HashAlgorithm::Id id;
  };

  constexpr KnownAlgorithm k_algorithms[] = {
    {      sumfile::Algorithm::Crc32,       HashAlgorithm::Crc32},
    {      sumfile::Algorithm::Crc64,       HashAlgorithm::Crc64},
    {      sumfile::Algorithm::Xxh32,       HashAlgorithm::Xxh32},
    {      sumfile::Algorithm::Xxh64,       HashAlgorithm::Xxh64},
    {    sumfile::Algorithm::Xxh3_64,     HashAlgorithm::Xxh3_64},
    {   sumfile::Algorithm::Xxh3_128,    HashAlgorithm::Xxh3_128},
    {        sumfile::Algorithm::Md4,         HashAlgorithm::Md4},
    {        sumfile::Algorithm::Md5,         HashAlgorithm::Md5},
    {  sumfile::Algorithm::Ripemd160,   HashAlgorithm::Ripemd160},
    {       sumfile::Algorithm::Sha1,        HashAlgorithm::Sha1},
    {     sumfile::Algorithm::Sha224,      HashAlgorithm::Sha224},
    {     sumfile::Algorithm::Sha256,      HashAlgorithm::Sha256},
    {     sumfile::Algorithm::Sha384,      HashAlgorithm::Sha384},
    {     sumfile::Algorithm::Sha512,      HashAlgorithm::Sha512},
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
    {       sumfile::Algorithm::Ed2k,        HashAlgorithm::Ed2k},
    {    sumfile::Algorithm::Ed2kOld,     HashAlgorithm::Ed2kOld},
    {   sumfile::Algorithm::QuickXor,    HashAlgorithm::QuickXor},
  };

  // Index of the algorithm, -1 if the sumfile names one that we do not have
  int FindAlgorithm(sumfile::Algorithm algorithm, size_t size) {
    for (const auto& known : k_algorithms)
      if (known.name == algorithm && HashAlgorithm::All()[known.id].digest_size == size)
        return known.id;
    return -1;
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

  void ParseSumFile(std::span<const uint8_t> data, bool lenient, FileSumList& output) {
    // The names, unless the sumfile is UTF-16. Which encoding they are in shows only once all of them are there.
    std::vector<std::string> names;
    auto utf8 = true;

    sumfile::Parse(data, {.lenient = lenient, .limits = {}}, [&](const sumfile::Entry& entry) {
      auto algorithm = -1;
      if (entry.algorithm != sumfile::Algorithm::Unknown) {
        algorithm = FindAlgorithm(entry.algorithm, entry.digest.size);
        // There is nothing to check the hash of an algorithm that we do not have against
        if (algorithm < 0)
          return;
      }

      const auto hash = entry.digest.View();
      auto& sum = output.emplace_back();
      sum.hash.assign(hash.begin(), hash.end());
      sum.algorithm = algorithm;
      if (entry.name.encoding == sumfile::Encoding::Bytes) {
        utf8 = utf8 && IsUtf8(names.emplace_back(entry.name.Bytes()));
      } else {
        const auto name = entry.name.Utf16();
        sum.name.assign(name.begin(), name.end());
      }
    });

    // A sumfile that is not UTF-8 is in the code page of whoever wrote it, which the one of this system is the
    // best guess for
    for (size_t i = 0; i < names.size(); ++i)
      output[i].name = ToWide(names[i], utf8 ? CP_UTF8 : CP_ACP);
  }

  // Reading a mapped file raises an exception if it can not be read after all, as when the drive it is on is gone
  // by now
  DWORD ParseMappedSumFile(const uint8_t* data, size_t size, bool lenient, FileSumList& output) {
    __try {
      ParseSumFile({data, size}, lenient, output);
      return ERROR_SUCCESS;
    } __except (GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
      return ERROR_READ_FAULT;
    }
  }
} // namespace

DWORD TryParseSumFile(HANDLE h, bool lenient, FileSumList& output) {
  output.clear();

  LARGE_INTEGER size;
  if (!GetFileSizeEx(h, &size))
    return GetLastError();

  // An empty file can not be mapped, and one that does not fit a view in 32 bits is not worth a try
  if (size.QuadPart == 0 || size.HighPart != 0)
    return ERROR_SUCCESS;

  const auto mapping = CreateFileMappingW(
    h,
    nullptr,
    PAGE_READONLY,
    0,
    0,
    nullptr
  );

  if (!mapping)
    return GetLastError();

  // The view is of all of the file, but only what the parser looks at is read, which is little of a file that is
  // no sumfile
  const auto address = MapViewOfFile(
    mapping,
    FILE_MAP_READ,
    0,
    0,
    0
  );

  if (!address) {
    const auto error = GetLastError();
    CloseHandle(mapping);
    return error;
  }

  const auto error = ParseMappedSumFile(static_cast<const uint8_t*>(address), size.LowPart, lenient, output);
  if (error != ERROR_SUCCESS)
    output.clear();

  UnmapViewOfFile(address);
  CloseHandle(mapping);

  return error;
}
