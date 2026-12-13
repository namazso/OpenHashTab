#include "streebog.h"

#include <algorithm>
#include <cstring>

// Streebog (GOST R 34.11-2012 / RFC 6986) using compile-time merged LPS lookup tables.
namespace {
  using Block = std::array<uint64_t, 8>;

  constexpr std::array<uint8_t, 256> k_sbox = {
    0xFC,
    0xEE,
    0xDD,
    0x11,
    0xCF,
    0x6E,
    0x31,
    0x16,
    0xFB,
    0xC4,
    0xFA,
    0xDA,
    0x23,
    0xC5,
    0x04,
    0x4D,
    0xE9,
    0x77,
    0xF0,
    0xDB,
    0x93,
    0x2E,
    0x99,
    0xBA,
    0x17,
    0x36,
    0xF1,
    0xBB,
    0x14,
    0xCD,
    0x5F,
    0xC1,
    0xF9,
    0x18,
    0x65,
    0x5A,
    0xE2,
    0x5C,
    0xEF,
    0x21,
    0x81,
    0x1C,
    0x3C,
    0x42,
    0x8B,
    0x01,
    0x8E,
    0x4F,
    0x05,
    0x84,
    0x02,
    0xAE,
    0xE3,
    0x6A,
    0x8F,
    0xA0,
    0x06,
    0x0B,
    0xED,
    0x98,
    0x7F,
    0xD4,
    0xD3,
    0x1F,
    0xEB,
    0x34,
    0x2C,
    0x51,
    0xEA,
    0xC8,
    0x48,
    0xAB,
    0xF2,
    0x2A,
    0x68,
    0xA2,
    0xFD,
    0x3A,
    0xCE,
    0xCC,
    0xB5,
    0x70,
    0x0E,
    0x56,
    0x08,
    0x0C,
    0x76,
    0x12,
    0xBF,
    0x72,
    0x13,
    0x47,
    0x9C,
    0xB7,
    0x5D,
    0x87,
    0x15,
    0xA1,
    0x96,
    0x29,
    0x10,
    0x7B,
    0x9A,
    0xC7,
    0xF3,
    0x91,
    0x78,
    0x6F,
    0x9D,
    0x9E,
    0xB2,
    0xB1,
    0x32,
    0x75,
    0x19,
    0x3D,
    0xFF,
    0x35,
    0x8A,
    0x7E,
    0x6D,
    0x54,
    0xC6,
    0x80,
    0xC3,
    0xBD,
    0x0D,
    0x57,
    0xDF,
    0xF5,
    0x24,
    0xA9,
    0x3E,
    0xA8,
    0x43,
    0xC9,
    0xD7,
    0x79,
    0xD6,
    0xF6,
    0x7C,
    0x22,
    0xB9,
    0x03,
    0xE0,
    0x0F,
    0xEC,
    0xDE,
    0x7A,
    0x94,
    0xB0,
    0xBC,
    0xDC,
    0xE8,
    0x28,
    0x50,
    0x4E,
    0x33,
    0x0A,
    0x4A,
    0xA7,
    0x97,
    0x60,
    0x73,
    0x1E,
    0x00,
    0x62,
    0x44,
    0x1A,
    0xB8,
    0x38,
    0x82,
    0x64,
    0x9F,
    0x26,
    0x41,
    0xAD,
    0x45,
    0x46,
    0x92,
    0x27,
    0x5E,
    0x55,
    0x2F,
    0x8C,
    0xA3,
    0xA5,
    0x7D,
    0x69,
    0xD5,
    0x95,
    0x3B,
    0x07,
    0x58,
    0xB3,
    0x40,
    0x86,
    0xAC,
    0x1D,
    0xF7,
    0x30,
    0x37,
    0x6B,
    0xE4,
    0x88,
    0xD9,
    0xE7,
    0x89,
    0xE1,
    0x1B,
    0x83,
    0x49,
    0x4C,
    0x3F,
    0xF8,
    0xFE,
    0x8D,
    0x53,
    0xAA,
    0x90,
    0xCA,
    0xD8,
    0x85,
    0x61,
    0x20,
    0x71,
    0x67,
    0xA4,
    0x2D,
    0x2B,
    0x09,
    0x5B,
    0xCB,
    0x9B,
    0x25,
    0xD0,
    0xBE,
    0xE5,
    0x6C,
    0x52,
    0x59,
    0xA6,
    0x74,
    0xD2,
    0xE6,
    0xF4,
    0xB4,
    0xC0,
    0xD1,
    0x66,
    0xAF,
    0xC2,
    0x39,
    0x4B,
    0x63,
    0xB6,
  };

