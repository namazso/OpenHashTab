#pragma once
#include <concepts>
#include <cstddef>
#include <cstdint>

#include "blockbuffer.h"

// Fletcher checksum over little-endian words (zero-padded if the last word is short).
// Outputs sum2 then sum1, both big-endian.
template <std::unsigned_integral Word, std::unsigned_integral Sum, Sum Modulus, Sum Seed>
class Fletcher {
public:
  static constexpr size_t k_digest_size = 2 * sizeof(Sum);

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  void Add(const uint8_t* words, size_t count);

  Sum _sum1{Seed};
  Sum _sum2{};
  BlockBuffer<sizeof(Word)> _buffer;
};

extern template class Fletcher<uint8_t, uint16_t, 65521, 1>;
extern template class Fletcher<uint16_t, uint16_t, 65535, 0>;
extern template class Fletcher<uint32_t, uint32_t, 0xFFFFFFFF, 0>;

using Adler32 = Fletcher<uint8_t, uint16_t, 65521, 1>;
using Fletcher32 = Fletcher<uint16_t, uint16_t, 65535, 0>;
using Fletcher64 = Fletcher<uint32_t, uint32_t, 0xFFFFFFFF, 0>;
