#include "tiger.h"

#include <string_view>

#include "endian.h"

// Tiger (Anderson & Biham, 1996).
namespace {
  using State = std::array<uint64_t, 3>;

  // Raw arrays avoid std::array bounds checks hitting the constexpr step limit during S-box generation.
  using Words = uint64_t[8];

  struct Sboxes {
    uint64_t box[4][256];
  };

  constexpr void Round(uint64_t& a, uint64_t& b, uint64_t& c, uint64_t x, uint64_t multiplier, const Sboxes& t) {
    c ^= x;
    a -= t.box[0][c & 0xFF] ^ t.box[1][c >> 16 & 0xFF] ^ t.box[2][c >> 32 & 0xFF] ^ t.box[3][c >> 48 & 0xFF];
    b += t.box[3][c >> 8 & 0xFF] ^ t.box[2][c >> 24 & 0xFF] ^ t.box[1][c >> 40 & 0xFF] ^ t.box[0][c >> 56];
    b *= multiplier;
  }

  // Inline so multiplier stays constant and state stays in registers.
  [[clang::always_inline]] constexpr void Pass(uint64_t& a, uint64_t& b, uint64_t& c, const Words& x, uint64_t multiplier, const Sboxes& t) {
    Round(a, b, c, x[0], multiplier, t);
    Round(b, c, a, x[1], multiplier, t);
    Round(c, a, b, x[2], multiplier, t);
    Round(a, b, c, x[3], multiplier, t);
    Round(b, c, a, x[4], multiplier, t);
    Round(c, a, b, x[5], multiplier, t);
    Round(a, b, c, x[6], multiplier, t);
    Round(b, c, a, x[7], multiplier, t);
  }

  constexpr void KeySchedule(Words& x) {
    x[0] -= x[7] ^ 0xA5A5A5A5A5A5A5A5;
    x[1] ^= x[0];
    x[2] += x[1];
    x[3] -= x[2] ^ (~x[1] << 19);
    x[4] ^= x[3];
    x[5] += x[4];
    x[6] -= x[5] ^ (~x[4] >> 23);
    x[7] ^= x[6];
    x[0] += x[7];
    x[1] -= x[0] ^ (~x[7] << 19);
    x[2] ^= x[1];
    x[3] += x[2];
    x[4] -= x[3] ^ (~x[2] >> 23);
    x[5] ^= x[4];
    x[6] += x[5];
    x[7] -= x[6] ^ 0x0123456789ABCDEF;
  }

  constexpr void Compress(State& h, Words& x, const Sboxes& t) {
    auto [a, b, c] = h;
    Pass(a, b, c, x, 5, t);
    KeySchedule(x);
    Pass(c, a, b, x, 7, t);
    KeySchedule(x);
    Pass(b, c, a, x, 9, t);
    h = {a ^ h[0], b - h[1], c + h[2]};
  }

  // Standard S-box generator: 5 passes shuffling each byte column using Tiger itself as the PRNG.
  constexpr Sboxes k_sboxes = [] {
    constexpr std::string_view k_text = "Tiger - A Fast New Hash Function, by Ross Anderson and Eli Biham";
    constexpr size_t k_passes = 5;

    Words block{};
    for (size_t i = 0; i < k_text.size(); ++i)
      block[i / 8] |= uint64_t{static_cast<uint8_t>(k_text[i])} << (8 * (i % 8));

    Sboxes t{};
    for (auto& sbox : t.box)
      for (uint64_t i = 0; i < 256; ++i)
        sbox[i] = i * 0x0101010101010101;

    State state = Tiger::k_iv;
    size_t word = state.size() - 1;
    for (size_t pass = 0; pass < k_passes; ++pass)
      for (size_t i = 0; i < 256; ++i)
        for (auto& sbox : t.box) {
          if (++word == state.size()) {
            word = 0;
            Words x;
            for (size_t k = 0; k < 8; ++k)
              x[k] = block[k];
            Compress(state, x, t);
          }
          const uint64_t picks = state[word];
          for (size_t column = 0; column < 8; ++column) {
            const size_t j = picks >> (8 * column) & 0xFF;
            const uint64_t difference = (sbox[i] ^ sbox[j]) & (uint64_t{0xFF} << (8 * column));
            sbox[i] ^= difference;
            sbox[j] ^= difference;
          }
        }
    return t;
  }();

  void Compress(State& state, const uint8_t* data, size_t blocks) {
    State h = state;
    for (; blocks; --blocks, data += Tiger::k_block_size) {
      Words x;
      for (size_t i = 0; i < 8; ++i)
        x[i] = LoadLe<uint64_t>(data + 8 * i);
      Compress(h, x, k_sboxes);
    }
    state = h;
  }
} // namespace

void Tiger::Update(const void* data, size_t size) {
  _buffer.Update(data, size, [this](const uint8_t* blocks, size_t count) { Compress(_h, blocks, count); });
}

void Tiger::Finish(uint8_t* out) {
  std::array<uint8_t, 8> bits;
  StoreLe(bits.data(), _buffer.Size() * 8);
  _buffer.Pad(0x01, bits, [this](const uint8_t* block, size_t count) { Compress(_h, block, count); });

  for (size_t i = 0; i < _h.size(); ++i)
    StoreLe(out + 8 * i, _h[i]);
}
