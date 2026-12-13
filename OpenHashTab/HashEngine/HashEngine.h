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
#include <Windows.h>

#include <HashAlgorithm.h>
#include <NtFile.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <variant>
#include <vector>

// Process-wide async file discovery and hashing engine. Lives from the first session to the last,
// spawns workers on demand, and bounds memory, CPU, and per-device I/O across all sessions.
// Callers submit paths and drain events on their own threads; no callbacks run on worker threads.
namespace engine {
  namespace detail {
    struct SessionState;
  }

  // Unique per session; identifies a submitted path or a discovered file.
  using ItemId = uint64_t;

  struct Request {
    HashAlgorithm::Selection algorithms{};
    // Attach raw file bytes to FileFinished for directly submitted files up to this size.
    size_t content_limit{};
  };

  class Digests {
    // Bitmasks indexed by HashAlgorithm::Id: algorithms stored in _bytes vs. visible to this caller.
    uint32_t _stored{};
    uint32_t _shown{};
    // Packed digests in HashAlgorithm::Id order.
    std::shared_ptr<const uint8_t[]> _bytes;

  public:
    Digests() = default;

    Digests(uint32_t stored, uint32_t shown, std::shared_ptr<const uint8_t[]> bytes)
        : _stored(stored)
        , _shown(shown & stored)
        , _bytes(std::move(bytes)) {}

    // Returns empty if the algorithm was not requested.
    [[nodiscard]] std::span<const uint8_t> operator[](size_t algorithm) const;
  };

  struct FileDiscovered {
    ItemId item{};
    // Submitted root ItemId (equals item for directly submitted files).
    ItemId origin{};
    // Canonical filesystem casing/names.
    nt::Path path;
    uint64_t size{};
    // Volume-unique file ID, or 0 if unsupported.
    uint64_t file_id{};
    // FILETIME ticks.
    int64_t creation_time{};
    ULONG attributes{};
  };

  struct DirectoryEntered {
    ItemId item{};
    nt::Path path;
  };

  struct BytesHashed {
    ItemId item{};
    uint64_t bytes{};
  };

  struct FileFinished {
    ItemId item{};
    NTSTATUS status{};
    // Total bytes hashed (matches the sum of BytesHashed; may differ from discovered size).
    uint64_t bytes{};
    Digests digests;
    std::shared_ptr<const std::vector<uint8_t>> content;
  };

  // Emitted when a submitted path or descendant directory cannot be opened or listed.
  struct PathFailed {
    ItemId origin{};
    nt::Path path;
    NTSTATUS status{};
  };

  // Emitted when all work completes; compare submissions with Submit() calls to ignore stale idles.
  struct SessionIdle {
    uint64_t submissions{};
  };

  using Event = std::variant<FileDiscovered, DirectoryEntered, BytesHashed, FileFinished, PathFailed, SessionIdle>;

  // Client handle to the engine. Follows directly submitted links, skips links during traversal,
  // and deduplicates reads/hashing per file identity while emitting separate events per path.
  class Session {
    detail::SessionState* _state{};

  public:
    Session() = default;

    // Posts message to window when events are ready to drain.
    Session(HWND window, UINT message, WPARAM wparam = 0, LPARAM lparam = 0);

    // Signals a duplicated copy of event on new events; caller may close event immediately.
    explicit Session(HANDLE event);

    Session(Session&& other) noexcept
        : _state(std::exchange(other._state, nullptr)) {}

    Session& operator=(Session&& other) noexcept {
      if (this != &other) {
        Close();
        _state = std::exchange(other._state, nullptr);
      }
      return *this;
    }

    ~Session() { Close(); }

    explicit operator bool() const { return _state != nullptr; }

    ItemId Submit(const nt::Path& path, const Request& request);

    // Non-blocking cancel of a submitted root or file (unfinished files end with STATUS_CANCELLED).
    void Cancel(ItemId item);

    void Cancel();

    // Drains up to limit events in order; returns true if more remain (re-signalling automatically).
    bool Drain(std::vector<Event>& events, size_t limit = 256);

    // Non-blocking cancel and detach; suppresses all further events and notifications.
    void Close();
  };
} // namespace engine
