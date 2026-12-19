#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "blockbuffer.h"

class Md2 {
public:
  static constexpr size_t k_digest_size = 16;
  static constexpr size_t k_block_size = 16;

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<uint8_t, k_block_size> _state{};
  std::array<uint8_t, k_block_size> _checksum{};
  BlockBuffer<k_block_size> _buffer;
};
