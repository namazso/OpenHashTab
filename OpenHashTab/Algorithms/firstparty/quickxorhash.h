#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

class QuickXorHash
{
public:
  static constexpr size_t k_digest_size = 20;

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out) const;

private:
  static constexpr size_t k_bits = k_digest_size * 8;

  std::array<uint8_t, k_bits> _cells{};
  uint64_t _size{};
};
