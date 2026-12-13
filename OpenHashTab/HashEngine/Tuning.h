//    Copyright 2019-2025 namazso <admin@namazso.eu>
//    This file is part of OpenHashTab.
//
//    OpenHashTab is free software: you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation, either version 3 of the License, or
//    (at your option) any later version.
//
//    OpenHashTab is distributed in the hope that it will be useful,
//    but WITHOUT ANY WARRANTY; without even the implied warranty of
//    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//    GNU General Public License for more details.
//
//    You should have received a copy of the GNU General Public License
//    along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// Engine tuning knobs and lifetime counters, exposed for benchmarks and tests.
namespace engine {
  enum class DeviceKind : uint8_t {
    Rotational,
    SolidState,
    Removable,
    Network,
    Unknown,
  };

  inline constexpr size_t k_device_kinds = 5;

  struct DeviceLimits {
    // Max concurrent open/list/read streams per device (at most one I/O in flight per stream).
    unsigned streams;
    bool listings_first;
  };

  struct Tuning {
    size_t block_size;
    // Global read-buffer cap across all sessions; backpressures reading when hashing lags.
    unsigned blocks;
    // Max buffered blocks per file.
    unsigned read_ahead;
    // Blocks up to this size run all algorithms serially on one worker to avoid dispatch overhead.
    size_t inline_size;
    // IOCP active thread limit (0 = processor count, capped internally).
    unsigned concurrency;
    // Extra workers allowed beyond concurrency to cover threads blocked in synchronous opens.
    unsigned spare_threads;
    // Bytes per device turn before yielding to another waiting session.
    uint64_t quantum;
    // Pause directory traversal above these pending-file / held-directory thresholds; resume at half.
    unsigned discovery_window;
    unsigned open_directories;
    // Indexed by DeviceKind.
    std::array<DeviceLimits, k_device_kinds> devices;
    // Test fault-injection bitmask: bit N causes the Nth worker spawn to fail.
    uint32_t failing_threads;
  };

  [[nodiscard]] Tuning DefaultTuning();

  // Applies to the next Engine instance; returns false if an engine is currently active.
  bool SetTuning(const Tuning& tuning);

  // Process-wide cumulative counters across all Engine lifetimes.
  struct Statistics {
    uint64_t opens;
    uint64_t queries;
    uint64_t reads;
    uint64_t bytes;
    // Queries and reads completed synchronously without posting to the IOCP.
    uint64_t immediate;
  };

  [[nodiscard]] Statistics GetStatistics();
} // namespace engine
