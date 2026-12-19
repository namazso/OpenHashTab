#pragma once
#include <cstddef>
#include <cstdint>

// POSIX cksum (big-endian 32-bit digest).
class Cksum {
public:
  static constexpr size_t k_digest_size = 4;

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out) const;

private:
  uint32_t _crc{};
  uint64_t _size{};
};
