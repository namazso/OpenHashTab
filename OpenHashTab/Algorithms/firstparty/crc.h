#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

// CRC with sparse-multiple XOR folding for bulk input and slicing-by-16 for the tail.
// Reflected CRCs process LSB-first with a bit-reversed Polynomial; non-reflected ones are MSB-first.
// Update() operates on the raw shift register without pre/post inversion.
template <std::unsigned_integral T, T Polynomial, bool Reflected, size_t... Taps>
class Crc {
  static constexpr int k_bits = std::numeric_limits<T>::digits;
  static constexpr size_t k_stride = 32;
  static constexpr size_t k_degree = std::max({Taps...});
  static constexpr size_t k_window = k_stride * k_degree;

  static constexpr T TimesX(T value) {
    return Reflected ? (value >> 1) ^ (value & 1 ? Polynomial : 0) : (value << 1) ^ (value >> (k_bits - 1) ? Polynomial : 0);
  }

  // Put the next message-facing byte in the low byte so table lookups and slicing work the same for both bit orders.
  static constexpr T MessageOrder(T crc) {
    return Reflected ? crc : std::byteswap(crc);
  }

  // Verify x^d + sum(x^(d - Tap)) == 0 (mod Polynomial) in GF(2). Raising to the 256th power
  // (k_stride = 32 bytes) preserves divisibility, enabling SIMD-friendly bytewise XOR folding.
  static constexpr bool k_taps_cancel = [] {
    T sum = 0;
    T power = Reflected ? T{1} << (k_bits - 1) : T{1};
    for (size_t exponent = 0; exponent <= k_degree; ++exponent) {
      if (exponent == k_degree || ((exponent + Taps == k_degree) || ...))
        sum ^= power;
      power = TimesX(power);
    }
    return sum == 0;
  }();
  static_assert(k_taps_cancel);

  // Compile-time slicing-by-16 lookup tables.
  static constexpr auto k_tables = [] {
    std::array<std::array<T, 256>, 16> tables{};
    for (size_t i = 0; i < 256; ++i) {
      T crc = MessageOrder(static_cast<T>(i));
      for (int bit = 0; bit < 8; ++bit)
        crc = TimesX(crc);
      tables[0][i] = MessageOrder(crc);
    }
    for (size_t slice = 1; slice < tables.size(); ++slice)
      for (size_t i = 0; i < 256; ++i)
        tables[slice][i] = (tables[slice - 1][i] >> 8) ^ tables[0][tables[slice - 1][i] & 0xFF];
    return tables;
  }();

  static T Slice(T crc, const uint8_t* data, size_t size) {
    for (; size >= 16; data += 16, size -= 16) {
      uint64_t low, high;
      std::memcpy(&low, data, 8);
      std::memcpy(&high, data + 8, 8);
      low ^= crc;
      crc = 0;
      for (size_t i = 0; i < 8; ++i)
        crc ^= k_tables[7 - i][(high >> (8 * i)) & 0xFF];
      for (size_t i = 8; i-- > 0;)
        crc ^= k_tables[15 - i][(low >> (8 * i)) & 0xFF];
    }
    for (; size; ++data, --size)
      crc = (crc >> 8) ^ k_tables[0][(crc ^ *data) & 0xFF];
    return crc;
  }

public:
  static T Update(T crc, const void* data, size_t size) {
    auto in = static_cast<const uint8_t*>(data);
    crc = MessageOrder(crc);

    // Fold full windows down to one window via the sparse polynomial multiple, then slice.
    if (size >= 2 * k_window) {
      alignas(k_stride) std::array<uint8_t, 2 * k_window> history{};
      std::memcpy(history.data(), &crc, sizeof(crc));

      for (; size >= 2 * k_window; in += k_window, size -= k_window) {
        for (size_t i = 0; i < k_window; ++i)
          history[k_window + i] = (in[i] ^ ... ^ history[k_window + i - k_stride * Taps]);
        std::memcpy(history.data(), &history[k_window], k_window);
      }

      const auto tail = &history[k_window];
      std::memcpy(tail, in, k_window);
      for (const size_t tap : {k_stride * Taps...})
        for (size_t i = 0; i < tap; ++i)
          tail[i] ^= history[k_window - tap + i];

      crc = Slice(0, tail, k_window);
      in += k_window;
      size -= k_window;
    }

    return MessageOrder(Slice(crc, in, size));
  }
};
