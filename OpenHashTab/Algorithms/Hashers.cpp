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
#include "Dispatch.h"

#include <algorithm>
#include <concepts>
#include <cstring>
#include <iterator>
#include <limits>
#include <new>
#include <type_traits>

#include <blake3.h>
#include <openssl/md4.h>
#include <openssl/md5.h>
#include <openssl/sha.h>
#include <openssl/sha2.h>
extern "C" {
#include "KangarooTwelve.h"
#include "KeccakHash.h"
}
#include "firstparty/bittorrentv2.h"
#include "firstparty/blake2.h"
#include "firstparty/cksum.h"
#include "firstparty/crc32.h"
#include "firstparty/crc64.h"
#include "firstparty/fletcher.h"
#include "firstparty/haval.h"
#include "firstparty/md2.h"
#include "firstparty/mdc2.h"
#include "firstparty/quickxorhash.h"
#include "firstparty/ripemd160.h"
#include "firstparty/sha0.h"
#include "firstparty/skein.h"
#include "firstparty/sm3.h"
#include "firstparty/snefru.h"
#include "firstparty/streebog.h"
#include "firstparty/tiger.h"
#include "firstparty/whirlpool.h"

#define XXH_STATIC_LINKING_ONLY

#include <xxhash.h>

// Wrappers expose k_digest_size, Update(), and Finish(); first-party hashers already match.

template <std::unsigned_integral T>
void StoreBigEndian(uint8_t* out, T value) {
  for (size_t i = 0; i < sizeof(T); ++i)
    out[i] = static_cast<uint8_t>(value >> (8 * (sizeof(T) - 1 - i)));
}

template <
  typename Ctx,
  size_t Size,
  int (*Init)(Ctx* ctx),
  int (*UpdateFn)(Ctx* ctx, const void*, size_t),
  int (*Final)(uint8_t*, Ctx* ctx)>
class BoringHash {
  Ctx ctx{};

public:
  static constexpr size_t k_digest_size = Size;

  BoringHash() {
    Init(&ctx);
  }

  void Update(const void* data, size_t size) {
    UpdateFn(&ctx, data, size);
  }

  void Finish(uint8_t* out) {
    Final(out, &ctx);
  }
};

using Md4Hash = BoringHash<MD4_CTX, MD4_DIGEST_LENGTH, &MD4_Init, &MD4_Update, &MD4_Final>;
using Md5Hash = BoringHash<MD5_CTX, MD5_DIGEST_LENGTH, &MD5_Init, &MD5_Update, &MD5_Final>;
using Sha1Hash = BoringHash<SHA_CTX, SHA_DIGEST_LENGTH, &SHA1_Init, &SHA1_Update, &SHA1_Final>;
using Sha224Hash = BoringHash<SHA256_CTX, SHA224_DIGEST_LENGTH, &SHA224_Init, &SHA224_Update, &SHA224_Final>;
using Sha256Hash = BoringHash<SHA256_CTX, SHA256_DIGEST_LENGTH, &SHA256_Init, &SHA256_Update, &SHA256_Final>;
using Sha384Hash = BoringHash<SHA512_CTX, SHA384_DIGEST_LENGTH, &SHA384_Init, &SHA384_Update, &SHA384_Final>;
using Sha512Hash = BoringHash<SHA512_CTX, SHA512_DIGEST_LENGTH, &SHA512_Init, &SHA512_Update, &SHA512_Final>;

template <std::unsigned_integral T, T (*Crc)(T crc, const void* data, size_t size)>
class CrcHash {
  T crc{};

public:
  static constexpr size_t k_digest_size = sizeof(T);

  void Update(const void* data, size_t size) {
    crc = Crc(crc, data, size);
  }

  void Finish(uint8_t* out) {
    StoreBigEndian(out, crc);
  }
};

using Crc32Hash = CrcHash<uint32_t, &Crc32>;
using Crc64Hash = CrcHash<uint64_t, &Crc64>;

