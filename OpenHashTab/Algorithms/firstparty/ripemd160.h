#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

class Ripemd160
{
public:
  static constexpr size_t k_digest_size = 20;
  static constexpr size_t k_block_size = 64;

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<uint32_t, 5> _h{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  std::array<uint8_t, k_block_size> _buffer;
  uint64_t _size{};
};
