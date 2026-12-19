#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "blockbuffer.h"

// 8-pass Snefru.
template <size_t Bits>
class Snefru {
public:
  static constexpr size_t k_digest_size = Bits / 8;
  // Remaining bytes of the 512-bit permutation input after the chaining value.
  static constexpr size_t k_block_size = 64 - k_digest_size;

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<uint32_t, k_digest_size / 4> _h{};
  BlockBuffer<k_block_size> _buffer;
};

extern template class Snefru<128>;
extern template class Snefru<256>;

using Snefru128 = Snefru<128>;
using Snefru256 = Snefru<256>;
