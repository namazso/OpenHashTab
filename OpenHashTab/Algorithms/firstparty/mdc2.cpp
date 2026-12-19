#include "mdc2.h"

#include <bit>
#include <cstring>
#include <utility>

#include "endian.h"

// Chaining values stay under DES IP so each block's ciphertext feeds directly into the next key schedule.
namespace {
  // FIPS 46-3 tables (1-based MSB bit numbering).
  constexpr std::array<uint8_t, 64> k_initial_permutation = {58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4, 62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8, 57, 49, 41, 33, 25, 17, 9, 1, 59, 51, 43, 35, 27, 19, 11, 3, 61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7};

  constexpr std::array<uint8_t, 32> k_permutation = {16, 7, 20, 21, 29, 12, 28, 17, 1, 15, 23, 26, 5, 18, 31, 10, 2, 8, 24, 14, 32, 27, 3, 9, 19, 13, 30, 6, 22, 11, 4, 25};

  constexpr std::array<uint8_t, 56> k_permuted_choice_1 = {57, 49, 41, 33, 25, 17, 9, 1, 58, 50, 42, 34, 26, 18, 10, 2, 59, 51, 43, 35, 27, 19, 11, 3, 60, 52, 44, 36, 63, 55, 47, 39, 31, 23, 15, 7, 62, 54, 46, 38, 30, 22, 14, 6, 61, 53, 45, 37, 29, 21, 13, 5, 28, 20, 12, 4};

  constexpr std::array<uint8_t, 48> k_permuted_choice_2 = {14, 17, 11, 24, 1, 5, 3, 28, 15, 6, 21, 10, 23, 19, 12, 4, 26, 8, 16, 7, 27, 20, 13, 2, 41, 52, 31, 37, 47, 55, 30, 40, 51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32};

  constexpr std::array<uint8_t, 16> k_key_shifts = {1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1};

  constexpr std::array<std::array<uint8_t, 64>, 8> k_sboxes = {
    {
     {14, 4, 13, 1, 2, 15, 11, 8, 3, 10, 6, 12, 5, 9, 0, 7, 0, 15, 7, 4, 14, 2, 13, 1, 10, 6, 12, 11, 9, 5, 3, 8, 4, 1, 14, 8, 13, 6, 2, 11, 15, 12, 9, 7, 3, 10, 5, 0, 15, 12, 8, 2, 4, 9, 1, 7, 5, 11, 3, 14, 10, 0, 6, 13},
     {15, 1, 8, 14, 6, 11, 3, 4, 9, 7, 2, 13, 12, 0, 5, 10, 3, 13, 4, 7, 15, 2, 8, 14, 12, 0, 1, 10, 6, 9, 11, 5, 0, 14, 7, 11, 10, 4, 13, 1, 5, 8, 12, 6, 9, 3, 2, 15, 13, 8, 10, 1, 3, 15, 4, 2, 11, 6, 7, 12, 0, 5, 14, 9},
     {10, 0, 9, 14, 6, 3, 15, 5, 1, 13, 12, 7, 11, 4, 2, 8, 13, 7, 0, 9, 3, 4, 6, 10, 2, 8, 5, 14, 12, 11, 15, 1, 13, 6, 4, 9, 8, 15, 3, 0, 11, 1, 2, 12, 5, 10, 14, 7, 1, 10, 13, 0, 6, 9, 8, 7, 4, 15, 14, 3, 11, 5, 2, 12},
     {7, 13, 14, 3, 0, 6, 9, 10, 1, 2, 8, 5, 11, 12, 4, 15, 13, 8, 11, 5, 6, 15, 0, 3, 4, 7, 2, 12, 1, 10, 14, 9, 10, 6, 9, 0, 12, 11, 7, 13, 15, 1, 3, 14, 5, 2, 8, 4, 3, 15, 0, 6, 10, 1, 13, 8, 9, 4, 5, 11, 12, 7, 2, 14},
     {2, 12, 4, 1, 7, 10, 11, 6, 8, 5, 3, 15, 13, 0, 14, 9, 14, 11, 2, 12, 4, 7, 13, 1, 5, 0, 15, 10, 3, 9, 8, 6, 4, 2, 1, 11, 10, 13, 7, 8, 15, 9, 12, 5, 6, 3, 0, 14, 11, 8, 12, 7, 1, 14, 2, 13, 6, 15, 0, 9, 10, 4, 5, 3},
     {12, 1, 10, 15, 9, 2, 6, 8, 0, 13, 3, 4, 14, 7, 5, 11, 10, 15, 4, 2, 7, 12, 9, 5, 6, 1, 13, 14, 0, 11, 3, 8, 9, 14, 15, 5, 2, 8, 12, 3, 7, 0, 4, 10, 1, 13, 11, 6, 4, 3, 2, 12, 9, 5, 15, 10, 11, 14, 1, 7, 6, 0, 8, 13},
     {4, 11, 2, 14, 15, 0, 8, 13, 3, 12, 9, 7, 5, 10, 6, 1, 13, 0, 11, 7, 4, 9, 1, 10, 14, 3, 5, 12, 2, 15, 8, 6, 1, 4, 11, 13, 12, 3, 7, 14, 10, 15, 6, 8, 0, 5, 9, 2, 6, 11, 13, 8, 1, 4, 10, 7, 9, 5, 0, 15, 14, 2, 3, 12},
     {13, 2, 8, 4, 6, 15, 11, 1, 10, 9, 3, 14, 5, 0, 12, 7, 1, 15, 13, 8, 10, 3, 7, 4, 12, 5, 6, 11, 0, 14, 9, 2, 7, 11, 4, 1, 9, 12, 14, 2, 0, 6, 10, 13, 15, 3, 5, 8, 2, 1, 14, 7, 4, 10, 8, 13, 15, 12, 9, 0, 3, 5, 6, 11},
     }
  };

