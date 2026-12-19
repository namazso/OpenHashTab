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
#include <cstdlib>
#include <memory>
#include <span>

struct HashAlgorithm {
  // Index into All().
  enum Id : uint8_t {
    Crc32,
    Crc64,
    Cksum,
    Adler32,
    Fletcher32,
    Fletcher64,
    Xxh32,
    Xxh64,
    Xxh3_64,
    Xxh3_128,
    Md2,
    Md4,
    Md5,
    Ripemd160,
    Sha0,
    Sha1,
    Sha224,
    Sha256,
    Sha384,
    Sha512,
    Blake2b,
    Blake2s,
    Blake2bp,
    Blake2sp,
    Sha3_224,
    Sha3_256,
    Sha3_384,
    Sha3_512,
    K12_264,
    K12_256,
    K12_512,
    Blake3,
    Blake3_512,
    Streebog256,
    Streebog512,
    Sm3,
    Tiger,
    Whirlpool,
    Snefru128,
    Snefru256,
    Haval128_3,
    Haval256_3,
    Haval256_5,
    Skein256,
    Skein512,
    Skein1024,
    Mdc2,
    Ed2k,
    Ed2kOld,
    Btv2,
    QuickXor,
  };

  static constexpr size_t k_count = QuickXor + 1;
  static constexpr size_t k_max_digest_size = 128;

  // Indexed by Id.
  using Selection = std::array<bool, k_count>;

  // Returns implementations selected for the current CPU.
  static std::span<const HashAlgorithm, k_count> All();

  Id id;
  const char* name;
  size_t digest_size;
  bool is_secure;
  // Sumfile extensions for this algorithm; the first is the default when saving.
  std::span<const char* const> extensions;
  // Optional prefix placed before each digest in a sumfile.
  const char* sumfile_prefix;

  // State layout and callbacks for Hasher. Uses function pointers rather than a virtual class,
  // since per-ISA merging keeps functions local to each level, unlike vtable deleting destructors.
  size_t state_size;
  size_t state_align;
  void (*init)(void* state);
  void (*update)(void* state, const void* data, size_t size);
  void (*finish)(void* state, uint8_t* out);
};

class Hasher {
  struct Free {
    static void operator()(void* state) { _aligned_free(state); }
  };

  const HashAlgorithm* _algorithm{};
  std::unique_ptr<void, Free> _state;

public:
  // Constructs an empty hasher (same state as allocation failure).
  Hasher() = default;

  explicit Hasher(const HashAlgorithm& algorithm)
      : _algorithm(&algorithm)
      , _state(_aligned_malloc(algorithm.state_size, algorithm.state_align)) {
    if (_state)
      algorithm.init(_state.get());
  }

  explicit operator bool() const { return static_cast<bool>(_state); }

  void Update(const void* data, size_t size) { _algorithm->update(_state.get(), data, size); }

  // Finalizes the digest into out (HashAlgorithm::digest_size bytes). Call once.
  void Finish(uint8_t* out) { _algorithm->finish(_state.get(), out); }
};
