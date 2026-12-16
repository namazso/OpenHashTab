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
#include "Verify.h"

#include <HashAlgorithm.h>
#include <HashEngine.h>
#include <NtFile.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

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
public:
  struct File {
    // Path relative to GetBase(), or full Win32 path if outside the base directory.
    std::wstring name;
    // Empty if unresolved.
    nt::Path path;
    // ERROR_SUCCESS if hashed.
    DWORD error{};
    uint64_t size{};
    FILETIME creation_time{};
    // Empty spans for algorithms not hashed.
    engine::Digests digests;
    std::vector<ExpectedHash> expected;
    // Empty if the file failed to hash.
    Verification verification;
  };

  struct Sumfile {
    // Set if the extension identifies a specific algorithm (e.g. .sha256, not .sums).
    std::optional<HashAlgorithm::Id> algorithm;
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
    // Target index in _entries for Kind::Sumfile.
    size_t file{};
    // Algorithm from the file extension for Kind::Sumfile.
    std::optional<HashAlgorithm::Id> algorithm;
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

  // In-progress file state; finalized into _files by Finish().
  struct Entry {
    File file;
    // Empty if path resolution failed (name is already set).
    nt::Path path;
    NTSTATUS status{STATUS_PENDING};
  };

  std::vector<Entry> _entries;
  // Deduplicates files by canonical path.
  std::unordered_map<std::wstring, size_t> _by_path;
  // Finalized results, populated by Finish().
  std::vector<File> _files;

  // Uppercase path -> file index and deferred sidecar sumfiles for directory scans.
  std::unordered_map<std::wstring, size_t> _found;
  std::unordered_map<std::wstring, std::vector<nt::Path>> _sumfiles_of;

  // Buffers a single input until we know if it's a sumfile.
  struct Single {
    engine::ItemId item{};
    engine::FileDiscovered discovered;
  };

  std::optional<Single> _single;

  // Resolved input paths used to compute _base.
  std::vector<nt::Path> _inputs;

  std::optional<Sumfile> _sumfile;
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

  bool TakeAsSumfile(const nt::Path& path, std::span<const uint8_t> content);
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

  // Empty until finished.
  const std::vector<File>& GetFiles() const { return _files; }

  // Effective algorithm selection (may include extras required by a sumfile).
  const HashAlgorithm::Selection& GetAlgorithms() const { return _algorithms; }

  // Set if the sole input was parsed as a sumfile.
  const std::optional<Sumfile>& GetSumfile() const { return _sumfile; }

  // Common parent directory of all inputs, or empty if they span multiple roots.
  const nt::Path& GetBase() const { return _base; }
};
