#include "fletcher.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <type_traits>

#include "endian.h"

namespace {
  template <typename T>
  using Twice = std::conditional_t<sizeof(T) == 1, uint16_t, std::conditional_t<sizeof(T) == 2, uint32_t, uint64_t>>;
} // namespace

// Sum whole blocks in parallel vector lanes to break the serial dependency, then fold with position weights.
template <std::unsigned_integral Word, std::unsigned_integral Sum, Sum Modulus, Sum Seed>
void Fletcher<Word, Sum, Modulus, Seed>::Add(const uint8_t* words, size_t count) {
  // Each lane holds two adjacent words on load, then accumulates one of them.
  using Lane = Twice<Word>;
  using Total = Twice<Lane>;
  using Lanes = Lane __attribute__((vector_size(64)));

  constexpr size_t k_lanes = sizeof(Lanes) / sizeof(Lane);
  constexpr size_t k_words = 2 * k_lanes;
  constexpr Word k_word_max = std::numeric_limits<Word>::max();

  // Max blocks before the triangular sum (0 + 1 + ... + n-1) * k_word_max overflows a Lane or Total.
  constexpr size_t k_max_blocks = [] {
    const uint64_t limit = std::min<uint64_t>(std::numeric_limits<Lane>::max(), std::numeric_limits<Total>::max() / k_words) / k_word_max;
    size_t blocks = 1;
    while (uint64_t{blocks + 1} * blocks / 2 <= limit)
      ++blocks;
    return blocks;
  }();
  // Ensure the folded sum2 update also fits in Total.
  static_assert(uint64_t{Modulus} * ((k_max_blocks + 1) * k_words + 1) + uint64_t{k_word_max} * k_max_blocks * (k_words * (k_words + 1) / 2) <= std::numeric_limits<Total>::max());

  Total sum1 = _sum1;
  Total sum2 = _sum2;

  while (count >= k_words) {
    const size_t blocks = std::min(count / k_words, k_max_blocks);

    Lanes sum_even{}, sum_odd{}, past_even{}, past_odd{};
    for (size_t block = 0; block < blocks; ++block, words += sizeof(Lanes)) {
      Lanes pairs;
      std::memcpy(&pairs, words, sizeof(pairs));
      past_even += sum_even;
      past_odd += sum_odd;
      sum_even += pairs & k_word_max;
      sum_odd += pairs >> std::numeric_limits<Word>::digits;
    }

    // Copy to arrays so the reduction below vectorizes; direct vector subscripting does not.
    const auto array = [](const Lanes& lanes) {
      std::array<Lane, k_lanes> values;
      std::memcpy(values.data(), &lanes, sizeof(lanes));
      return values;
    };
    const auto sums_even = array(sum_even), sums_odd = array(sum_odd);
    const auto pasts_even = array(past_even), pasts_odd = array(past_odd);

    // Each word contributes to sum2 once per remaining word in its block, plus k_words per subsequent block.
    Total total = 0, past = 0, weighted = 0;
    for (size_t i = 0; i < k_lanes; ++i) {
      total += Total{sums_even[i]} + sums_odd[i];
      past += Total{pasts_even[i]} + pasts_odd[i];
      weighted += static_cast<Total>(k_words - 2 * i) * sums_even[i] + static_cast<Total>(k_words - 2 * i - 1) * sums_odd[i];
    }
    sum2 = (sum2 + static_cast<Total>(blocks * k_words) * sum1 + static_cast<Total>(k_words) * (past % Modulus) + weighted) % Modulus;
    sum1 = (sum1 + total) % Modulus;
    count -= blocks * k_words;
  }

  for (; count; --count, words += sizeof(Word)) {
    sum1 += LoadLe<Word>(words);
    sum2 += sum1;
  }
  _sum1 = static_cast<Sum>(sum1 % Modulus);
  _sum2 = static_cast<Sum>(sum2 % Modulus);
}

template <std::unsigned_integral Word, std::unsigned_integral Sum, Sum Modulus, Sum Seed>
void Fletcher<Word, Sum, Modulus, Seed>::Update(const void* data, size_t size) {
  _buffer.Update(data, size, [this](const uint8_t* words, size_t count) { Add(words, count); });
}

template <std::unsigned_integral Word, std::unsigned_integral Sum, Sum Modulus, Sum Seed>
void Fletcher<Word, Sum, Modulus, Seed>::Finish(uint8_t* out) {
  if (const size_t buffered = _buffer.Buffered()) {
    auto& word = _buffer.Bytes();
    std::memset(&word[buffered], 0, word.size() - buffered);
    Add(word.data(), 1);
  }
  StoreBe(out, _sum2);
  StoreBe(out + sizeof(Sum), _sum1);
}

template class Fletcher<uint8_t, uint16_t, 65521, 1>;
template class Fletcher<uint16_t, uint16_t, 65535, 0>;
template class Fletcher<uint32_t, uint32_t, 0xFFFFFFFF, 0>;