  // Raw pointer avoids std::array bounds checks hitting the constexpr step limit.
  template <size_t N>
  constexpr uint64_t Permute(uint64_t value, const std::array<uint8_t, N>& table, int width) {
    const uint8_t* sources = table.data();
    uint64_t out = 0;
    for (size_t i = 0; i < N; ++i)
      out = out << 1 | (value >> (width - sources[i]) & 1);
    return out;
  }

  constexpr void DeltaSwap(uint32_t& a, uint32_t& b, int shift, uint32_t mask) {
    const uint32_t t = (a >> shift ^ b) & mask;
    b ^= t;
    a ^= t << shift;
  }

  constexpr uint64_t InitialPermutation(uint64_t block) {
    auto left = static_cast<uint32_t>(block >> 32);
    auto right = static_cast<uint32_t>(block);
    DeltaSwap(left, right, 4, 0x0F0F0F0F);
    DeltaSwap(left, right, 16, 0x0000FFFF);
    DeltaSwap(right, left, 2, 0x33333333);
    DeltaSwap(right, left, 8, 0x00FF00FF);
    DeltaSwap(left, right, 1, 0x55555555);
    return uint64_t{left} << 32 | right;
  }

  constexpr uint64_t FinalPermutation(uint64_t block) {
    auto left = static_cast<uint32_t>(block >> 32);
    auto right = static_cast<uint32_t>(block);
    DeltaSwap(left, right, 1, 0x55555555);
    DeltaSwap(right, left, 8, 0x00FF00FF);
    DeltaSwap(right, left, 2, 0x33333333);
    DeltaSwap(left, right, 16, 0x0000FFFF);
    DeltaSwap(left, right, 4, 0x0F0F0F0F);
    return uint64_t{left} << 32 | right;
  }

  static_assert([] {
    for (int bit = 0; bit < 64; ++bit) {
      const uint64_t block = uint64_t{1} << bit;
      if (InitialPermutation(block) != Permute(block, k_initial_permutation, 64) || FinalPermutation(InitialPermutation(block)) != block)
        return false;
    }
    return true;
  }());

  // Halves stay rotated left by 1 bit during rounds so each S-box's 6-bit input aligns to a byte boundary
  // (directly for even boxes, rotr(4) for odd). Each round key is two 32-bit words matching that layout.
  using Subkeys = std::array<uint32_t, 32>;

