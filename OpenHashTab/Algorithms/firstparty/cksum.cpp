#include "cksum.h"

#include <array>

#include "crc.h"
#include "endian.h"

namespace {
  // Same polynomial as CRC32, MSB-first, so the fold taps match.
  using Posix = Crc<uint32_t, 0x04C11DB7, false, 145, 183, 211, 300>;
} // namespace

void Cksum::Update(const void* data, size_t size) {
  _crc = Posix::Update(_crc, data, size);
  _size += size;
}

void Cksum::Finish(uint8_t* out) const {
  // Append the length in little-endian, omitting high zero bytes.
  std::array<uint8_t, sizeof(_size)> length;
  size_t count = 0;
  for (uint64_t rest = _size; rest; rest >>= 8)
    length[count++] = static_cast<uint8_t>(rest);

  StoreBe(out, ~Posix::Update(_crc, length.data(), count));
}
