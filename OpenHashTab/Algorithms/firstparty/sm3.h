#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "blockbuffer.h"

class Sm3 {
public:
  static constexpr size_t k_digest_size = 32;
  static constexpr size_t k_block_size = 64;

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<uint32_t, 8> _h{0x7380166F, 0x4914B2B9, 0x172442D7, 0xDA8A0600, 0xA96F30BC, 0x163138AA, 0xE38DEE4D, 0xB0FB0E4E};
  BlockBuffer<k_block_size> _buffer;
};
