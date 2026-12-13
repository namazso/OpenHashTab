#include "blake2sp.h"

#include <algorithm>
#include <cstring>

// BLAKE2sp (8-lane parallel BLAKE2s) with transposed lane state for SIMD vectorization.
namespace {
  constexpr size_t k_depth = 2;

  constexpr std::array<uint32_t, 8> k_iv = {
    0x6A09E667,
    0xBB67AE85,
    0x3C6EF372,
    0xA54FF53A,
    0x510E527F,
    0x9B05688C,
    0x1F83D9AB,
    0x5BE0CD19
  };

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

  template <size_t N>
  using State = std::array<std::array<uint32_t, N>, 8>;

  // XORs the BLAKE2sp parameter block into the IV for leaf (depth 0) or root (depth 1) nodes.
  template <size_t N>
  State<N> MakeState(size_t node_depth) {
    State<N> h;
    for (size_t lane = 0; lane < N; ++lane) {
      for (size_t i = 0; i < 8; ++i)
        h[i][lane] = k_iv[i];
      h[0][lane] ^= static_cast<uint32_t>(Blake2sp::k_digest_size | Blake2sp::k_lanes << 16 | k_depth << 24);
      h[2][lane] ^= static_cast<uint32_t>(lane);
      h[3][lane] ^= static_cast<uint32_t>(node_depth << 16 | Blake2sp::k_digest_size << 24);
    }
    return h;
  }

  template <typename T>
  T Rotr(const T& value, int count) {
    return value >> count | value << (32 - count);
  }

  template <typename T>
  void G(T& a, T& b, T& c, T& d, const T& x, const T& y) {
    a += b + x;
    d = Rotr(d ^ a, 16);
    c += d;
    b = Rotr(b ^ c, 12);
    a += b + y;
    d = Rotr(d ^ a, 8);
    c += d;
    b = Rotr(b ^ c, 7);
  }

  // Compresses N lanes in parallel (N = 8 for full stripes, N = 1 for leaf tails and root).
  template <size_t N>
  void Compress(State<N>& h, const uint8_t* blocks, uint64_t counter, bool last_block, bool last_node) {
    using Lanes = uint32_t __attribute__((vector_size(N * sizeof(uint32_t))));

    Lanes m[16];
    for (size_t i = 0; i < 16; ++i)
      for (size_t lane = 0; lane < N; ++lane) {
        uint32_t word;
        std::memcpy(&word, blocks + lane * Blake2sp::k_block_size + i * sizeof(word), sizeof(word));
        m[i][lane] = word;
      }

    Lanes v[16];
    for (size_t i = 0; i < 8; ++i) {
      std::memcpy(&v[i], &h[i], sizeof(Lanes));
      v[i + 8] = Lanes{} + k_iv[i];
    }
    v[12] ^= static_cast<uint32_t>(counter);
    v[13] ^= static_cast<uint32_t>(counter >> 32);
    v[14] ^= last_block ? ~uint32_t{0} : 0;
    v[15] ^= last_node ? ~uint32_t{0} : 0;

    for (const auto& s : k_sigma) {
      G(v[0], v[4], v[8], v[12], m[s[0]], m[s[1]]);
      G(v[1], v[5], v[9], v[13], m[s[2]], m[s[3]]);
      G(v[2], v[6], v[10], v[14], m[s[4]], m[s[5]]);
      G(v[3], v[7], v[11], v[15], m[s[6]], m[s[7]]);
      G(v[0], v[5], v[10], v[15], m[s[8]], m[s[9]]);
      G(v[1], v[6], v[11], v[12], m[s[10]], m[s[11]]);
      G(v[2], v[7], v[8], v[13], m[s[12]], m[s[13]]);
      G(v[3], v[4], v[9], v[14], m[s[14]], m[s[15]]);
    }

    for (size_t i = 0; i < 8; ++i) {
      Lanes chained;
      std::memcpy(&chained, &h[i], sizeof(Lanes));
      chained ^= v[i] ^ v[i + 8];
      std::memcpy(&h[i], &chained, sizeof(Lanes));
    }
  }
} // namespace

Blake2sp::Blake2sp()
    : _h(MakeState<k_lanes>(0)) {
}

void Blake2sp::Update(const void* data, size_t size) {
  auto in = static_cast<const uint8_t*>(data);

  // Only compress a stripe once every lane is guaranteed to have more data following it;
  // otherwise a lane's block here is its last and must be finalized in Finish().
  while (_buffered + size > _buffer.size() - k_block_size) {
    const size_t take = k_stripe_size - std::min(_buffered, k_stripe_size);
    const uint8_t* stripe = in;
    if (_buffered) {
      std::memcpy(&_buffer[_buffered], in, take);
      stripe = _buffer.data();
    }
    _counter += k_block_size;
    Compress(_h, stripe, _counter, false, false);
    _buffered = _buffered + take - k_stripe_size;
    std::memmove(_buffer.data(), &_buffer[k_stripe_size], _buffered);
    in += take;
    size -= take;
  }

  std::memcpy(&_buffer[_buffered], in, size);
  _buffered += size;
}

void Blake2sp::Finish(uint8_t* out) {
  std::memset(&_buffer[_buffered], 0, _buffer.size() - _buffered);
  const auto pending = [this](size_t offset) { return std::min(k_block_size, _buffered - std::min(_buffered, offset)); };

  std::array<uint8_t, k_lanes * k_digest_size> digests;
  for (size_t lane = 0; lane < k_lanes; ++lane) {
    State<1> h;
    for (size_t i = 0; i < 8; ++i)
      h[i][0] = _h[i][lane];

    const uint8_t* block = &_buffer[lane * k_block_size];
    uint64_t counter = _counter + pending(lane * k_block_size);
    if (const size_t more = pending(k_stripe_size + lane * k_block_size)) {
      Compress(h, block, counter, false, false);
      block += k_stripe_size;
      counter += more;
    }
    Compress(h, block, counter, true, lane == k_lanes - 1);
    std::memcpy(&digests[lane * k_digest_size], h.data(), k_digest_size);
  }

  // Hash the concatenated leaf digests in the root node (depth 1).
  State<1> root = MakeState<1>(1);
  for (size_t offset = 0; offset < digests.size(); offset += k_block_size) {
    const bool last = offset + k_block_size == digests.size();
    Compress(root, &digests[offset], offset + k_block_size, last, last);
  }
  std::memcpy(out, root.data(), k_digest_size);
}