  // Combined S-box + P tables (rotated left by 1). Indexed by full byte to skip masking the top 2 bits.
  constexpr auto k_sp = [] {
    std::array<std::array<uint32_t, 256>, 8> sp{};
    for (size_t box = 0; box < 8; ++box)
      for (uint32_t in = 0; in < 256; ++in) {
        const uint32_t row = (in >> 4 & 2) | (in & 1);
        const uint32_t column = in >> 1 & 15;
        const uint32_t out = uint32_t{k_sboxes[box][16 * row + column]} << (28 - 4 * box);
        sp[box][in] = std::rotl(static_cast<uint32_t>(Permute(out, k_permutation, 32)), 1);
      }
    return sp;
  }();

  constexpr void Round(uint32_t& half, uint32_t other, uint32_t key_even, uint32_t key_odd) {
    const uint32_t even = other ^ key_even;
    const uint32_t odd = std::rotr(other, 4) ^ key_odd;
    // S-box outputs are disjoint, so OR works like XOR. Grouping avoids a single vector reduction
    // and lets earlier lookups fold into half while shifted/rotated ones are still computing.
    half ^= k_sp[1][even >> 24];
    half ^= k_sp[7][even & 0xFF] | k_sp[5][even >> 8 & 0xFF];
    half ^= k_sp[3][even >> 16 & 0xFF] | k_sp[0][odd >> 24];
    half ^= k_sp[6][odd & 0xFF] | k_sp[4][odd >> 8 & 0xFF] | k_sp[2][odd >> 16 & 0xFF];
  }

  // Reference key schedule for building and checking the lookup tables.
  constexpr Subkeys ReferenceSubkeys(uint64_t key) {
    const uint64_t cd = Permute(key, k_permuted_choice_1, 64);
    auto c = static_cast<uint32_t>(cd >> 28);
    auto d = static_cast<uint32_t>(cd & 0xFFFFFFF);

    Subkeys keys{};
    for (size_t round = 0; round < 16; ++round) {
      const int shift = k_key_shifts[round];
      c = (c << shift | c >> (28 - shift)) & 0xFFFFFFF;
      d = (d << shift | d >> (28 - shift)) & 0xFFFFFFF;
      const uint64_t key48 = Permute(uint64_t{c} << 28 | d, k_permuted_choice_2, 56);
      const auto chunk = [&](int j) { return static_cast<uint32_t>(key48 >> (48 - 6 * j) & 63); };
      keys[2 * round] = chunk(8) | chunk(6) << 8 | chunk(4) << 16 | chunk(2) << 24;
      keys[2 * round + 1] = chunk(7) | chunk(5) << 8 | chunk(3) << 16 | chunk(1) << 24;
    }
    return keys;
  }

  // Under IP, PC-1 selects whole nibbles; bit offsets of the 7 nibbles for C and D.
  constexpr std::array<std::array<uint8_t, 7>, 2> k_key_nibbles = {
    {
     {28, 24, 60, 56, 20, 16, 52},
     {4, 0, 44, 40, 12, 8, 48},
     }
  };

  // Precomputed round-key contributions per C/D nibble (ORed together to build the full schedule).
  using KeyRow = std::array<uint16_t, 32>;

  constexpr auto k_key_rows = [] {
    std::array<std::array<std::array<KeyRow, 16>, 7>, 2> rows{};
    for (size_t half = 0; half < 2; ++half)
      for (size_t nibble = 0; nibble < 7; ++nibble)
        for (int bit = 0; bit < 4; ++bit) {
          const Subkeys keys = ReferenceSubkeys(FinalPermutation(uint64_t{1} << (k_key_nibbles[half][nibble] + bit)));
          for (size_t value = 0; value < 16; ++value)
            if (value >> bit & 1)
              for (size_t i = 0; i < 32; ++i)
                rows[half][nibble][value][i] |= static_cast<uint16_t>(half == 0 ? keys[i] >> 16 : keys[i]);
        }
    return rows;
  }();

  // Keep out of line to avoid spilling registers in Compress().
  [[clang::noinline]] constexpr Subkeys Schedule(uint64_t permuted_key) {
    KeyRow c{};
    KeyRow d{};
    for (size_t nibble = 0; nibble < 7; ++nibble) {
      const KeyRow& c_row = k_key_rows[0][nibble][permuted_key >> k_key_nibbles[0][nibble] & 15];
      const KeyRow& d_row = k_key_rows[1][nibble][permuted_key >> k_key_nibbles[1][nibble] & 15];
      for (size_t i = 0; i < 32; ++i) {
        c[i] |= c_row[i];
        d[i] |= d_row[i];
      }
    }

    Subkeys keys{};
    for (size_t i = 0; i < 32; ++i)
      keys[i] = uint32_t{c[i]} << 16 | d[i];
    return keys;
  }

