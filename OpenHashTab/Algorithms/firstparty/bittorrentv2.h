#pragma once
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

#include <openssl/sha2.h>

// BitTorrent v2 file Merkle root (BEP 52 "pieces root").
class BitTorrentV2 {
public:
  static constexpr size_t k_digest_size = SHA256_DIGEST_LENGTH;
  static constexpr size_t k_block_size = 16 * 1024;

  BitTorrentV2();

  void Update(const void* data, size_t size);
  void Finish(uint8_t* out);

private:
  using Hash = std::array<uint8_t, k_digest_size>;

  // Max tree height for a 64-bit byte count.
  static constexpr size_t k_levels = 64 - std::countr_zero(k_block_size);

  void PushLeaf();

  SHA256_CTX _leaf;
  size_t _filled{};
  uint64_t _leaves{};
  // _subtrees[i] holds the root of 2^i leaves when bit i of _leaves is set.
  std::array<Hash, k_levels> _subtrees;
};
