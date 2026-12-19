#include "haval.h"

#include <bit>
#include <utility>

#include "endian.h"

// HAVAL version 1 (Zheng, Pieprzyk and Seberry, 1992).
namespace {
  using State = std::array<uint32_t, 8>;

  constexpr size_t k_steps = 32;

  // Word permutations for passes 2-5 (pass 1 uses natural order).
  constexpr std::array<std::array<uint8_t, k_steps>, 4> k_orders = {
    {
     {5, 14, 26, 18, 11, 28, 7, 16, 0, 23, 20, 22, 1, 10, 4, 8, 30, 3, 21, 9, 17, 24, 29, 6, 19, 12, 15, 13, 2, 25, 31, 27},
     {19, 9, 4, 20, 28, 17, 8, 22, 29, 14, 25, 12, 24, 30, 16, 26, 31, 15, 7, 3, 1, 0, 18, 27, 13, 6, 21, 10, 23, 11, 5, 2},
     {24, 4, 0, 14, 2, 7, 28, 23, 26, 6, 30, 20, 18, 25, 19, 3, 22, 11, 31, 21, 8, 27, 12, 9, 1, 29, 5, 15, 17, 10, 16, 13},
     {27, 3, 21, 26, 17, 11, 20, 29, 19, 0, 12, 7, 13, 8, 31, 10, 5, 9, 14, 30, 18, 6, 28, 24, 2, 23, 16, 22, 4, 1, 25, 15},
     }
  };

  // Passes 2-5 constants from the fractional part of pi (continuing after the IV).
  constexpr std::array<std::array<uint32_t, k_steps>, 4> k_constants = {
    {
     {0x452821E6, 0x38D01377, 0xBE5466CF, 0x34E90C6C, 0xC0AC29B7, 0xC97C50DD, 0x3F84D5B5, 0xB5470917, 0x9216D5D9, 0x8979FB1B, 0xD1310BA6, 0x98DFB5AC, 0x2FFD72DB, 0xD01ADFB7, 0xB8E1AFED, 0x6A267E96, 0xBA7C9045, 0xF12C7F99, 0x24A19947, 0xB3916CF7, 0x0801F2E2, 0x858EFC16, 0x636920D8, 0x71574E69, 0xA458FEA3, 0xF4933D7E, 0x0D95748F, 0x728EB658, 0x718BCD58, 0x82154AEE, 0x7B54A41D, 0xC25A59B5},
     {0x9C30D539, 0x2AF26013, 0xC5D1B023, 0x286085F0, 0xCA417918, 0xB8DB38EF, 0x8E79DCB0, 0x603A180E, 0x6C9E0E8B, 0xB01E8A3E, 0xD71577C1, 0xBD314B27, 0x78AF2FDA, 0x55605C60, 0xE65525F3, 0xAA55AB94, 0x57489862, 0x63E81440, 0x55CA396A, 0x2AAB10B6, 0xB4CC5C34, 0x1141E8CE, 0xA15486AF, 0x7C72E993, 0xB3EE1411, 0x636FBC2A, 0x2BA9C55D, 0x741831F6, 0xCE5C3E16, 0x9B87931E, 0xAFD6BA33, 0x6C24CF5C},
     {0x7A325381, 0x28958677, 0x3B8F4898, 0x6B4BB9AF, 0xC4BFE81B, 0x66282193, 0x61D809CC, 0xFB21A991, 0x487CAC60, 0x5DEC8032, 0xEF845D5D, 0xE98575B1, 0xDC262302, 0xEB651B88, 0x23893E81, 0xD396ACC5, 0x0F6D6FF3, 0x83F44239, 0x2E0B4482, 0xA4842004, 0x69C8F04A, 0x9E1F9B5E, 0x21C66842, 0xF6E96C9A, 0x670C9C61, 0xABD388F0, 0x6A51A0D2, 0xD8542F68, 0x960FA728, 0xAB5133A3, 0x6EEF0B6C, 0x137A3BE4},
     {0xBA3BF050, 0x7EFB2A98, 0xA1F1651D, 0x39AF0176, 0x66CA593E, 0x82430E88, 0x8CEE8619, 0x456F9FB4, 0x7D84A5C3, 0x3B8B5EBE, 0xE06F75D8, 0x85C12073, 0x401A449F, 0x56C16AA6, 0x4ED3AA62, 0x363F7706, 0x1BFEDF72, 0x429B023D, 0x37D0D724, 0xD00A1248, 0xDB0FEAD3, 0x49F1C09B, 0x075372C9, 0x80991B7B, 0x25D479D8, 0xF6E8DEF7, 0xE3FE501A, 0xB6794C3B, 0x976CE0BD, 0x04C006BA, 0xC1A94FB6, 0x409F60C4},
     }
  };

