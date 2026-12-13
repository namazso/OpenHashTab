#include "ripemd160.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>

// RIPEMD-160 with compile-time word schedules and a fully unrolled 80-step compression loop.
namespace {
  using State = std::array<uint32_t, 5>;
  using Words = std::array<uint32_t, 16>;
  using Schedule = std::array<std::array<Words, 5>, 2>;
  using Row = std::array<uint8_t, 16>;

  constexpr std::array<std::array<uint32_t, 5>, 2> k_constants = {
    {
     {0x00000000, 0x5A827999, 0x6ED9EBA1, 0x8F1BBCDC, 0xA953FD4E},
     {0x50A28BE6, 0x5C4DD124, 0x6D703EF3, 0x7A6D76E9, 0x00000000},
     }
  };

  constexpr std::array<Row, 5> k_shifts = {
    {
     {11, 14, 15, 12, 5, 8, 7, 9, 11, 13, 14, 15, 6, 7, 9, 8},
     {12, 13, 11, 15, 6, 9, 9, 7, 12, 15, 11, 13, 7, 8, 7, 7},
     {13, 15, 14, 11, 7, 7, 6, 8, 13, 14, 13, 12, 5, 5, 6, 9},
     {14, 11, 12, 14, 8, 6, 5, 5, 15, 12, 15, 14, 9, 9, 8, 6},
     {15, 12, 13, 13, 9, 5, 8, 6, 14, 11, 12, 11, 8, 6, 5, 5},
     }
  };

  constexpr Row k_rho = {7, 4, 13, 1, 10, 6, 15, 3, 12, 0, 9, 5, 2, 14, 11, 8};

  // Generates the 5-round word index schedules for the left (i) and right (9i + 5) lines.
  constexpr std::array<Row, 5> MakeOrders(size_t multiplier, size_t offset) {
    std::array<Row, 5> orders{};
    for (size_t i = 0; i < 16; ++i)
      orders[0][i] = static_cast<uint8_t>((multiplier * i + offset) % 16);
    for (size_t round = 1; round < 5; ++round)
      for (size_t i = 0; i < 16; ++i)
        orders[round][i] = k_rho[orders[round - 1][i]];
    return orders;
  }

  constexpr std::array<std::array<Row, 5>, 2> k_orders = {MakeOrders(1, 0), MakeOrders(9, 5)};

  // Pre-adds round constants to message words; noinline keeps Compress() register pressure down.
  [[clang::noinline]] void Expand(Schedule& w, const uint8_t* block) {
    Words m;
    std::memcpy(m.data(), block, sizeof(m));

    for (size_t line = 0; line < 2; ++line)
      for (size_t round = 0; round < 5; ++round)
        for (size_t i = 0; i < 16; ++i)
          w[line][round][i] = m[i] + k_constants[line][round];
  }

  uint32_t F(size_t function, uint32_t x, uint32_t y, uint32_t z) {
    switch (function) {
    case 0:
      return x ^ y ^ z;
    case 1:
      return (x & y) | (~x & z);
    case 2:
      return (x | ~y) ^ z;
    case 3:
      return (x & z) | (y & ~z);
    default:
      return x ^ (y | ~z);
    }
  }

  void Step(State& v, size_t function, uint32_t word, int shift) {
    const uint32_t t = std::rotl(v[0] + F(function, v[1], v[2], v[3]) + word, shift) + v[4];
    v = {v[4], t, v[1], std::rotl(v[2], 10), v[3]};
  }

  void Steps(State& left, State& right, const Schedule& w, size_t i) {
    const size_t round = i / 16;
    const size_t l = k_orders[0][round][i % 16];
    const size_t r = k_orders[1][round][i % 16];
    Step(left, round, w[0][round][l], k_shifts[round][l]);
    Step(right, 4 - round, w[1][round][r], k_shifts[round][r]);
  }

  // Fully unrolls all 80 dual-line steps so schedules, round functions, and shifts stay constant.
  template <size_t... I>
  void Compress(State& state, const uint8_t* data, size_t blocks, std::index_sequence<I...>) {
    State h = state;
    for (; blocks; --blocks, data += Ripemd160::k_block_size) {
      Schedule w;
      Expand(w, data);

      State left = h;
      State right = h;
      (Steps(left, right, w, I), ...);

      h = {
        h[1] + left[2] + right[3],
        h[2] + left[3] + right[4],
        h[3] + left[4] + right[0],
        h[4] + left[0] + right[1],
        h[0] + left[1] + right[2],
      };
    }
    state = h;
  }

  void Compress(State& state, const uint8_t* data, size_t blocks) {
    Compress(state, data, blocks, std::make_index_sequence<80>{});
  }
} // namespace

void Ripemd160::Update(const void* data, size_t size) {
  auto in = static_cast<const uint8_t*>(data);

  size_t buffered = _size % k_block_size;
  _size += size;

  if (buffered) {
    const size_t take = std::min(size, k_block_size - buffered);
    std::memcpy(&_buffer[buffered], in, take);
    buffered += take;
    in += take;
    size -= take;
    if (buffered < k_block_size)
      return;
    Compress(_h, _buffer.data(), 1);
  }

  const size_t blocks = size / k_block_size;
  Compress(_h, in, blocks);
  std::memcpy(_buffer.data(), in + blocks * k_block_size, size % k_block_size);
}

void Ripemd160::Finish(uint8_t* out) {
  static constexpr std::array<uint8_t, k_block_size> k_padding = {0x80};

  const uint64_t bits = _size * 8;
  Update(k_padding.data(), 1 + (k_block_size - 1 - sizeof(bits) - _size) % k_block_size);
  Update(&bits, sizeof(bits));
  std::memcpy(out, _h.data(), k_digest_size);
}
