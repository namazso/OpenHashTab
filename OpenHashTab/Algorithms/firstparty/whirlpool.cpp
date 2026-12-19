#include "whirlpool.h"

#include <bit>
#include <cstring>

#include "endian.h"

// Whirlpool (Barreto & Rijmen) with compile-time T-tables.
namespace {
  using Block = std::array<uint8_t, Whirlpool::k_block_size>;

  constexpr size_t k_rounds = 10;

  // S-box built from 4-bit mini-boxes E, E^-1, and R.
  constexpr std::array<uint8_t, 256> k_sbox = [] {
    constexpr std::array<uint8_t, 16> e = {0x1, 0xB, 0x9, 0xC, 0xD, 0x6, 0xF, 0x3, 0xE, 0x8, 0x7, 0x4, 0xA, 0x2, 0x5, 0x0};
    constexpr std::array<uint8_t, 16> r = {0x7, 0xC, 0xB, 0xD, 0xE, 0x4, 0x9, 0xF, 0x6, 0x3, 0x8, 0xA, 0x2, 0x5, 0x1, 0x0};
    std::array<uint8_t, 16> e_inverse{};
    for (uint8_t i = 0; i < 16; ++i)
      e_inverse[e[i]] = i;

    std::array<uint8_t, 256> sbox{};
    for (size_t x = 0; x < sbox.size(); ++x) {
      const uint8_t high = e[x >> 4];
      const uint8_t low = e_inverse[x & 0xF];
      const uint8_t mixed = r[high ^ low];
      sbox[x] = static_cast<uint8_t>(e[high ^ mixed] << 4 | e_inverse[low ^ mixed]);
    }
    return sbox;
  }();

  // GF(2^8) multiply mod 0x11D.
  constexpr uint8_t Multiply(uint8_t a, uint8_t b) {
    uint8_t product = 0;
    for (; b; b >>= 1) {
      if (b & 1)
        product ^= a;
      a = static_cast<uint8_t>(a << 1 ^ (a & 0x80 ? 0x1D : 0));
    }
    return product;
  }

  // First row of the MDS circulant matrix.
  constexpr std::array<uint8_t, 8> k_diffusion = {1, 1, 4, 1, 8, 5, 2, 9};

  // Merged SubBytes + MixRows lookup tables, one per column.
  constexpr auto k_tables = [] {
    std::array<std::array<uint64_t, 256>, 8> tables{};
    for (size_t x = 0; x < 256; ++x) {
      uint64_t row = 0;
      for (size_t column = 0; column < 8; ++column)
        row |= uint64_t{Multiply(k_sbox[x], k_diffusion[column])} << (8 * column);
      for (size_t column = 0; column < 8; ++column)
        tables[column][x] = std::rotl(row, static_cast<int>(8 * column));
    }
    return tables;
  }();

  // Round constants: consecutive 8-byte slices of k_sbox in row 0.
  constexpr auto k_round_constants = [] {
    std::array<Block, k_rounds> constants{};
    for (size_t i = 0; i < 8 * k_rounds; ++i)
      constants[i / 8][i % 8] = k_sbox[i];
    return constants;
  }();

  // out must not alias in. Kept out of line so input bytes load from memory instead of
  // being extracted from registers, and to prevent cross-round vectorization.
  [[clang::noinline]] void Round(Block& out, const Block& in, const Block& add) {
    if constexpr (sizeof(void*) < 8) {
      // 32-bit x86 only has registers for one 64-bit row at a time.
#pragma clang loop unroll(full)
      for (size_t row = 0; row < 8; ++row) {
        uint64_t word = LoadLe<uint64_t>(&add[8 * row]);
#pragma clang loop unroll(full)
        for (size_t column = 0; column < 8; ++column)
          word ^= k_tables[column][in[8 * ((row - column) & 7) + column]];
        StoreLe(&out[8 * row], word);
      }
    } else {
      // Keep all 8 rows in registers; load 4 input bytes at a time to reduce load/extract overhead.
      std::array<uint64_t, 8> rows;
      for (size_t row = 0; row < 8; ++row)
        rows[row] = LoadLe<uint64_t>(&add[8 * row]);

#pragma clang loop unroll(full)
      for (size_t row = 0; row < 8; ++row)
#pragma clang loop unroll(full)
        for (size_t half = 0; half < 8; half += 4) {
          const uint32_t bytes = LoadLe<uint32_t>(&in[8 * row + half]);
#pragma clang loop unroll(full)
          for (size_t i = 0; i < 4; ++i)
            rows[(row + half + i) & 7] ^= k_tables[half + i][bytes >> (8 * i) & 0xFF];
        }

      for (size_t row = 0; row < 8; ++row)
        StoreLe(&out[8 * row], rows[row]);
    }
  }

  void Compress(Block& state, const uint8_t* data, size_t blocks) {
    Block h = state;
    for (; blocks; --blocks, data += Whirlpool::k_block_size) {
      Block key[2];
      Block text[2];
      key[0] = h;
      for (size_t i = 0; i < h.size(); ++i)
        text[0][i] = data[i] ^ h[i];

      static_assert(k_rounds % 2 == 0);
      for (size_t round = 0; round < k_rounds; ++round) {
        Round(key[~round & 1], key[round & 1], k_round_constants[round]);
        Round(text[~round & 1], text[round & 1], key[~round & 1]);
      }

      for (size_t i = 0; i < h.size(); ++i)
        h[i] ^= text[0][i] ^ data[i];
    }
    state = h;
  }
} // namespace

void Whirlpool::Update(const void* data, size_t size) {
  _buffer.Update(data, size, [this](const uint8_t* blocks, size_t count) { Compress(_h, blocks, count); });
}

void Whirlpool::Finish(uint8_t* out) {
  // 256-bit big-endian bit length.
  std::array<uint8_t, 32> bits{};
  StoreBe(&bits[24], _buffer.Size() * 8);
  _buffer.Pad(0x80, bits, [this](const uint8_t* block, size_t count) { Compress(_h, block, count); });

  std::memcpy(out, _h.data(), k_digest_size);
}
