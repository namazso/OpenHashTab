#pragma once
#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

// Reflected CRC using sparse-multiple XOR folding for large inputs and slicing-by-16 for tails.
template <std::unsigned_integral T, T Polynomial, size_t... Taps>
class Crc {
  static constexpr size_t k_stride = 32;
  static constexpr size_t k_degree = std::max({Taps...});
  static constexpr size_t k_window = k_stride * k_degree;

  // Verify x^d + sum(x^(d - Tap)) == 0 (mod Polynomial) in GF(2). Raising to the 256th power
  // (k_stride = 32 bytes) preserves divisibility, enabling SIMD-friendly bytewise XOR folding.
  static constexpr bool k_taps_cancel = [] {
    T sum = 0;
    T power = T{1} << (std::numeric_limits<T>::digits - 1);
    for (size_t exponent = 0; exponent <= k_degree; ++exponent) {
      if (exponent == k_degree || ((exponent + Taps == k_degree) || ...))
        sum ^= power;
      power = (power >> 1) ^ (power & 1 ? Polynomial : 0);
    }
    return sum == 0;
  }();
  static_assert(k_taps_cancel);

  // Compile-time slicing-by-16 lookup tables.
  static constexpr auto k_tables = [] {
    std::array<std::array<T, 256>, 16> tables{};
    for (size_t i = 0; i < 256; ++i) {
      T crc = static_cast<T>(i);
      for (int bit = 0; bit < 8; ++bit)
        crc = (crc >> 1) ^ (crc & 1 ? Polynomial : 0);
      tables[0][i] = crc;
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
    crc = ~crc;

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

    return ~Slice(crc, in, size);
  }
};
