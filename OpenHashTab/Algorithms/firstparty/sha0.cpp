#include "sha0.h"

#include <bit>
#include <utility>

#include "endian.h"

// SHA-0 (FIPS 180, 1993): SHA-1 without the rotation in the message schedule.
namespace {
  using State = std::array<uint32_t, 5>;
  using Schedule = std::array<uint32_t, 80>;

  constexpr std::array<uint32_t, 4> k_constants = {0x5A827999, 0x6ED9EBA1, 0x8F1BBCDC, 0xCA62C1D6};

  // Inline so Compress() reads schedule words straight from the vector registers.
  [[clang::always_inline]] void Expand(Schedule& w, const uint8_t* block) {
    for (size_t t = 0; t < 16; ++t)
      w[t] = LoadBe<uint32_t>(block + 4 * t);
    for (size_t t = 16; t < 32; ++t)
      w[t] = w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16];
    // Doubling the recurrence distances is equivalent in GF(2) and lets the loop vectorize.
    for (size_t t = 32; t < 80; ++t)
      w[t] = w[t - 6] ^ w[t - 16] ^ w[t - 28] ^ w[t - 32];

    for (size_t t = 0; t < 80; ++t)
      w[t] += k_constants[t / 20];
  }

  uint32_t F(size_t round, uint32_t b, uint32_t c, uint32_t d) {
    switch (round) {
    case 0:
      return d ^ (b & (c ^ d));
    case 2:
      return (b & c) | (d & (b | c));
    default:
      return b ^ c ^ d;
    }
  }

  void Step(State& v, const Schedule& w, size_t t) {
    const uint32_t e = v[4] + std::rotl(v[0], 5) + F(t / 20, v[1], v[2], v[3]) + w[t];
    v = {e, v[0], std::rotl(v[1], 30), v[2], v[3]};
  }

  // Fully unroll so round functions fold and state stays in registers.
  template <size_t... T>
  void Compress(State& state, const uint8_t* data, size_t blocks, std::index_sequence<T...>) {
    State h = state;
    for (; blocks; --blocks, data += Sha0::k_block_size) {
      Schedule w;
      Expand(w, data);

      State v = h;
      (Step(v, w, T), ...);

      for (size_t i = 0; i < h.size(); ++i)
        h[i] += v[i];
    }
    state = h;
  }

  void Compress(State& state, const uint8_t* data, size_t blocks) {
    Compress(state, data, blocks, std::make_index_sequence<80>{});
  }
} // namespace

void Sha0::Update(const void* data, size_t size) {
  _buffer.Update(data, size, [this](const uint8_t* blocks, size_t count) { Compress(_h, blocks, count); });
}

void Sha0::Finish(uint8_t* out) {
  std::array<uint8_t, 8> bits;
  StoreBe(bits.data(), _buffer.Size() * 8);
  _buffer.Pad(0x80, bits, [this](const uint8_t* block, size_t count) { Compress(_h, block, count); });

  for (size_t i = 0; i < _h.size(); ++i)
    StoreBe(out + 4 * i, _h[i]);
}
