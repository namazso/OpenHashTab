#include "blake2.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <type_traits>

// BLAKE2b/s (RFC 7693) and BLAKE2bp/sp, with transposed lane state for SIMD.
namespace {
  template <typename Word>
  constexpr int k_bits = std::numeric_limits<Word>::digits;

  // BLAKE2s IVs are the upper 32 bits of BLAKE2b's.
  constexpr std::array<uint64_t, 8> k_iv = {
    0x6A09E667F3BCC908,
    0xBB67AE8584CAA73B,
    0x3C6EF372FE94F82B,
    0xA54FF53A5F1D36F1,
    0x510E527FADE682D1,
    0x9B05688C2B3E6C1F,
    0x1F83D9ABFB41BD6B,
    0x5BE0CD19137E2179
  };

  template <typename Word>
  constexpr Word Iv(size_t i) {
    return static_cast<Word>(k_iv[i] >> (64 - k_bits<Word>));
  }

  constexpr std::array<std::array<uint8_t, 16>, 10> k_sigma = {
    {
     {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
     {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
     {11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4},
     {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
     {9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13},
     {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
     {12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11},
     {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
     {6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5},
     {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0},
     }
  };

  template <typename Word>
  constexpr size_t k_rounds = sizeof(Word) == 8 ? 12 : 10;

  template <typename Word>
  constexpr std::array<int, 4> k_rotations = sizeof(Word) == 8 ? std::array{32, 24, 16, 63} : std::array{16, 12, 8, 7};

  template <typename Word, size_t N>
  using State = std::array<std::array<Word, N>, 8>;

  // Build initial state for N nodes at node_depth (leaves == 1 for sequential).
  template <typename Word, size_t N>
  State<Word, N> MakeState(size_t leaves, size_t node_depth) {
    constexpr size_t k_digest_size = 8 * sizeof(Word);
    // Node offset is 8 bytes in BLAKE2b, 6 in BLAKE2s.
    constexpr size_t k_node_depth = sizeof(Word) == 8 ? 16 : 14;
    const bool tree = leaves > 1;

    State<Word, N> h;
    for (size_t node = 0; node < N; ++node) {
      std::array<uint8_t, 8 * sizeof(Word)> parameters{};
      parameters[0] = static_cast<uint8_t>(k_digest_size);
      parameters[2] = static_cast<uint8_t>(leaves); // fanout
      parameters[3] = tree ? 2 : 1;                 // depth
      parameters[8] = static_cast<uint8_t>(node);   // node offset
      parameters[k_node_depth] = static_cast<uint8_t>(node_depth);
      parameters[k_node_depth + 1] = tree ? static_cast<uint8_t>(k_digest_size) : 0; // inner length

      for (size_t i = 0; i < 8; ++i) {
        Word word;
        std::memcpy(&word, &parameters[i * sizeof(word)], sizeof(word));
        h[i][node] = Iv<Word>(i) ^ word;
      }
    }
    return h;
  }

  template <typename Word, typename T>
  T Rotr(const T& value, int count) {
    return value >> count | value << (k_bits<Word> - count);
  }

  template <typename Word, typename T>
  void G(T& a, T& b, T& c, T& d, const T& x, const T& y) {
    constexpr auto& r = k_rotations<Word>;
    a += b + x;
    d = Rotr<Word>(d ^ a, r[0]);
    c += d;
    b = Rotr<Word>(b ^ c, r[1]);
    a += b + y;
    d = Rotr<Word>(d ^ a, r[2]);
    c += d;
    b = Rotr<Word>(b ^ c, r[3]);
  }

  // Compress count stripes across N lanes. counter is each lane's total bytes after the last stripe;
  // last_block and last_node apply only to that stripe.
  template <typename Word, size_t N>
  void Compress(State<Word, N>& state, const uint8_t* blocks, size_t count, uint64_t counter, bool last_block, bool last_node) {
    constexpr size_t k_block_size = 16 * sizeof(Word);
    // Use a scalar for a single lane; a 1-element vector lowers to slower NEON ops on ARM64.
    using Vector = Word __attribute__((vector_size(N * sizeof(Word))));
    using Lanes = std::conditional_t<N == 1, Word, Vector>;

    Lanes h[8];
    std::memcpy(h, &state, sizeof(h));

    for (; count; --count, blocks += N * k_block_size) {
      Lanes m[16];
      for (size_t i = 0; i < 16; ++i)
        for (size_t lane = 0; lane < N; ++lane) {
          Word word;
          std::memcpy(&word, blocks + lane * k_block_size + i * sizeof(word), sizeof(word));
          if constexpr (N == 1)
            m[i] = word;
          else
            m[i][lane] = word;
        }

      const uint64_t hashed = counter - (count - 1) * k_block_size;
      Lanes v[16];
      for (size_t i = 0; i < 8; ++i) {
        v[i] = h[i];
        v[i + 8] = Lanes{} + Iv<Word>(i);
      }
      v[12] ^= static_cast<Word>(hashed);
      // High counter word (always 0 for 64-bit BLAKE2b; split shift avoids UB).
      v[13] ^= static_cast<Word>(hashed >> 32 >> (k_bits<Word> - 32));
      v[14] ^= count == 1 && last_block ? ~Word{0} : 0;
      v[15] ^= count == 1 && last_node ? ~Word{0} : 0;

      // Unroll scalar rounds so the message schedule folds into constants; SIMD code gets too big.
#pragma clang loop unroll_count(N == 1 ? k_rounds<Word> : 1)
      for (size_t round = 0; round < k_rounds<Word>; ++round) {
        const auto& s = k_sigma[round % k_sigma.size()];
        G<Word>(v[0], v[4], v[8], v[12], m[s[0]], m[s[1]]);
        G<Word>(v[1], v[5], v[9], v[13], m[s[2]], m[s[3]]);
        G<Word>(v[2], v[6], v[10], v[14], m[s[4]], m[s[5]]);
        G<Word>(v[3], v[7], v[11], v[15], m[s[6]], m[s[7]]);
        G<Word>(v[0], v[5], v[10], v[15], m[s[8]], m[s[9]]);
        G<Word>(v[1], v[6], v[11], v[12], m[s[10]], m[s[11]]);
        G<Word>(v[2], v[7], v[8], v[13], m[s[12]], m[s[13]]);
        G<Word>(v[3], v[4], v[9], v[14], m[s[14]], m[s[15]]);
      }

      for (size_t i = 0; i < 8; ++i)
        h[i] ^= v[i] ^ v[i + 8];
    }

    std::memcpy(&state, h, sizeof(h));
  }
} // namespace

template <std::unsigned_integral Word, size_t Lanes>
Blake2<Word, Lanes>::Blake2()
    : _h(MakeState<Word, Lanes>(Lanes, 0)) {
}

template <std::unsigned_integral Word, size_t Lanes>
void Blake2<Word, Lanes>::Update(const void* data, size_t size) {
  auto in = static_cast<const uint8_t*>(data);

  // Compress buffered stripes as incoming data completes them.
  while (_buffered && _buffered + size > _buffer.size()) {
    const size_t take = k_stripe_size - std::min(_buffered, k_stripe_size);
    std::memcpy(_buffer.data() + _buffered, in, take);
    _counter += k_block_size;
    Compress(_h, _buffer.data(), 1, _counter, false, false);
    _buffered = _buffered + take - k_stripe_size;
    std::memmove(_buffer.data(), _buffer.data() + k_stripe_size, _buffered);
    in += take;
    size -= take;
  }

  // Compress full stripes directly from input, leaving enough tail buffered.
  if (size > _buffer.size()) {
    const size_t stripes = (size + k_block_size - 1) / k_stripe_size - 1;
    _counter += stripes * k_block_size;
    Compress(_h, in, stripes, _counter, false, false);
    in += stripes * k_stripe_size;
    size -= stripes * k_stripe_size;
  }

  std::memcpy(_buffer.data() + _buffered, in, size);
  _buffered += size;
}

template <std::unsigned_integral Word, size_t Lanes>
void Blake2<Word, Lanes>::Finish(uint8_t* out) {
  std::memset(_buffer.data() + _buffered, 0, _buffer.size() - _buffered);
  const auto pending = [this](size_t offset) { return std::min(k_block_size, _buffered - std::min(_buffered, offset)); };

  // Finalize each lane with its remaining 1-2 buffered blocks (or an empty block if it saw no data).
  std::array<uint8_t, k_lanes * k_digest_size> digests;
  for (size_t lane = 0; lane < k_lanes; ++lane) {
    State<Word, 1> h;
    for (size_t i = 0; i < 8; ++i)
      h[i][0] = _h[i][lane];

    const uint8_t* block = &_buffer[lane * k_block_size];
    uint64_t counter = _counter + pending(lane * k_block_size);
    if (const size_t more = pending(k_stripe_size + lane * k_block_size)) {
      Compress(h, block, 1, counter, false, false);
      block += k_stripe_size;
      counter += more;
    }
    Compress(h, block, 1, counter, true, k_lanes > 1 && lane == k_lanes - 1);
    std::memcpy(&digests[lane * k_digest_size], h.data(), k_digest_size);
  }

  if constexpr (k_lanes > 1) {
    State<Word, 1> root = MakeState<Word, 1>(k_lanes, 1);
    Compress(root, digests.data(), digests.size() / k_block_size, digests.size(), true, true);
    std::memcpy(digests.data(), root.data(), k_digest_size);
  }
  std::memcpy(out, digests.data(), k_digest_size);
}

template class Blake2<uint64_t, 1>;
template class Blake2<uint32_t, 1>;
template class Blake2<uint64_t, 4>;
template class Blake2<uint32_t, 8>;
