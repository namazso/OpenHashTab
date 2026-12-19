#include "skein.h"

#include <bit>
#include <cstring>
#include <utility>

#include "endian.h"

// Skein 1.3 (Threefish + UBI).
namespace {
  template <size_t N>
  using Words = std::array<uint64_t, N>;

  using Tweak = Words<2>;

  // Upper tweak word flags and UBI block types.
  constexpr uint64_t k_final = uint64_t{1} << 63;
  constexpr uint64_t k_first = uint64_t{1} << 62;
  constexpr uint64_t k_configuration = uint64_t{4} << 56;
  constexpr uint64_t k_message = uint64_t{48} << 56;
  constexpr uint64_t k_output = uint64_t{63} << 56;

  constexpr uint64_t k_key_parity = 0x1BD11BDAA9FC1A22;

  // Threefish-64*N parameters; rotations indexed by [round % 8][pair].
  template <size_t N>
  struct Threefish;

  template <>
  struct Threefish<4> {
    static constexpr size_t k_rounds = 72;
    static constexpr std::array<uint8_t, 4> k_permutation = {0, 3, 2, 1};
    static constexpr std::array<std::array<uint8_t, 2>, 8> k_rotations = {
      {
       {14, 16},
       {52, 57},
       {23, 40},
       {5, 37},
       {25, 33},
       {46, 12},
       {58, 22},
       {32, 32},
       }
    };
  };

  template <>
  struct Threefish<8> {
    static constexpr size_t k_rounds = 72;
    static constexpr std::array<uint8_t, 8> k_permutation = {2, 1, 4, 7, 6, 5, 0, 3};
    static constexpr std::array<std::array<uint8_t, 4>, 8> k_rotations = {
      {
       {46, 36, 19, 37},
       {33, 27, 14, 42},
       {17, 49, 36, 39},
       {44, 9, 54, 56},
       {39, 30, 34, 24},
       {13, 50, 10, 17},
       {25, 29, 39, 43},
       {8, 35, 56, 22},
       }
    };
  };

  template <>
  struct Threefish<16> {
    static constexpr size_t k_rounds = 80;
    static constexpr std::array<uint8_t, 16> k_permutation = {0, 9, 2, 13, 6, 11, 4, 15, 10, 7, 12, 3, 14, 5, 8, 1};
    static constexpr std::array<std::array<uint8_t, 8>, 8> k_rotations = {
      {
       {24, 13, 8, 47, 8, 17, 22, 37},
       {38, 19, 10, 55, 49, 18, 23, 52},
       {33, 4, 51, 13, 34, 41, 59, 17},
       {5, 20, 48, 41, 47, 28, 16, 25},
       {41, 9, 37, 31, 12, 47, 44, 30},
       {16, 34, 56, 51, 4, 53, 42, 41},
       {31, 44, 47, 46, 19, 42, 44, 25},
       {9, 48, 35, 52, 23, 31, 37, 20},
       }
    };
  };

  template <size_t N>
  [[clang::always_inline]] constexpr void AddSubkey(Words<N>& v, const Words<N + 1>& k, const Words<3>& t, size_t s) {
    for (size_t i = 0; i < N; ++i)
      v[i] += k[(s + i) % (N + 1)];
    v[N - 3] += t[s % 3];
    v[N - 2] += t[(s + 1) % 3];
    v[N - 1] += s;
  }

  template <size_t N>
  [[clang::always_inline]] constexpr void Round(Words<N>& v, const Words<N + 1>& k, const Words<3>& t, size_t round) {
    if (round % 4 == 0)
      AddSubkey(v, k, t, round / 4);

    for (size_t i = 0; i < N; i += 2) {
      v[i] += v[i + 1];
      v[i + 1] = std::rotl(v[i + 1], Threefish<N>::k_rotations[round % 8][i / 2]) ^ v[i];
    }

    const Words<N> mixed = v;
    for (size_t i = 0; i < N; ++i)
      v[i] = mixed[Threefish<N>::k_permutation[i]];
  }

  // One UBI block: Threefish(h, m, tweak) ^ m. Unrolled so permutations become register renames.
  template <size_t N, size_t... Rounds>
  [[clang::always_inline]] constexpr void Block(Words<N>& h, const Words<N>& m, const Tweak& tweak, std::index_sequence<Rounds...>) {
    Words<N + 1> k;
    k[N] = k_key_parity;
    for (size_t i = 0; i < N; ++i) {
      k[i] = h[i];
      k[N] ^= h[i];
    }
    const Words<3> t = {tweak[0], tweak[1], tweak[0] ^ tweak[1]};

    Words<N> v = m;
    (Round(v, k, t, Rounds), ...);
    AddSubkey(v, k, t, sizeof...(Rounds) / 4);

    for (size_t i = 0; i < N; ++i)
      h[i] = v[i] ^ m[i];
  }

  template <size_t N>
  constexpr auto k_all_rounds = std::make_index_sequence<Threefish<N>::k_rounds>{};

  // Precomputed IV from the configuration block.
  template <size_t N, size_t OutputBits>
  constexpr Words<N> k_iv = [] {
    // "SHA3" v1 schema + output length in bits.
    const Words<N> configuration = {0x133414853, OutputBits};
    Words<N> h{};
    Block(h, configuration, {32, k_first | k_final | k_configuration}, k_all_rounds<N>);
    return h;
  }();

  // Keep out of line: otherwise the loop's tweak induction variable causes LLVM to reassociate round adds and slow down >2x.
  template <size_t N>
  [[clang::noinline]] void CompressBlock(Words<N>& h, const Tweak& tweak, const uint8_t* block) {
    Words<N> m;
    for (size_t i = 0; i < N; ++i)
      m[i] = LoadLe<uint64_t>(block + i * sizeof(uint64_t));
    Block(h, m, tweak, k_all_rounds<N>);
  }

  template <size_t N>
  void Compress(Words<N>& h, Tweak& tweak, const uint8_t* data, size_t blocks, size_t size) {
    // Update in a local to avoid a store-forwarding stall when clearing k_first.
    Tweak t = tweak;
    for (; blocks; --blocks, data += sizeof(Words<N>)) {
      t[0] += size;
      CompressBlock(h, t, data);
      t[1] &= ~k_first;
    }
    tweak = t;
  }
} // namespace

template <size_t StateBits, size_t OutputBits>
Skein<StateBits, OutputBits>::Skein()
    : _h(k_iv<StateBits / 64, OutputBits>)
    , _tweak{0, k_first | k_message} {
}

template <size_t StateBits, size_t OutputBits>
void Skein<StateBits, OutputBits>::Update(const void* data, size_t size) {
  _buffer.Update(data, size, [this](const uint8_t* blocks, size_t count) { Compress(_h, _tweak, blocks, count, k_block_size); });
}

template <size_t StateBits, size_t OutputBits>
void Skein<StateBits, OutputBits>::Finish(uint8_t* out) {
  const size_t buffered = _buffer.Buffered();
  uint8_t* block = _buffer.Bytes().data();
  std::memset(block + buffered, 0, k_block_size - buffered);
  _tweak[1] |= k_final;
  Compress(_h, _tweak, block, 1, buffered);

  // Output block 0.
  const std::array<uint8_t, k_block_size> index{};
  Tweak tweak = {0, k_first | k_final | k_output};
  Compress(_h, tweak, index.data(), 1, sizeof(uint64_t));
  std::memcpy(out, _h.data(), k_digest_size);
}

template class Skein<256>;
template class Skein<512>;
template class Skein<1024>;