  // k_phi[Passes - 3][pass]: state word indices passed as (x6..x0) to F.
  constexpr std::array<std::array<std::array<uint8_t, 7>, 5>, 3> k_phi = {
    {
     {{{1, 0, 3, 5, 6, 2, 4}, {4, 2, 1, 0, 5, 3, 6}, {6, 1, 2, 3, 4, 5, 0}}},
     {{{2, 6, 1, 4, 5, 3, 0}, {3, 5, 2, 0, 1, 6, 4}, {1, 4, 3, 6, 0, 2, 5}, {6, 4, 0, 5, 2, 1, 3}}},
     {{{3, 4, 1, 0, 5, 2, 6}, {6, 2, 1, 0, 3, 4, 5}, {2, 6, 0, 4, 3, 1, 5}, {1, 5, 3, 2, 0, 4, 6}, {2, 5, 0, 6, 4, 3, 1}}},
     }
  };

  // Represents constant ^ (n & slope), where n is the previous step's output.
  // Evaluating F symbolically splits out everything independent of n so n only enters at the final AND/XOR.
  struct Affine {
    uint32_t constant;
    uint32_t slope;
    // Compile-time flag: true means the actual slope is ~slope.
    bool inverted;

    [[nodiscard]] uint32_t Slope() const { return inverted ? ~slope : slope; }

    // Keep inverted form split as (constant ^ n) ^ (n & slope); materializing ~slope adds a cycle on the critical path.
    [[nodiscard]] uint32_t At(uint32_t n) const { return inverted ? (constant ^ n) ^ (n & slope) : constant ^ (n & slope); }

    friend Affine operator^(const Affine& a, const Affine& b) { return {a.constant ^ b.constant, a.slope ^ b.slope, a.inverted != b.inverted}; }

    friend Affine operator&(const Affine& a, const Affine& b) {
      return {a.constant & b.constant, (a.constant & b.Slope()) ^ (a.Slope() & b.constant) ^ (a.Slope() & b.Slope()), false};
    }

    friend Affine operator~(const Affine& a) { return {~a.constant, a.slope, a.inverted}; }
  };

  [[clang::always_inline]] Affine F(size_t pass, const Affine& x6, const Affine& x5, const Affine& x4, const Affine& x3, const Affine& x2, const Affine& x1, const Affine& x0) {
    switch (pass) {
    case 0:
      return (x1 & (x0 ^ x4)) ^ (x2 & x5) ^ (x3 & x6) ^ x0;
    case 1:
      return (x2 & ((x1 & ~x3) ^ (x4 & x5) ^ x6 ^ x0)) ^ (x4 & (x1 ^ x5)) ^ (x3 & x5) ^ x0;
    case 2:
      return (x3 & ((x1 & x2) ^ x6 ^ x0)) ^ (x1 & x4) ^ (x2 & x5) ^ x0;
    case 3:
      return (x4 & ((x5 & ~x2) ^ (x3 & ~x6) ^ x1 ^ x6 ^ x0)) ^ (x3 & ((x1 & x2) ^ x5 ^ x6)) ^ (x2 & x6) ^ x0;
    default:
      return (x0 & ((x1 & x2 & x3) ^ ~x5)) ^ (x1 & x4) ^ (x2 & x5) ^ (x3 & x6);
    }
  }

  // v[0] is the previous step's output (n).
  Affine Argument(const State& v, size_t word) {
    return word ? Affine{v[word], 0, false} : Affine{0, 0, true};
  }

  // Pre-permuted message words with step constants added for passes 2+.
  template <size_t Passes>
  using Schedule = std::array<std::array<uint32_t, k_steps>, Passes - 1>;

  // Keep out of line so constants don't fold into steps as immediates on the critical path.
  template <size_t Passes>
  [[clang::noinline]] void Expand(Schedule<Passes>& m, const uint8_t* block) {
    for (size_t pass = 0; pass < m.size(); ++pass)
      for (size_t i = 0; i < k_steps; ++i)
        m[pass][i] = LoadLe<uint32_t>(block + 4 * k_orders[pass][i]) + k_constants[pass][i];
  }