// eD2k hashes 9500 KiB chunks with MD4, then MD4-hashes the chunk digests.
// ExtraNullVersion appends an empty-chunk MD4 when the size is an exact chunk multiple.
template <bool ExtraNullVersion>
class Ed2kHash {
  MD4_CTX current_chunk{};
  MD4_CTX root_hash{};
  uint8_t last_chunk_hash[MD4_DIGEST_LENGTH] = {0x31, 0xd6, 0xcf, 0xe0, 0xd1, 0x6a, 0xe9, 0x31, 0xb7, 0x3c, 0x59, 0xd7, 0xe0, 0xc0, 0x89, 0xc0};
  uint64_t hashed{};

  static constexpr auto k_chunk_size = 9728000;

  void UpdateInternal(const void* data, size_t size) {
    if (size == 0)
      return;

    MD4_Update(&current_chunk, data, size);
    hashed += size;

    if (hashed % k_chunk_size == 0) {
      MD4_Final(last_chunk_hash, &current_chunk);
      MD4_Init(&current_chunk);

      MD4_Update(&root_hash, last_chunk_hash, sizeof(last_chunk_hash));
    }
  }

public:
  static constexpr size_t k_digest_size = MD4_DIGEST_LENGTH;

  Ed2kHash() {
    MD4_Init(&current_chunk);
    MD4_Init(&root_hash);
  }

  void Update(const void* data, size_t size) {
    auto bytes = (const uint8_t*)data;
    while (size) {
      const auto needed_for_next_chunk = (size_t)(((hashed / k_chunk_size) + 1) * k_chunk_size - hashed);
      const auto part = std::min(needed_for_next_chunk, size);

      UpdateInternal(bytes, part);
      bytes += part;
      size -= part;
    }
  }

  void Finish(uint8_t* out) {
    if (hashed < k_chunk_size) {
      MD4_Final(out, &current_chunk);
      return;
    }

    if (!ExtraNullVersion) {
      if (hashed == k_chunk_size) {
        memcpy(out, last_chunk_hash, sizeof(last_chunk_hash));
        return;
      }
      if (hashed % k_chunk_size == 0) {
        MD4_Final(out, &root_hash);
        return;
      }
    }

    auto copy_root_hash = root_hash;

    uint8_t partial_chunk[MD4_DIGEST_LENGTH]{};
    MD4_Final(partial_chunk, &current_chunk);
    MD4_Update(&copy_root_hash, partial_chunk, sizeof(partial_chunk));
    MD4_Final(out, &copy_root_hash);
  }
};

template <unsigned Bits>
class Blake3Hash {
  blake3_hasher ctx{};

public:
  static constexpr size_t k_digest_size = Bits / 8;

  Blake3Hash() {
    blake3_hasher_init(&ctx);
  }

  void Update(const void* data, size_t size) {
    blake3_hasher_update(&ctx, data, size);
  }

  void Finish(uint8_t* out) {
    blake3_hasher_finalize(&ctx, out, k_digest_size);
  }
};

class Xxh32Hash {
  XXH32_state_t ctx{};

public:
  static constexpr size_t k_digest_size = 4;

  Xxh32Hash() {
    XXH32_reset(&ctx, 0);
  }

  void Update(const void* data, size_t size) {
    XXH32_update(&ctx, data, size);
  }

  void Finish(uint8_t* out) {
    StoreBigEndian(out, XXH32_digest(&ctx));
  }
};

class Xxh64Hash {
  XXH64_state_t ctx{};

public:
  static constexpr size_t k_digest_size = 8;

  Xxh64Hash() {
    XXH64_reset(&ctx, 0);
  }

  void Update(const void* data, size_t size) {
    XXH64_update(&ctx, data, size);
  }

  void Finish(uint8_t* out) {
    StoreBigEndian(out, XXH64_digest(&ctx));
  }
};