  static_assert([] {
    for (const uint64_t key : std::array<uint64_t, 3>{0x0123456789ABCDEF, 0x133457799BBCDFF1, 0xFEFEFEFEFEFEFEFE}) {
      if (Schedule(InitialPermutation(key)) != ReferenceSubkeys(key))
        return false;
    }
    return true;
  }());

  // Encrypts block under both keys (with Davies-Meyer feed-forward), interleaving rounds for ILP.
  constexpr std::pair<uint64_t, uint64_t> EncryptTwice(uint64_t block, const Subkeys& keys1, const Subkeys& keys2) {
    const uint32_t left = std::rotl(static_cast<uint32_t>(block >> 32), 1);
    const uint32_t right = std::rotl(static_cast<uint32_t>(block), 1);
    uint32_t l1 = left, r1 = right;
    uint32_t l2 = left, r2 = right;
    for (size_t i = 0; i < 32; i += 4) {
      Round(l1, r1, keys1[i], keys1[i + 1]);
      Round(l2, r2, keys2[i], keys2[i + 1]);
      Round(r1, l1, keys1[i + 2], keys1[i + 3]);
      Round(r2, l2, keys2[i + 2], keys2[i + 3]);
    }
    // Final round leaves halves swapped.
    const auto feed_forward = [&](uint32_t l, uint32_t r) { return block ^ (uint64_t{std::rotr(r, 1)} << 32 | std::rotr(l, 1)); };
    return {feed_forward(l1, r1), feed_forward(l2, r2)};
  }

  // FIPS 81 DES test vector.
  static_assert([] {
    const Subkeys keys = Schedule(InitialPermutation(0x0123456789ABCDEF));
    const uint64_t block = InitialPermutation(0x4E6F772069732074);
    return FinalPermutation(EncryptTwice(block, keys, keys).first ^ block) == 0x3FA40E8A984D4815;
  }());

  // MDC-2 forces key bits 2..3 to 10 for h1 and 01 for h2.
  constexpr uint64_t k_key_bit_2 = InitialPermutation(0x4000000000000000);
  constexpr uint64_t k_key_bit_3 = InitialPermutation(0x2000000000000000);
  // Left-half mask under IP.
  constexpr uint64_t k_left = InitialPermutation(0xFFFFFFFF00000000);

  void Compress(std::array<uint64_t, 2>& state, const uint8_t* data, size_t blocks) {
    uint64_t h1 = state[0];
    uint64_t h2 = state[1];
    for (; blocks; --blocks, data += Mdc2::k_block_size) {
      const Subkeys keys1 = Schedule((h1 | k_key_bit_2) & ~k_key_bit_3);
      const Subkeys keys2 = Schedule((h2 | k_key_bit_3) & ~k_key_bit_2);

      const auto [a, b] = EncryptTwice(InitialPermutation(LoadBe<uint64_t>(data)), keys1, keys2);
      // Swap right halves between h1 and h2.
      h1 = (a & k_left) | (b & ~k_left);
      h2 = (b & k_left) | (a & ~k_left);
    }
    state = {h1, h2};
  }
} // namespace

static_assert(InitialPermutation(0x5252525252525252) == 0xFFFF0000000000FF && InitialPermutation(0x2525252525252525) == 0x0000FFFF00FF0000);

void Mdc2::Update(const void* data, size_t size) {
  _buffer.Update(data, size, [this](const uint8_t* blocks, size_t count) { Compress(_h, blocks, count); });
}

void Mdc2::Finish(uint8_t* out) {
  if (const size_t buffered = _buffer.Buffered()) {
    auto& block = _buffer.Bytes();
    std::memset(&block[buffered], 0, k_block_size - buffered);
    Compress(_h, block.data(), 1);
  }

  StoreBe(out, FinalPermutation(_h[0]));
  StoreBe(out + 8, FinalPermutation(_h[1]));
}