  constexpr std::array<uint64_t, 64> k_matrix = {
    0x8E20FAA72BA0B470,
    0x47107DDD9B505A38,
    0xAD08B0E0C3282D1C,
    0xD8045870EF14980E,
    0x6C022C38F90A4C07,
    0x3601161CF205268D,
    0x1B8E0B0E798C13C8,
    0x83478B07B2468764,
    0xA011D380818E8F40,
    0x5086E740CE47C920,
    0x2843FD2067ADEA10,
    0x14AFF010BDD87508,
    0x0AD97808D06CB404,
    0x05E23C0468365A02,
    0x8C711E02341B2D01,
    0x46B60F011A83988E,
    0x90DAB52A387AE76F,
    0x486DD4151C3DFDB9,
    0x24B86A840E90F0D2,
    0x125C354207487869,
    0x092E94218D243CBA,
    0x8A174A9EC8121E5D,
    0x4585254F64090FA0,
    0xACCC9CA9328A8950,
    0x9D4DF05D5F661451,
    0xC0A878A0A1330AA6,
    0x60543C50DE970553,
    0x302A1E286FC58CA7,
    0x18150F14B9EC46DD,
    0x0C84890AD27623E0,
    0x0642CA05693B9F70,
    0x0321658CBA93C138,
    0x86275DF09CE8AAA8,
    0x439DA0784E745554,
    0xAFC0503C273AA42A,
    0xD960281E9D1D5215,
    0xE230140FC0802984,
    0x71180A8960409A42,
    0xB60C05CA30204D21,
    0x5B068C651810A89E,
    0x456C34887A3805B9,
    0xAC361A443D1C8CD2,
    0x561B0D22900E4669,
    0x2B838811480723BA,
    0x9BCF4486248D9F5D,
    0xC3E9224312C8C1A0,
    0xEFFA11AF0964EE50,
    0xF97D86D98A327728,
    0xE4FA2054A80B329C,
    0x727D102A548B194E,
    0x39B008152ACB8227,
    0x9258048415EB419D,
    0x492C024284FBAEC0,
    0xAA16012142F35760,
    0x550B8E9E21F7A530,
    0xA48B474F9EF5DC18,
    0x70A6A56E2440598E,
    0x3853DC371220A247,
    0x1CA76E95091051AD,
    0x0EDD37C48A08A6D8,
    0x07E095624504536C,
    0x8D70C431AC02A736,
    0xC83862965601DD1B,
    0x641C314B2B8EE083,
  };

  constexpr std::array<Block, 12> k_round_constants = {
    {
     {0xDD806559F2A64507, 0x05767436CC744D23, 0xA2422A08A460D315, 0x4B7CE09192676901, 0x714EB88D7585C4FC, 0x2F6A76432E45D016, 0xEBCB2F81C0657C1F, 0xB1085BDA1ECADAE9},
     {0xE679047021B19BB7, 0x55DDA21BD7CBCD56, 0x5CB561C2DB0AA7CA, 0x9AB5176B12D69958, 0x61D55E0F16B50131, 0xF3FEEA720A232B98, 0x4FE39D460F70B5D7, 0x6FA3B58AA99D2F1A},
     {0x991E96F50ABA0AB2, 0xC2B6F443867ADB31, 0xC1C93A376062DB09, 0xD3E20FE490359EB1, 0xF2EA7514B1297B7B, 0x06F15E5F529C1F8B, 0x0A39FC286A3D8435, 0xF574DCAC2BCE2FC7},
     {0x220CBEBC84E3D12E, 0x3453EAA193E837F1, 0xD8B71333935203BE, 0xA9D72C82ED03D675, 0x9D721CAD685E353F, 0x488E857E335C3C7D, 0xF948E1A05D71E4DD, 0xEF1FDFB3E81566D2},
     {0x601758FD7C6CFE57, 0x7A56A27EA9EA63F5, 0xDFFF00B723271A16, 0xBFCD1747253AF5A3, 0x359E35D7800FFFBD, 0x7F151C1F1686104A, 0x9A3F410C6CA92363, 0x4BEA6BACAD474799},
     {0xFA68407A46647D6E, 0xBF71C57236904F35, 0x0AF21F66C2BEC6B6, 0xCFFAA6B71C9AB7B4, 0x187F9AB49AF08EC6, 0x2D66C4F95142A46C, 0x6FA4C33B7A3039C0, 0xAE4FAEAE1D3AD3D9},
     {0x8886564D3A14D493, 0x3517454CA23C4AF3, 0x06476983284A0504, 0x0992ABC52D822C37, 0xD3473E33197A93C9, 0x399EC6C7E6BF87C9, 0x51AC86FEBF240954, 0xF4C70E16EEAAC5EC},
     {0xA47F0DD4BF02E71E, 0x36ACC2355951A8D9, 0x69D18D2BD1A5C42F, 0xF4892BCB929B0690, 0x89B4443B4DDBC49A, 0x4EB7F8719C36DE1E, 0x03E7AA020C6E4141, 0x9B1F5B424D93C9A7},
     {0x7261445183235ADB, 0x0E38DC92CB1F2A60, 0x7B2B8A9AA6079C54, 0x800A440BDBB2CEB1, 0x3CD955B7E00D0984, 0x3A7D3A1B25894224, 0x944C9AD8EC165FDE, 0x378F5A541631229B},
     {0x74B4C7FB98459CED, 0x3698FAD1153BB6C3, 0x7A1E6C303B7652F4, 0x9FE76702AF69334B, 0x1FFFE18A1B336103, 0x8941E71CFF8A78DB, 0x382AE548B2E4F3F3, 0xABBEDEA680056F52},
     {0x6BCAA4CD81F32D1B, 0xDEA2594AC06FD85D, 0xEFBACD1D7D476E98, 0x8A1D71EFEA48B9CA, 0x2001802114846679, 0xD8FA6BBBEBAB0761, 0x3002C6CD635AFE94, 0x7BCD9ED0EFC889FB},
     {0x48BC924AF11BD720, 0xFAF417D5D9B21B99, 0xE71DA4AA88E12852, 0x5D80EF9D1891CC86, 0xF82012D430219F9B, 0xCDA43C32BCDF1D77, 0xD21380B00449B17A, 0x378EE767F11631BA},
     }
  };

