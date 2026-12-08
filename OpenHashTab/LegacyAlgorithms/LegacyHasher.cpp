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
#define _ENABLE_EXTENDED_ALIGNED_STORAGE

#include <cassert>
#include <cstring>

#include "Hasher.h"

#include <Windows.h>

LegacyHashAlgorithm::LegacyHashAlgorithm(
  const char* name,
  size_t expected_size,
  const char* const* extensions,
  const char* alg_name,
  const uint64_t* params,
  const char* sumfile_prefix
)
    : _name(name)
    , _extensions(extensions)
    , _params(params)
    , _sumfile_prefix(sumfile_prefix) {
  UNREFERENCED_PARAMETER(expected_size);
  for (const auto& algorithm : GetHashAlgorithms()) {
    if (0 == strcmp(alg_name, algorithm.name)) {
      _algorithm = &algorithm;
      _size = (uint32_t)algorithm.ParamCheck(params);
      assert(_size);
      assert(_size == expected_size);
      _is_secure = algorithm.is_secure;

      break;
    }
  }
}

template <uint64_t... Params>
static constexpr uint64_t as_param[] = {Params...};

LegacyHashAlgorithm::AlgorithmsType& LegacyHashAlgorithm::Algorithms() {
  // these are what I found with a quick FTP search
  static const char* const crc32_exts[] = {"crc32", "sfv", nullptr};
  static const char* const md5_exts[] = {"md5", "md5sum", "md5sums", nullptr};
  static const char* const ripemd160_exts[] = {"ripemd160", "ripemd160sum", nullptr};
  static const char* const sha1_exts[] = {"sha1", "sha1sum", "sha1sums", nullptr};
  static const char* const sha224_exts[] = {"sha224", "sha224sum", "sha224sums", nullptr};
  static const char* const sha256_exts[] = {"sha256", "sha256sum", "sha256sums", nullptr};
  static const char* const sha384_exts[] = {"sha384", "sha384sum", "sha384sums", nullptr};
  static const char* const sha512_exts[] = {"sha512", "sha512sum", "sha512sums", nullptr};
  static const char* const sha3_512_exts[] = {"sha3", "sha3-512", "sha3sum", "sha3sums", nullptr};

  // i made these up so people don't complain about default filenames
  static const char* const sha3_224_exts[] = {"sha3-224", nullptr};
  static const char* const sha3_256_exts[] = {"sha3-256", nullptr};
  static const char* const sha3_384_exts[] = {"sha3-384", nullptr};
  static const char* const k12_264_exts[] = {"k12-264", nullptr};
  static const char* const blake3_exts[] = {"blake3", "blake3sum", nullptr};
  static const char* const blake2sp_exts[] = {"blake2sp", nullptr};
  static const char* const xxh32_exts[] = {"xxh32", nullptr};
  static const char* const xxh64_exts[] = {"xxh64", nullptr};
  static const char* const xxh3_64_exts[] = {"xxh3-64", "xxh3", "xxh3sum", "xxhash3sum", nullptr};
  static const char* const xxh3_128_exts[] = {"xxh3-128", "xxh128", "xxh128sum", "xxhash128sum", nullptr};
  static const char* const md4_exts[] = {"md4", "md4sum", "md4sums", nullptr};
  static const char* const crc64_exts[] = {"crc64", nullptr};
  static const char* const k12_256_exts[] = {"k12-256", nullptr};
  static const char* const k12_512_exts[] = {"k12-512", nullptr};
  static const char* const blake3_512_exts[] = {"blake3-512", nullptr};
  static const char* const gost12_256_exts[] = {"gost12-256", nullptr};
  static const char* const gost12_512_exts[] = {"gost12-512", nullptr};
  static const char* const ed2k_exts[] = {"ed2k", nullptr};
  static const char* const ed2k_old_exts[] = {"ed2k-old", nullptr};
  static const char* const quickxorhash_exts[] = {"quickxorhash", nullptr};

  static LegacyHashAlgorithm algorithms[] =
    {
      {"CRC32", 4, crc32_exts, "CRC32"},
      {"CRC64", 8, crc64_exts, "CRC64"},
      {"XXH32", 4, xxh32_exts, "XXH32"},
      {"XXH64", 8, xxh64_exts, "XXH64"},
      {"XXH3-64", 8, xxh3_64_exts, "XXH3-64", nullptr, "XXH3_"},
      {"XXH3-128", 16, xxh3_128_exts, "XXH3-128"},
      {"MD4", 16, md4_exts, "MD4"},
      {"MD5", 16, md5_exts, "MD5"},
      {"RipeMD160", 20, ripemd160_exts, "RipeMD160"},
      {"SHA-1", 20, sha1_exts, "SHA-1"},
      {"SHA-224", 28, sha224_exts, "SHA-224"},
      {"SHA-256", 32, sha256_exts, "SHA-256"},
      {"SHA-384", 48, sha384_exts, "SHA-384"},
      {"SHA-512", 64, sha512_exts, "SHA-512"},
      {"Blake2sp", 32, blake2sp_exts, "BLAKE2sp"},
      {"SHA3-224", 28, sha3_224_exts, "Keccak", as_param<1152, 448, 224, 0x06>},
      {"SHA3-256", 32, sha3_256_exts, "Keccak", as_param<1088, 512, 256, 0x06>},
      {"SHA3-384", 48, sha3_384_exts, "Keccak", as_param<832, 768, 384, 0x06>},
      {"SHA3-512", 64, sha3_512_exts, "Keccak", as_param<576, 1024, 512, 0x06>},
      {"K12-264", 33, k12_264_exts, "K12", as_param<264>},
      {"K12-256", 32, k12_256_exts, "K12", as_param<256>},
      {"K12-512", 64, k12_512_exts, "K12", as_param<512>},
      {"BLAKE3", 32, blake3_exts, "BLAKE3", as_param<256>},
      {"BLAKE3-512", 64, blake3_512_exts, "BLAKE3", as_param<512>},
      {"GOST 2012 (256)", 32, gost12_256_exts, "GOST 2012 (256)"},
      {"GOST 2012 (512)", 64, gost12_512_exts, "GOST 2012 (512)"},
      {"eD2k", 16, ed2k_exts, "eD2k"},
      {"eD2k (Old)", 16, ed2k_old_exts, "eD2k (Old)"},
      {"QuickXorHash", 20, quickxorhash_exts, "QuickXorHash"},
  };

  return algorithms;
}

HashBox LegacyHashAlgorithm::MakeContext() const {
  return _algorithm->MakeContext(_params);
}
