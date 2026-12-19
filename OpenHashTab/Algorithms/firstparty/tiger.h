#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "blockbuffer.h"

// Tiger/192 (3 passes, original 0x01 padding, not Tiger2).
class Tiger {
public:
  static constexpr size_t k_digest_size = 24;
  static constexpr size_t k_block_size = 64;

  // Also used to seed S-box generation.
  static constexpr std::array<uint64_t, 3> k_iv = {0x0123456789ABCDEF, 0xFEDCBA9876543210, 0xF096A5B4C3B2E187};

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<uint64_t, 3> _h = k_iv;
  BlockBuffer<k_block_size> _buffer;
};
