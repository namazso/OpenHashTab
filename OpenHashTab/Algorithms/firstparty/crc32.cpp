#include "crc32.h"

#include "crc.h"

uint32_t Crc32(uint32_t crc, const void* data, size_t size) {
  return ~Crc<uint32_t, 0xEDB88320, true, 145, 183, 211, 300>::Update(~crc, data, size);
}
