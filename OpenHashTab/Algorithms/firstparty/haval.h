#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "blockbuffer.h"

template <size_t Passes, size_t Bits>
class Haval {
  static_assert(Passes >= 3 && Passes <= 5 && Bits >= 128 && Bits <= 256 && Bits % 32 == 0);

public:
  static constexpr size_t k_digest_size = Bits / 8;
  static constexpr size_t k_block_size = 128;

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<uint32_t, 8> _h{0x243F6A88, 0x85A308D3, 0x13198A2E, 0x03707344, 0xA4093822, 0x299F31D0, 0x082EFA98, 0xEC4E6C89};
  BlockBuffer<k_block_size> _buffer;
};

extern template class Haval<3, 128>;
extern template class Haval<3, 160>;
extern template class Haval<3, 192>;
extern template class Haval<3, 224>;
extern template class Haval<3, 256>;
extern template class Haval<4, 128>;
extern template class Haval<4, 160>;
extern template class Haval<4, 192>;
extern template class Haval<4, 224>;
extern template class Haval<4, 256>;
extern template class Haval<5, 128>;
extern template class Haval<5, 160>;
extern template class Haval<5, 192>;
extern template class Haval<5, 224>;
extern template class Haval<5, 256>;