  // Combines the S-box (S), byte transpose (P), and linear matrix (L) into 8x256 lookup tables.
  constexpr auto k_tables = [] {
    std::array<std::array<uint64_t, 256>, 8> tables{};
    for (size_t column = 0; column < 8; ++column)
      for (size_t value = 0; value < 256; ++value)
        for (size_t bit = 0; bit < 8; ++bit)
          if (k_sbox[value] >> bit & 1)
            tables[column][value] ^= k_matrix[63 - 8 * column - bit];
    return tables;
  }();

  // Applies X (a ^ b) followed by LPS; vectorization is disabled to avoid slow SIMD gathers.
  [[clang::noinline]] void Lps(Block& out, const Block& a, const Block& b) {
    Block in;
    for (size_t column = 0; column < 8; ++column)
      in[column] = a[column] ^ b[column];

#pragma clang loop vectorize(disable)
    for (size_t row = 0; row < 8; ++row) {
      uint64_t word = 0;
      for (size_t column = 0; column < 8; ++column)
        word ^= k_tables[column][(in[column] >> (8 * row)) & 0xFF];
      out[row] = word;
    }
  }

  void Compress(Block& h, const Block& n, const Block& m) {
    Block key;
    Lps(key, h, n);
    Block state = m;
    for (const Block& constant : k_round_constants) {
      Lps(state, state, key);
      Lps(key, key, constant);
    }
    for (size_t i = 0; i < 8; ++i)
      h[i] ^= state[i] ^ key[i] ^ m[i];
  }

  // 512-bit little-endian addition mod 2^512 for the bit counter and block checksum.
  void Add(Block& sum, const Block& value) {
    uint64_t carry = 0;
    for (size_t i = 0; i < 8; ++i) {
      const uint64_t partial = sum[i] + value[i];
      const uint64_t total = partial + carry;
      carry = (partial < value[i]) | (total < partial);
      sum[i] = total;
    }
  }
} // namespace

Streebog::Streebog(size_t digest_size)
    : _digest_size(digest_size) {
  _h.fill(digest_size == 32 ? 0x0101010101010101 : 0);
}

void Streebog::Absorb(const uint8_t* data, uint64_t bits) {
  Block m;
  std::memcpy(m.data(), data, sizeof(m));
  Compress(_h, _n, m);
  Add(_n, {bits});
  Add(_sigma, m);
}

void Streebog::Update(const void* data, size_t size) {
  auto in = static_cast<const uint8_t*>(data);

  if (_buffered) {
    const size_t take = std::min(size, _buffer.size() - _buffered);
    std::memcpy(&_buffer[_buffered], in, take);
    _buffered += take;
    in += take;
    size -= take;
    if (_buffered < _buffer.size())
      return;
    Absorb(_buffer.data(), 8 * _buffer.size());
  }

  for (; size >= _buffer.size(); in += _buffer.size(), size -= _buffer.size())
    Absorb(in, 8 * _buffer.size());

  std::memcpy(_buffer.data(), in, size);
  _buffered = size;
}

// Pad with 0x01 and zeros, absorb the final block, then compress the bit count and checksum.
void Streebog::Finish(uint8_t* out) {
  std::memset(&_buffer[_buffered], 0, _buffer.size() - _buffered);
  _buffer[_buffered] = 1;
  Absorb(_buffer.data(), 8 * _buffered);
  Compress(_h, {}, _n);
  Compress(_h, {}, _sigma);
  std::memcpy(out, &_h[(sizeof(_h) - _digest_size) / sizeof(_h[0])], _digest_size);
}
