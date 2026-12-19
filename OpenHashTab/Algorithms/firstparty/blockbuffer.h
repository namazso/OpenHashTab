#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

// Buffers input into fixed-size blocks. With KeepLast, a full block is held until more data
// arrives so Finish() always gets the final block.
template <size_t BlockSize, bool KeepLast = false>
class BlockBuffer {
public:
  [[nodiscard]] uint64_t Size() const { return _size; }

  [[nodiscard]] size_t Buffered() const {
    if constexpr (KeepLast)
      return _size ? static_cast<size_t>((_size - 1) % BlockSize) + 1 : 0;
    else
      return static_cast<size_t>(_size % BlockSize);
  }

  // Only the first Buffered() bytes are valid.
  [[nodiscard]] std::array<uint8_t, BlockSize>& Bytes() { return _bytes; }

  // Calls compress(blocks, count) for each completed block.
  template <typename Compress>
  void Update(const void* data, size_t size, Compress&& compress) {
    constexpr size_t k_keep = KeepLast;
    auto in = static_cast<const uint8_t*>(data);

    size_t buffered = Buffered();
    _size += size;

    if (buffered + size < BlockSize + k_keep) {
      std::memcpy(_bytes.data() + buffered, in, size);
      return;
    }

    if (buffered) {
      const size_t take = BlockSize - buffered;
      std::memcpy(_bytes.data() + buffered, in, take);
      compress(_bytes.data(), 1);
      in += take;
      size -= take;
    }

    if (const size_t blocks = (size - k_keep) / BlockSize) {
      compress(in, blocks);
      in += blocks * BlockSize;
      size -= blocks * BlockSize;
    }
    std::memcpy(_bytes.data(), in, size);
  }

  // Merkle-Damgard padding: marker byte, zero fill, and trailing length/tail.
  template <typename Compress>
  void Pad(uint8_t marker, std::span<const uint8_t> tail, Compress&& compress)
    requires(!KeepLast)
  {
    size_t buffered = Buffered();
    _bytes[buffered++] = marker;
    if (buffered > BlockSize - tail.size()) {
      std::memset(_bytes.data() + buffered, 0, BlockSize - buffered);
      compress(_bytes.data(), 1);
      buffered = 0;
    }
    std::memset(_bytes.data() + buffered, 0, BlockSize - tail.size() - buffered);
    std::memcpy(_bytes.data() + BlockSize - tail.size(), tail.data(), tail.size());
    compress(_bytes.data(), 1);
  }

private:
  std::array<uint8_t, BlockSize> _bytes;
  uint64_t _size{};
};
