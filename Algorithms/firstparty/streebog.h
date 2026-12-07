#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

class Streebog
{
public:
  explicit Streebog(size_t digest_size);

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  using Block = std::array<uint64_t, 8>;

  void Absorb(const uint8_t* data, uint64_t bits);

  Block _h;
  Block _n{};
  Block _sigma{};
  std::array<uint8_t, sizeof(Block)> _buffer{};
  size_t _buffered{};
  size_t _digest_size;
};
