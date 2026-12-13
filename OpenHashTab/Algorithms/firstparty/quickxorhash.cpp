#include "quickxorhash.h"

#include <algorithm>
#include <cstring>

// QuickXorHash shifts each byte by 11 bits mod 160, which repeats every 160 bytes.
// Fold input into 160 byte lanes here and defer the bit shifts until Finish().
void QuickXorHash::Update(const void* data, size_t size) {
  auto in = static_cast<const uint8_t*>(data);

  std::array<uint8_t, k_bits> block{};
  size_t remaining = size;
  for (; remaining >= k_bits; in += k_bits, remaining -= k_bits)
    for (size_t i = 0; i < k_bits; ++i)
      block[i] ^= in[i];
  for (size_t i = 0; i < remaining; ++i)
    block[i] ^= in[i];

  for (size_t i = 0; i < std::min(size, k_bits); ++i)
    _cells[(_size + i) % k_bits] ^= block[i];
  _size += size;
}

// Scatter each lane to its (i * 11) % 160 bit offset, then XOR the length into the last 8 bytes.
void QuickXorHash::Finish(uint8_t* out) const {
  constexpr size_t k_shift = 11;

  std::array<uint8_t, k_digest_size> hash{};
  for (size_t i = 0; i < k_bits; ++i) {
    const size_t bit = i * k_shift % k_bits;
    const unsigned value = static_cast<unsigned>(_cells[i]) << (bit % 8);
    hash[bit / 8] ^= static_cast<uint8_t>(value);
    hash[(bit / 8 + 1) % k_digest_size] ^= static_cast<uint8_t>(value >> 8);
  }
  for (size_t i = 0; i < sizeof(_size); ++i)
    hash[k_digest_size - sizeof(_size) + i] ^= static_cast<uint8_t>(_size >> (8 * i));

  std::memcpy(out, hash.data(), hash.size());
}