  template <size_t Passes>
  [[clang::always_inline]] void Step(State& v, const Schedule<Passes>& m, const uint8_t* block, size_t i) {
    const size_t pass = i / k_steps;
    const size_t step = i % k_steps;
    const auto& phi = k_phi[Passes - 3][pass];

    const Affine f = F(pass, Argument(v, phi[0]), Argument(v, phi[1]), Argument(v, phi[2]), Argument(v, phi[3]), Argument(v, phi[4]), Argument(v, phi[5]), Argument(v, phi[6]));
    const uint32_t word = pass ? m[pass - 1][step] : LoadLe<uint32_t>(block + 4 * step);
    const uint32_t t = std::rotr(f.At(v[0]), 7) + std::rotr(v[7], 11) + word;
    v = {t, v[0], v[1], v[2], v[3], v[4], v[5], v[6]};
  }

  // Fully unroll so pass functions, permutations, and word indices fold at compile time.
  template <size_t Passes, size_t... I>
  void Compress(State& state, const uint8_t* data, size_t blocks, std::index_sequence<I...>) {
    State h = state;
    for (; blocks; --blocks, data += 4 * k_steps) {
      Schedule<Passes> m;
      Expand<Passes>(m, data);

      State v = h;
      (Step<Passes>(v, m, data, I), ...);

      for (size_t i = 0; i < h.size(); ++i)
        h[i] += v[i];
    }
    state = h;
  }

  template <size_t Passes>
  void Compress(State& state, const uint8_t* data, size_t blocks) {
    Compress<Passes>(state, data, blocks, std::make_index_sequence<Passes * k_steps>{});
  }

  // Bit-field start offsets for folding extra state words into shorter digests, indexed by folded word count.
  constexpr std::array<std::array<uint8_t, 7>, 5> k_fields = {
    {
     {},
     {27, 22, 18, 13, 9, 4, 0},
     {0, 5, 10, 16, 21, 26},
     {0, 6, 12, 19, 25},
     {0, 8, 16, 24},
     }
  };

  template <size_t Words>
  constexpr uint32_t FieldMask(size_t field) {
    const auto& fields = k_fields[8 - Words];
    unsigned end = 32;
    for (size_t i = 0; i < Words; ++i)
      if (fields[i] > fields[field] && fields[i] < end)
        end = fields[i];
    return static_cast<uint32_t>((uint64_t{1} << end) - (uint64_t{1} << fields[field]));
  }

  // Fold tail words into the first Words elements by extracting rotating bit slices and aligning to bit 0.
  template <size_t Words>
  void Fold(State& h) {
    constexpr size_t k_folded = 8 - Words;
    if constexpr (k_folded) {
      for (size_t i = 0; i < Words; ++i) {
        uint32_t fields = 0;
        for (size_t k = 0; k < k_folded; ++k)
          fields |= h[7 - k] & FieldMask<Words>((i + Words - k) % Words);
        h[i] += std::rotr(fields, k_fields[k_folded][(i + Words - (k_folded - 1)) % Words]);
      }
    }
  }
} // namespace

template <size_t Passes, size_t Bits>
void Haval<Passes, Bits>::Update(const void* data, size_t size) {
  _buffer.Update(data, size, [this](const uint8_t* blocks, size_t count) { Compress<Passes>(_h, blocks, count); });
}

template <size_t Passes, size_t Bits>
void Haval<Passes, Bits>::Finish(uint8_t* out) {
  constexpr unsigned k_version = 1;

  // Encode version, passes, and digest bit length in the padding tail.
  std::array<uint8_t, 10> tail;
  tail[0] = static_cast<uint8_t>((Bits & 3) << 6 | Passes << 3 | k_version);
  tail[1] = static_cast<uint8_t>(Bits >> 2);
  StoreLe(&tail[2], _buffer.Size() * 8);
  _buffer.Pad(0x01, tail, [this](const uint8_t* block, size_t count) { Compress<Passes>(_h, block, count); });

  Fold<Bits / 32>(_h);
  for (size_t i = 0; i < Bits / 32; ++i)
    StoreLe(out + 4 * i, _h[i]);
}

template class Haval<3, 128>;
template class Haval<3, 160>;
template class Haval<3, 192>;
template class Haval<3, 224>;
template class Haval<3, 256>;
template class Haval<4, 128>;
template class Haval<4, 160>;
template class Haval<4, 192>;
template class Haval<4, 224>;
template class Haval<4, 256>;
template class Haval<5, 128>;
template class Haval<5, 160>;
template class Haval<5, 192>;
template class Haval<5, 224>;
template class Haval<5, 256>;
