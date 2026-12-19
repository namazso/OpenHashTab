#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "blockbuffer.h"

// Plain Skein-StateBits-OutputBits (no key, personalization, or tree mode).
template <size_t StateBits, size_t OutputBits = StateBits>
class Skein {
  // Single output block only.
  static_assert(OutputBits % 8 == 0 && OutputBits <= StateBits);

public:
  static constexpr size_t k_digest_size = OutputBits / 8;
  static constexpr size_t k_block_size = StateBits / 8;

  Skein();

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<uint64_t, StateBits / 64> _h;
  // [0] = byte count, [1] = type and block flags.
  std::array<uint64_t, 2> _tweak;
  // KeepLast: final block needs the k_final flag.
  BlockBuffer<k_block_size, true> _buffer;
};

extern template class Skein<256>;
extern template class Skein<512>;
extern template class Skein<1024>;

using Skein256 = Skein<256>;
using Skein512 = Skein<512>;
using Skein1024 = Skein<1024>;
