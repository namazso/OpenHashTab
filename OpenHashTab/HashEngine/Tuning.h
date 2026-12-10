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

// The numbers that the engine goes by, and counts of what it did. They are here for the benchmark to measure with
// and for the tests to get to what takes a device or an amount of data that there is none of at hand. Nothing
// else has a use for them.
namespace engine {
  // What a device is taken for, by what it says about itself
  enum class DeviceKind : uint8_t {
    // Has to seek, as a hard disk does
    Rotational,
    // Says that it does not have to
    SolidState,
    // Has media that can be taken out, like a card reader or an optical drive
    Removable,
    // Is on another machine
    Network,
    // Does not say, as most that are virtual
    Unknown,
  };

  inline constexpr size_t k_device_kinds = 5;

  struct DeviceLimits {
    // How many files and directories are worked on at once. Each of them has one open, directory query or read in
    // flight at most, so no more of those are in flight on the device either.
    unsigned streams;
    // Whether what a session has to list goes before what it has to read
    bool listings_first;
  };

  struct Tuning {
    // A file is read in blocks of this size
    size_t block_size;
    // No more blocks than this are there for all files of all sessions, which is what stops reading while the
    // hashing does not keep up
    unsigned blocks;
    // How many blocks of a file may be read and not hashed yet
    unsigned read_ahead;
    // Up to this size, what was read at once is hashed by all algorithms one after another by one thread, as
    // getting more threads to it takes longer than the hashing
    size_t inline_size;
    // How many threads run at once, 0 for one on each processor
    unsigned concurrency;
    // How many threads there are beyond that, to run while others wait for a file to open
    unsigned spare_threads;
    // After reading this much on a device, a file or a directory lets the other sessions on it have their turn
    uint64_t quantum;
    // What was submitted is not listed any further while this many of the files found below it wait to be
    // opened, or while this many directories are kept open for such files alone. Listing goes on at half of that.
    unsigned discovery_window;
    unsigned open_directories;
    // By DeviceKind
    std::array<DeviceLimits, k_device_kinds> devices;
    // For the tests: of the threads that the engine goes about making, the first is not made if the lowest bit
    // of this is set, the second if the next one is, and so on. That is as it is without memory for them.
    uint32_t failing_threads;
  };

  // What the engine goes by unless it is told otherwise
  [[nodiscard]] Tuning DefaultTuning();

  // What the next engine goes by. Not while there is one, as there is while there are sessions or threads of it:
  // then nothing is set, and false is returned.
  bool SetTuning(const Tuning& tuning);

  // What was done in the process so far, by all engines there were
  struct Statistics {
    // Files and directories that were opened, or tried to be
    uint64_t opens;
    // Queries of directories
    uint64_t queries;
    uint64_t reads;
    // What the reads got
    uint64_t bytes;
    // Queries and reads that were over by the time the call returned, which the port did not tell of
    uint64_t immediate;
  };

  [[nodiscard]] Statistics GetStatistics();
} // namespace engine
