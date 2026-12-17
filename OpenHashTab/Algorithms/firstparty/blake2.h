#pragma once
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>

// Lanes == 1 is BLAKE2b/s; Lanes > 1 is parallel BLAKE2bp/sp.
template <std::unsigned_integral Word, size_t Lanes>
class Blake2 {
public:
  static constexpr size_t k_digest_size = 8 * sizeof(Word);
  static constexpr size_t k_block_size = 16 * sizeof(Word);
  static constexpr size_t k_lanes = Lanes;
  static constexpr size_t k_stripe_size = k_lanes * k_block_size;

  Blake2();

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  std::array<std::array<Word, k_lanes>, 8> _h;
  // Hold a stripe until every lane has more data, since the last block needs the final flag.
  std::array<uint8_t, 2 * k_stripe_size - k_block_size> _buffer;
  size_t _buffered{};
  uint64_t _counter{};
};

extern template class Blake2<uint64_t, 1>;
extern template class Blake2<uint32_t, 1>;
extern template class Blake2<uint64_t, 4>;
extern template class Blake2<uint32_t, 8>;

using Blake2b = Blake2<uint64_t, 1>;
using Blake2s = Blake2<uint32_t, 1>;
using Blake2bp = Blake2<uint64_t, 4>;
using Blake2sp = Blake2<uint32_t, 8>;
