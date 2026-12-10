#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

class Blake2sp
{
public:
  static constexpr size_t k_digest_size = 32;
  static constexpr size_t k_block_size = 64;
  static constexpr size_t k_lanes = 8;
  static constexpr size_t k_stripe_size = k_lanes * k_block_size;

  Blake2sp();

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<std::array<uint32_t, k_lanes>, 8> _h;
  std::array<uint8_t, 2 * k_stripe_size> _buffer;
  size_t _buffered{};
  uint64_t _counter{};
};
