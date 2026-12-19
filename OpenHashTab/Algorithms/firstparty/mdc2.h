#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "blockbuffer.h"

// MDC-2 (ISO/IEC 10118-2) with DES, zero-padded to match OpenSSL's default.
class Mdc2 {
public:
  static constexpr size_t k_digest_size = 16;
  static constexpr size_t k_block_size = 8;

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  // Chaining values pre-permuted by DES IP (raw IVs are 0x52..52 and 0x25..25).
  std::array<uint64_t, 2> _h{0xFFFF0000000000FF, 0x0000FFFF00FF0000};
  BlockBuffer<k_block_size> _buffer;
};
