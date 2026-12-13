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
#include <HashAlgorithm.h>
#include <HashEngine.h>
#include <NtFile.h>

struct FileListOptions {
  // Load expected hashes from sidecar sumfiles (e.g. foo.bin.sha256).
  bool look_for_sumfiles{};
  // Include the sumfile itself when hashing its listed files.
  bool hash_sumfile_too{};
  // Use only the sumfile's algorithm instead of all enabled algorithms.
  bool sumfile_algorithm_only{};
};

// Collects files to hash from input paths or a single sumfile and tracks their results.
// Drives an async HashEngine session; call Process() when notified to drain events without blocking.
class FileList {
  // Standard-layout base so FromLparam can use CONTAINING_RECORD even in debug STL builds.
  struct LparamSlots {
    // Each slot stores its own index so &slot encodes both (File*, algorithm) as an LPARAM.
    uint8_t _lparam_idx[HashAlgorithm::k_count];
  };

public:
  struct ExpectedHash {
    std::vector<uint8_t> hash;
    // Algorithm index specified by the sumfile, or -1 if unspecified (matched by digest length).
    int algorithm{-1};
  };

  class File : LparamSlots {
    friend class FileList;

    nt::Path _path;
    std::wstring _name;
    std::vector<ExpectedHash> _expected_hashes;
    engine::Digests _digests;
    NTSTATUS _status{STATUS_PENDING};
    uint64_t _size{};
    int64_t _creation_time{};
    int _match_state{MatchState_None};

  public:
    File();
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    enum : int {
      MatchState_None = -1,
      MatchState_Mismatch = -2
    };

    LPARAM ToLparam(size_t hasher) const { return reinterpret_cast<LPARAM>(&_lparam_idx[hasher]); }

    static std::pair<const File*, size_t> FromLparam(LPARAM lparam) {
      const auto lp = reinterpret_cast<const uint8_t*>(lparam);
      return {static_cast<const File*>(CONTAINING_RECORD(lp - *lp, const LparamSlots, _lparam_idx)), *lp};
    }

    // Path relative to GetBase(), or full Win32 path if outside the base directory.
    const std::wstring& GetDisplayName() const { return _name; }

    DWORD GetError() const;

    uint64_t GetSize() const { return _size; }

    FILETIME GetCreationTime() const;

    // Empty if the file was not hashed with this algorithm.
    std::span<const uint8_t> GetHash(size_t algorithm) const { return _digests[algorithm]; }

    const std::vector<ExpectedHash>& GetExpectedHashes() const { return _expected_hashes; }

    // Matching algorithm index, or MatchState_None / MatchState_Mismatch.
    int GetMatchState() const { return _match_state; }
  };

private:
  struct Submitted {
    enum class Kind : uint8_t {
      Input,   // User-provided path
      Listed,  // File referenced by a sumfile
      Sumfile, // Sidecar sumfile for expected hashes
      Dropped, // Cancelled/ignored submission
    };

    Kind kind{};
    bool located{};
    std::vector<ExpectedHash> expected;
    // Target index in _files for Kind::Sumfile.
    size_t file{};
  };

  struct Found {
    size_t file;
    uint64_t size;
  };

  FileListOptions _options;
  HashAlgorithm::Selection _algorithms;
  engine::Session _session;
  std::vector<engine::Event> _events;

  std::unordered_map<engine::ItemId, Submitted> _submitted;
  uint64_t _submissions{};
  // In-flight discovered files keyed by engine ItemId.
  std::unordered_map<engine::ItemId, Found> _items;

  std::deque<File> _files;
  // Deduplicates files by canonical path.
  std::unordered_map<std::wstring, size_t> _by_path;

  // Uppercase path -> file index and deferred sidecar sumfiles for directory scans.
  std::unordered_map<std::wstring, size_t> _found;
  std::unordered_map<std::wstring, std::vector<nt::Path>> _sumfiles_of;

  // Single-input mode buffers the file until Finish checks whether it is a sumfile.
  bool _single{};
  engine::ItemId _single_item{};
  nt::Path _single_path;
  engine::FileDiscovered _single_discovered;

  // Resolved input paths used to compute _base.
  std::vector<nt::Path> _inputs;

  int _sumfile_type{-2};
  nt::Path _base;
  uint64_t _bytes_total{};
  uint64_t _bytes_hashed{};
  bool _cancelled{};
  bool _finished{};

  engine::ItemId Submit(const nt::Path& path, const engine::Request& request, Submitted submitted);
  size_t List(const nt::Path& path);
  void ListFailure(std::wstring name, NTSTATUS status, std::vector<ExpectedHash> expected);

  void OnDiscovered(engine::FileDiscovered& event);
  void OnHashed(const engine::BytesHashed& event);
  void OnFinished(engine::FileFinished& event);
  void OnFailed(engine::PathFailed& event);

  bool TakeAsSumfile(const engine::FileFinished& event);
  void LookForSumfiles(size_t index, const nt::Path& path, bool found_in_directory);
  void Finish();

public:
  FileList(
    std::span<const nt::Path> paths,
    const FileListOptions& options,
    const HashAlgorithm::Selection& algorithms,
    engine::Session session
  );

  // Drains pending engine events. Returns true once all work has finished.
  bool Process();

  // Cancels remaining files without waiting for them to finish.
  void Cancel();

  // Stops the session immediately and finalizes results with whatever completed.
  void Close();

  bool IsFinished() const { return _finished; }

  unsigned GetProgress(unsigned resolution) const;

  const std::deque<File>& GetFiles() const { return _files; }

  // Effective algorithm selection (may include extras required by a sumfile).
  const HashAlgorithm::Selection& GetAlgorithms() const { return _algorithms; }

  // -2: not a sumfile, -1: generic sumfile, >= 0: algorithm index from extension.
  int GetSumfileType() const { return _sumfile_type; }

  // Common parent directory of all inputs, or empty if they span multiple roots.
  const nt::Path& GetBase() const { return _base; }
};
