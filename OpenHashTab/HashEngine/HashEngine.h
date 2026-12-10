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

// Finds, reads and hashes files on threads of its own. There is one engine in a process, which is there from the
// first session to the last and has no threads while there is nothing to do. What it uses of the memory, of the
// processors and of each device is bounded for all sessions together, and shared out among them.
//
// Nothing of it runs on the thread of who uses it, and nothing of who uses it runs on its threads: paths are
// handed in, and what came of them is fetched as events.
namespace engine {
  namespace detail {
    struct SessionState;
  }

  // Of a path that was submitted, or of a file that was found below one. They are told apart within a session.
  using ItemId = uint64_t;

  // What is to be done with a path
  struct Request {
    // The files are hashed with these
    HashAlgorithm::Selection algorithms{};
    // The content of a file comes with its digests if it is no larger than this. Only for a file that is
    // submitted itself, and not for those of a directory.
    size_t content_limit{};
  };

  // The digests of a file by the algorithms that were asked for
  class Digests {
    // One bit for each HashAlgorithm::Id: of what the digests in the bytes are of, and of those that are handed out
    uint32_t _stored{};
    uint32_t _shown{};
    // The digests one after another, in the order of the algorithms
    std::shared_ptr<const uint8_t[]> _bytes;

  public:
    Digests() = default;

    Digests(uint32_t stored, uint32_t shown, std::shared_ptr<const uint8_t[]> bytes)
        : _stored(stored)
        , _shown(shown & stored)
        , _bytes(std::move(bytes)) {}

    // Empty for an algorithm that was not asked for
    [[nodiscard]] std::span<const uint8_t> operator[](size_t algorithm) const;
  };

  // A file is going to be hashed
  struct FileDiscovered {
    ItemId item{};
    // What was submitted that this is, or that this was found below
    ItemId origin{};
    // By the names that the file system has
    nt::Path path;
    uint64_t size{};
    // 0 if the file system has none. It is the same for all names of a file on a volume.
    uint64_t file_id{};
    // As a FILETIME
    int64_t creation_time{};
    ULONG attributes{};
  };

  // What was submitted is a directory, the files of which are discovered from now on
  struct DirectoryEntered {
    ItemId item{};
    // By the names that the file system has
    nt::Path path;
  };

  // More of a file is hashed, by all of the algorithms
  struct BytesHashed {
    ItemId item{};
    uint64_t bytes{};
  };

  // The last that is heard of a file that was discovered
  struct FileFinished {
    ItemId item{};
    // Why there are no digests, if there are none
    NTSTATUS status{};
    // What was hashed, which all of BytesHashed for the file add up to. It is not the size that the file was
    // discovered with if it was hashed in part only, or has another size by now.
    uint64_t bytes{};
    Digests digests;
    // If it was asked for and the file is small enough
    std::shared_ptr<const std::vector<uint8_t>> content;
  };

  // What was submitted could not be opened, or a directory below it could not be opened or listed. Whatever else
  // there is to it is not discovered.
  struct PathFailed {
    // What was submitted
    ItemId origin{};
    // By the names that the file system has, as far as it has them
    nt::Path path;
    NTSTATUS status{};
  };

  // Nothing is left to do, and nothing of the session is open or in flight. As more may be submitted at any time,
  // this can come more than once, and what was submitted since is not covered by it.
  struct SessionIdle {
    // How often something had been submitted by then
    uint64_t submissions{};
  };

  using Event = std::variant<FileDiscovered, DirectoryEntered, BytesHashed, FileFinished, PathFailed, SessionIdle>;

  // The side of the engine that it is used by. One who has paths to hash submits them at any time, is told when
  // there are events, and fetches them on a thread of its choosing.
  //
  // What is submitted is a file or a directory, which the engine finds out. Of a directory it goes through all that
  // is below, but not through the links in it: those stand for something elsewhere, which may as well be the
  // directory itself. A link that is submitted itself is followed.
  //
  // A file is read and hashed once in a session, however many paths lead to it. Each path still gets the events of
  // a file of its own.
  class Session {
    detail::SessionState* _state{};

  public:
    // Of no use until it is assigned to
    Session() = default;

    // The message is posted to the window when there are events to fetch
    Session(HWND window, UINT message, WPARAM wparam = 0, LPARAM lparam = 0);

    // The event is set when there are events to fetch. It is not needed for longer than this call takes.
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

    // The events about it name the item that this returns, as the origin of what was found
    ItemId Submit(const nt::Path& path, const Request& request);

    // Gives up on what was submitted, or on a file that was discovered. Each of its files that is not finished
    // then is so with STATUS_CANCELLED, and what was submitted itself fails with it unless all of it was
    // discovered already. Does not wait for any of that.
    void Cancel(ItemId item);

    // The same for all that was submitted so far
    void Cancel();

    // Fetches the events that are there, up to the limit and in the order they happened. Whether there are more is
    // returned, in which case being told about them is on its way already, as it is for those that come later.
    bool Drain(std::vector<Event>& events, size_t limit = 256);

    // Cancels everything and does not wait for it. No events are to be had after this, and nothing is told.
    void Close();
  };
} // namespace engine
