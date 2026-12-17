#include "bittorrentv2.h"

#include <algorithm>
#include <cstring>

namespace {
  using Hash = std::array<uint8_t, SHA256_DIGEST_LENGTH>;

  Hash Parent(const Hash& left, const Hash& right) {
    SHA256_CTX ctx;
    SHA256_Init(&ctx);
    SHA256_Update(&ctx, left.data(), left.size());
    SHA256_Update(&ctx, right.data(), right.size());

    Hash parent;
    SHA256_Final(parent.data(), &ctx);
    return parent;
  }
} // namespace

BitTorrentV2::BitTorrentV2() {
  SHA256_Init(&_leaf);
}

void BitTorrentV2::Update(const void* data, size_t size) {
  auto in = static_cast<const uint8_t*>(data);

  while (size) {
    // Keep a full block open until more data arrives so Finish() always handles the last leaf.
    if (_filled == k_block_size)
      PushLeaf();

    const size_t take = std::min(size, k_block_size - _filled);
    SHA256_Update(&_leaf, in, take);
    _filled += take;
    in += take;
    size -= take;
  }
}

void BitTorrentV2::PushLeaf() {
  Hash node;
  SHA256_Final(node.data(), &_leaf);
  SHA256_Init(&_leaf);
  _filled = 0;

  size_t level = 0;
  for (; _leaves >> level & 1; ++level)
    node = Parent(_subtrees[level], node);
  _subtrees[level] = node;
  ++_leaves;
}

void BitTorrentV2::Finish(uint8_t* out) {
  // Empty files have no BEP 52 root; return all zeros.
  Hash node{};
  if (_filled)
    SHA256_Final(node.data(), &_leaf);

  // Walk up the right edge, pairing with left subtrees or zero padding.
  Hash padding{};
  for (size_t level = 0; _leaves >> level; ++level) {
    const bool has_left = _leaves >> level & 1;
    node = has_left ? Parent(_subtrees[level], node) : Parent(node, padding);
    padding = Parent(padding, padding);
  }

  std::memcpy(out, node.data(), node.size());
}
