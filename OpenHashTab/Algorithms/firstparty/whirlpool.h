#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "blockbuffer.h"

// Whirlpool (ISO/IEC 10118-3, final version).
class Whirlpool {
public:
  static constexpr size_t k_digest_size = 64;
  static constexpr size_t k_block_size = 64;

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<uint8_t, k_digest_size> _h{};
  BlockBuffer<k_block_size> _buffer;
};
