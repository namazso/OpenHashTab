#pragma once
#include <bit>
#include <concepts>
#include <cstdint>
#include <cstring>

// Unaligned fixed-endian word access.
static_assert(std::endian::native == std::endian::little);

template <std::unsigned_integral T>
T LoadLe(const uint8_t* in) {
  T value;
  std::memcpy(&value, in, sizeof(value));
  return value;
}

template <std::unsigned_integral T>
T LoadBe(const uint8_t* in) {
  return std::byteswap(LoadLe<T>(in));
}

template <std::unsigned_integral T>
void StoreLe(uint8_t* out, T value) {
  std::memcpy(out, &value, sizeof(value));
}

template <std::unsigned_integral T>
void StoreBe(uint8_t* out, T value) {
  StoreLe(out, std::byteswap(value));
}
