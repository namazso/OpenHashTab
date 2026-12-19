#include "sm3.h"

#include <bit>
#include <utility>

#include "endian.h"

// SM3 (GB/T 32905-2016).
namespace {
  using State = std::array<uint32_t, 8>;
  using Schedule = std::array<uint32_t, 68>;

  uint32_t P0(uint32_t x) {
    return x ^ std::rotl(x, 9) ^ std::rotl(x, 17);
  }

  uint32_t P1(uint32_t x) {
    return x ^ std::rotl(x, 15) ^ std::rotl(x, 23);
  }

  uint32_t FF(size_t j, uint32_t x, uint32_t y, uint32_t z) {
    return j < 16 ? x ^ y ^ z : (x & y) | ((x | y) & z);
  }

  uint32_t GG(size_t j, uint32_t x, uint32_t y, uint32_t z) {
    return j < 16 ? x ^ y ^ z : z ^ (x & (y ^ z));
  }

  // Expand w on the fly; precomputing the full schedule adds a serial chain before the rounds can start.
  void Step(State& v, Schedule& w, size_t j) {
    if (j + 4 >= 16)
      w[j + 4] = P1(w[j - 12] ^ w[j - 5] ^ std::rotl(w[j + 1], 15)) ^ std::rotl(w[j - 9], 7) ^ w[j - 2];

    const uint32_t t = std::rotl<uint32_t>(j < 16 ? 0x79CC4519 : 0x7A879D8A, j % 32);
    const uint32_t a12 = std::rotl(v[0], 12);
    const uint32_t ss1 = std::rotl(a12 + v[4] + t, 7);
    const uint32_t tt1 = FF(j, v[0], v[1], v[2]) + v[3] + (ss1 ^ a12) + (w[j] ^ w[j + 4]);
    const uint32_t tt2 = GG(j, v[4], v[5], v[6]) + v[7] + ss1 + w[j];
    v = {tt1, v[0], std::rotl(v[1], 9), v[2], P0(tt2), v[4], std::rotl(v[5], 19), v[6]};
  }

  // Fully unroll so round functions/constants fold and state stays in registers.
  template <size_t... J>
  void Compress(State& state, const uint8_t* data, size_t blocks, std::index_sequence<J...>) {
    State h = state;
    for (; blocks; --blocks, data += Sm3::k_block_size) {
      Schedule w;
      for (size_t j = 0; j < 16; ++j)
        w[j] = LoadBe<uint32_t>(data + 4 * j);

      State v = h;
      (Step(v, w, J), ...);

      for (size_t i = 0; i < h.size(); ++i)
        h[i] ^= v[i];
    }
    state = h;
  }

  void Compress(State& state, const uint8_t* data, size_t blocks) {
    Compress(state, data, blocks, std::make_index_sequence<64>{});
  }
} // namespace

void Sm3::Update(const void* data, size_t size) {
  _buffer.Update(data, size, [this](const uint8_t* blocks, size_t count) { Compress(_h, blocks, count); });
}

void Sm3::Finish(uint8_t* out) {
  std::array<uint8_t, 8> bits;
  StoreBe(bits.data(), _buffer.Size() * 8);
  _buffer.Pad(0x80, bits, [this](const uint8_t* block, size_t count) { Compress(_h, block, count); });

  for (size_t i = 0; i < _h.size(); ++i)
    StoreBe(out + 4 * i, _h[i]);
}
