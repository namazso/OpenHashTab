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

struct HashAlgorithm
{
  // The index in All()
  enum Id : uint8_t
  {
    Crc32,
    Crc64,
    Xxh32,
    Xxh64,
    Xxh3_64,
    Xxh3_128,
    Md4,
    Md5,
    Ripemd160,
    Sha1,
    Sha224,
    Sha256,
    Sha384,
    Sha512,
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
    Ed2k,
    Ed2kOld,
    QuickXor,
  };

  static constexpr size_t k_count = QuickXor + 1;
  static constexpr size_t k_max_digest_size = 64;

  // Indexed by Id
  using Selection = std::array<bool, k_count>;

  // The implementations are those for the CPU this runs on
  static std::span<const HashAlgorithm, k_count> All();

  Id id;
  const char* name;
  size_t digest_size;
  bool is_secure;
  // What sumfiles of the algorithm are named with. The first one is what they are saved with.
  std::span<const char* const> extensions;
  // Goes before each digest in a sumfile
  const char* sumfile_prefix;

  // What Hasher runs on: the state is memory of this size and alignment, set up by init. These are functions
  // rather than a virtual class, as merging a level keeps its functions to itself, but not the deleting
  // destructors that a vtable refers to.
  size_t state_size;
  size_t state_align;
  void (*init)(void* state);
  void (*update)(void* state, const void* data, size_t size);
  void (*finish)(void* state, uint8_t* out);
};

// Hashes data that it is given piece by piece
class Hasher
{
  struct Free
  {
    void operator()(void* state) const { _aligned_free(state); }
  };

  const HashAlgorithm* _algorithm{};
  std::unique_ptr<void, Free> _state;

public:
  // Not usable, the same as one that there was no memory for
  Hasher() = default;

  explicit Hasher(const HashAlgorithm& algorithm)
    : _algorithm(&algorithm)
    , _state(_aligned_malloc(algorithm.state_size, algorithm.state_align))
  {
    if (_state)
      algorithm.init(_state.get());
  }

  explicit operator bool() const { return static_cast<bool>(_state); }

  void Update(const void* data, size_t size) { _algorithm->update(_state.get(), data, size); }

  // Writes HashAlgorithm::digest_size bytes. To be called once, as the last thing.
  void Finish(uint8_t* out) { _algorithm->finish(_state.get(), out); }
};