class Xxh3_64Hash {
  XXH3_state_t ctx{};

public:
  static constexpr size_t k_digest_size = 8;

  Xxh3_64Hash() {
    XXH3_64bits_reset(&ctx);
  }

  void Update(const void* data, size_t size) {
    XXH3_64bits_update(&ctx, data, size);
  }

  void Finish(uint8_t* out) {
    StoreBigEndian(out, XXH3_64bits_digest(&ctx));
  }
};

class Xxh3_128Hash {
  XXH3_state_t ctx{};

public:
  static constexpr size_t k_digest_size = 16;

  Xxh3_128Hash() {
    XXH3_128bits_reset(&ctx);
  }

  void Update(const void* data, size_t size) {
    XXH3_128bits_update(&ctx, data, size);
  }

  void Finish(uint8_t* out) {
    const auto xxh128 = XXH3_128bits_digest(&ctx);
    StoreBigEndian(out, xxh128.high64);
    StoreBigEndian(out + 8, xxh128.low64);
  }
};

template <unsigned Bits>
class Sha3Hash {
  Keccak_HashInstance ctx{};

public:
  static constexpr size_t k_digest_size = Bits / 8;

  Sha3Hash() {
    // SHA-3 sponge: capacity is 2 * Bits, rate fills the remaining 1600-bit state.
    Keccak_HashInitialize(&ctx, 1600 - 2 * Bits, 2 * Bits, Bits, 0x06);
  }

  void Update(const void* data, size_t size) {
    // Keccak_HashUpdate takes a bit length, so chunk large buffers to avoid size_t overflow.
    constexpr auto k_max_size = std::numeric_limits<size_t>::max() / 8;

    auto bytes = (const BitSequence*)data;
    while (size) {
      const auto part = std::min(size, k_max_size);

      Keccak_HashUpdate(&ctx, bytes, part * 8);
      bytes += part;
      size -= part;
    }
  }

  void Finish(uint8_t* out) {
    Keccak_HashFinal(&ctx, out);
  }
};

template <unsigned Bits>
class K12Hash {
  KangarooTwelve_Instance ctx{};

public:
  static constexpr size_t k_digest_size = Bits / 8;

  K12Hash() {
    KangarooTwelve_Initialize(&ctx, 128, k_digest_size);
  }

  void Update(const void* data, size_t size) {
    KangarooTwelve_Update(&ctx, (const unsigned char*)data, size);
  }

  void Finish(uint8_t* out) {
    KangarooTwelve_Final(&ctx, out, (const unsigned char*)"", 0);
  }
};

template <unsigned Bits>
class StreebogHash : public Streebog {
public:
  static constexpr size_t k_digest_size = Bits / 8;

  StreebogHash()
      : Streebog(k_digest_size) {}
};

template <typename T>
constexpr HashAlgorithm Algorithm(
  HashAlgorithm::Id id,
  const char* name,
  bool is_secure,
  std::span<const char* const> extensions,
  const char* sumfile_prefix = ""
) {
  // Hasher frees raw state memory without running destructors.
  static_assert(std::is_trivially_destructible_v<T>);

  return {
    .id = id,
    .name = name,
    .digest_size = T::k_digest_size,
    .is_secure = is_secure,
    .extensions = extensions,
    .sumfile_prefix = sumfile_prefix,
    .state_size = sizeof(T),
    .state_align = alignof(T),
    .init = [](void* state) { new (state) T{}; },
    .update = [](void* state, const void* data, size_t size) { static_cast<T*>(state)->Update(data, size); },
    .finish = [](void* state, uint8_t* out) { static_cast<T*>(state)->Finish(out); },
  };
}

