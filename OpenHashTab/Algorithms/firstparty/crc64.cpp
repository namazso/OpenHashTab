#include "crc64.h"

#include "crc.h"

uint64_t Crc64(uint64_t crc, const void* data, size_t size) {
  return ~Crc<uint64_t, 0xC96C5795D7870F42, true, 26, 60, 86, 102, 160, 172, 178, 187, 200, 208, 235>::Update(~crc, data, size);
}