// Widely used sumfile extensions.
constexpr const char* k_crc32_extensions[] = {"crc32", "sfv"};
constexpr const char* k_md5_extensions[] = {"md5", "md5sum", "md5sums"};
constexpr const char* k_ripemd160_extensions[] = {"ripemd160", "ripemd160sum"};
constexpr const char* k_sha1_extensions[] = {"sha1", "sha1sum", "sha1sums"};
constexpr const char* k_sha224_extensions[] = {"sha224", "sha224sum", "sha224sums"};
constexpr const char* k_sha256_extensions[] = {"sha256", "sha256sum", "sha256sums"};
constexpr const char* k_sha384_extensions[] = {"sha384", "sha384sum", "sha384sums"};
constexpr const char* k_sha512_extensions[] = {"sha512", "sha512sum", "sha512sums"};
constexpr const char* k_sha3_512_extensions[] = {"sha3", "sha3-512", "sha3sum", "sha3sums"};
constexpr const char* k_blake2b_extensions[] = {"blake2b", "b2sum", "b2sums"};

// Less standard extensions included so each algorithm has a default save extension.
constexpr const char* k_sha3_224_extensions[] = {"sha3-224"};
constexpr const char* k_sha3_256_extensions[] = {"sha3-256"};
constexpr const char* k_sha3_384_extensions[] = {"sha3-384"};
constexpr const char* k_k12_264_extensions[] = {"k12-264"};
constexpr const char* k_blake3_extensions[] = {"blake3", "blake3sum"};
constexpr const char* k_blake2s_extensions[] = {"blake2s"};
constexpr const char* k_blake2bp_extensions[] = {"blake2bp"};
constexpr const char* k_blake2sp_extensions[] = {"blake2sp"};
constexpr const char* k_xxh32_extensions[] = {"xxh32"};
constexpr const char* k_xxh64_extensions[] = {"xxh64"};
constexpr const char* k_xxh3_64_extensions[] = {"xxh3-64", "xxh3", "xxh3sum", "xxhash3sum"};
constexpr const char* k_xxh3_128_extensions[] = {"xxh3-128", "xxh128", "xxh128sum", "xxhash128sum"};
constexpr const char* k_md4_extensions[] = {"md4", "md4sum", "md4sums"};
constexpr const char* k_crc64_extensions[] = {"crc64"};
constexpr const char* k_k12_256_extensions[] = {"k12-256"};
constexpr const char* k_k12_512_extensions[] = {"k12-512"};
constexpr const char* k_blake3_512_extensions[] = {"blake3-512"};
constexpr const char* k_gost12_256_extensions[] = {"gost12-256"};
constexpr const char* k_gost12_512_extensions[] = {"gost12-512"};
constexpr const char* k_ed2k_extensions[] = {"ed2k"};
constexpr const char* k_ed2k_old_extensions[] = {"ed2k-old"};
constexpr const char* k_btv2_extensions[] = {"btv2"};
constexpr const char* k_quickxorhash_extensions[] = {"quickxorhash"};
constexpr const char* k_cksum_extensions[] = {"cksum"};
constexpr const char* k_adler32_extensions[] = {"adler32"};
constexpr const char* k_fletcher32_extensions[] = {"fletcher32"};
constexpr const char* k_fletcher64_extensions[] = {"fletcher64"};
constexpr const char* k_md2_extensions[] = {"md2"};
constexpr const char* k_sha0_extensions[] = {"sha0"};
constexpr const char* k_sm3_extensions[] = {"sm3"};
constexpr const char* k_tiger_extensions[] = {"tiger"};
constexpr const char* k_whirlpool_extensions[] = {"whirlpool"};
constexpr const char* k_snefru128_extensions[] = {"snefru128"};
constexpr const char* k_snefru256_extensions[] = {"snefru256"};
constexpr const char* k_haval128_3_extensions[] = {"haval128-3"};
constexpr const char* k_haval256_3_extensions[] = {"haval256-3"};
constexpr const char* k_haval256_5_extensions[] = {"haval256-5"};
constexpr const char* k_skein256_extensions[] = {"skein256"};
constexpr const char* k_skein512_extensions[] = {"skein512"};
constexpr const char* k_skein1024_extensions[] = {"skein1024"};
constexpr const char* k_mdc2_extensions[] = {"mdc2"};

constexpr HashAlgorithm k_algorithms[] = {
  Algorithm<Crc32Hash>(HashAlgorithm::Crc32, "CRC32", false, k_crc32_extensions),
  Algorithm<Crc64Hash>(HashAlgorithm::Crc64, "CRC64", false, k_crc64_extensions),
  Algorithm<Cksum>(HashAlgorithm::Cksum, "cksum", false, k_cksum_extensions),
  Algorithm<Adler32>(HashAlgorithm::Adler32, "Adler-32", false, k_adler32_extensions),
  Algorithm<Fletcher32>(HashAlgorithm::Fletcher32, "Fletcher-32", false, k_fletcher32_extensions),
  Algorithm<Fletcher64>(HashAlgorithm::Fletcher64, "Fletcher-64", false, k_fletcher64_extensions),
  Algorithm<Xxh32Hash>(HashAlgorithm::Xxh32, "XXH32", false, k_xxh32_extensions),
  Algorithm<Xxh64Hash>(HashAlgorithm::Xxh64, "XXH64", false, k_xxh64_extensions),
  Algorithm<Xxh3_64Hash>(HashAlgorithm::Xxh3_64, "XXH3-64", false, k_xxh3_64_extensions, "XXH3_"),
  Algorithm<Xxh3_128Hash>(HashAlgorithm::Xxh3_128, "XXH3-128", false, k_xxh3_128_extensions),
  Algorithm<Md2>(HashAlgorithm::Md2, "MD2", false, k_md2_extensions),
  Algorithm<Md4Hash>(HashAlgorithm::Md4, "MD4", false, k_md4_extensions),
  Algorithm<Md5Hash>(HashAlgorithm::Md5, "MD5", false, k_md5_extensions),
  Algorithm<Ripemd160>(HashAlgorithm::Ripemd160, "RipeMD160", true, k_ripemd160_extensions),
  Algorithm<Sha0>(HashAlgorithm::Sha0, "SHA-0", false, k_sha0_extensions),
  Algorithm<Sha1Hash>(HashAlgorithm::Sha1, "SHA-1", true, k_sha1_extensions),
  Algorithm<Sha224Hash>(HashAlgorithm::Sha224, "SHA-224", true, k_sha224_extensions),
  Algorithm<Sha256Hash>(HashAlgorithm::Sha256, "SHA-256", true, k_sha256_extensions),
  Algorithm<Sha384Hash>(HashAlgorithm::Sha384, "SHA-384", true, k_sha384_extensions),
  Algorithm<Sha512Hash>(HashAlgorithm::Sha512, "SHA-512", true, k_sha512_extensions),
  Algorithm<Blake2b>(HashAlgorithm::Blake2b, "Blake2b", true, k_blake2b_extensions),
  Algorithm<Blake2s>(HashAlgorithm::Blake2s, "Blake2s", true, k_blake2s_extensions),
  Algorithm<Blake2bp>(HashAlgorithm::Blake2bp, "Blake2bp", true, k_blake2bp_extensions),
  Algorithm<Blake2sp>(HashAlgorithm::Blake2sp, "Blake2sp", true, k_blake2sp_extensions),
  Algorithm<Sha3Hash<224>>(HashAlgorithm::Sha3_224, "SHA3-224", true, k_sha3_224_extensions),
  Algorithm<Sha3Hash<256>>(HashAlgorithm::Sha3_256, "SHA3-256", true, k_sha3_256_extensions),
  Algorithm<Sha3Hash<384>>(HashAlgorithm::Sha3_384, "SHA3-384", true, k_sha3_384_extensions),
  Algorithm<Sha3Hash<512>>(HashAlgorithm::Sha3_512, "SHA3-512", true, k_sha3_512_extensions),
  Algorithm<K12Hash<264>>(HashAlgorithm::K12_264, "K12-264", true, k_k12_264_extensions),
  Algorithm<K12Hash<256>>(HashAlgorithm::K12_256, "K12-256", true, k_k12_256_extensions),
  Algorithm<K12Hash<512>>(HashAlgorithm::K12_512, "K12-512", true, k_k12_512_extensions),
  Algorithm<Blake3Hash<256>>(HashAlgorithm::Blake3, "BLAKE3", true, k_blake3_extensions),
  Algorithm<Blake3Hash<512>>(HashAlgorithm::Blake3_512, "BLAKE3-512", true, k_blake3_512_extensions),
  Algorithm<StreebogHash<256>>(HashAlgorithm::Streebog256, "GOST 2012 (256)", true, k_gost12_256_extensions),
  Algorithm<StreebogHash<512>>(HashAlgorithm::Streebog512, "GOST 2012 (512)", true, k_gost12_512_extensions),
  Algorithm<Sm3>(HashAlgorithm::Sm3, "SM3", true, k_sm3_extensions),
  Algorithm<Tiger>(HashAlgorithm::Tiger, "Tiger", true, k_tiger_extensions),
  Algorithm<Whirlpool>(HashAlgorithm::Whirlpool, "Whirlpool", true, k_whirlpool_extensions),
  // Not secure: 128 bits is too short to resist collisions.
  Algorithm<Snefru128>(HashAlgorithm::Snefru128, "Snefru-128", false, k_snefru128_extensions),
  Algorithm<Snefru256>(HashAlgorithm::Snefru256, "Snefru-256", true, k_snefru256_extensions),
  // Not secure: collisions are practical for 3 passes and faster than brute force for 5.
  Algorithm<Haval<3, 128>>(HashAlgorithm::Haval128_3, "HAVAL-128/3", false, k_haval128_3_extensions),
  Algorithm<Haval<3, 256>>(HashAlgorithm::Haval256_3, "HAVAL-256/3", false, k_haval256_3_extensions),
  Algorithm<Haval<5, 256>>(HashAlgorithm::Haval256_5, "HAVAL-256/5", false, k_haval256_5_extensions),
  Algorithm<Skein256>(HashAlgorithm::Skein256, "Skein-256", true, k_skein256_extensions),
  Algorithm<Skein512>(HashAlgorithm::Skein512, "Skein-512", true, k_skein512_extensions),
  Algorithm<Skein1024>(HashAlgorithm::Skein1024, "Skein-1024", true, k_skein1024_extensions),
  // Not secure: DES-based, collisions take ~2^55 encryptions.
  Algorithm<Mdc2>(HashAlgorithm::Mdc2, "MDC-2", false, k_mdc2_extensions),
  Algorithm<Ed2kHash<false>>(HashAlgorithm::Ed2k, "eD2k", false, k_ed2k_extensions),
  Algorithm<Ed2kHash<true>>(HashAlgorithm::Ed2kOld, "eD2k (Old)", false, k_ed2k_old_extensions),
  // Not secure: leaves and inner nodes hash the same way, so a root collides with its two children.
  Algorithm<BitTorrentV2>(HashAlgorithm::Btv2, "BitTorrent v2", false, k_btv2_extensions),
  Algorithm<QuickXorHash>(HashAlgorithm::QuickXor, "QuickXorHash", false, k_quickxorhash_extensions),
};

// Table order must match HashAlgorithm::Id.
static_assert(std::size(k_algorithms) == HashAlgorithm::k_count);
static_assert(std::ranges::all_of(k_algorithms, [](const HashAlgorithm& algorithm) {
  return &algorithm == &k_algorithms[algorithm.id] && algorithm.digest_size <= HashAlgorithm::k_max_digest_size;
}));

extern "C" const HashAlgorithm* ALGORITHMS_ENTRY() {
  return k_algorithms;
}
