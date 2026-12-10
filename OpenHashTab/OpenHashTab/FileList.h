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
  // Take what the sumfiles next to a file have for it as its expected hashes
  bool look_for_sumfiles{};

  // List a sumfile as well as the files that it lists
  bool hash_sumfile_too{};

  // Hash what a sumfile lists with nothing but what the sumfile is of
  bool sumfile_algorithm_only{};
};

// The files to hash for the paths that were asked for, and what came of hashing them: the files among the paths and
// all that is in the directories among them, or the files that it lists if it is a single sumfile.
//
// Finding, reading and hashing them is done by the engine, which this hands the paths to. What it has to tell is
// taken note of by Process, to be called when the session says that there is something. Nothing here waits.
class FileList {
public:
  struct ExpectedHash {
    std::vector<uint8_t> hash;

    // Index of the algorithm that the sumfile says the hash is of. If it is -1 the sumfile does not say, and we'll
    // try to figure out which algorithm the hash belongs to.
    int algorithm{-1};
  };

  class File {
    friend class FileList;

    // What the items of a list view have of a file and one of its algorithms: where the index of the algorithm
    // is in here. It tells both, as that is at as many bytes from the start as the index says.
    uint8_t _lparam_idx[HashAlgorithm::k_count];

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
      return {CONTAINING_RECORD(lp - *lp, const File, _lparam_idx), *lp};
    }

    // What the file is shown as: its path relative to the base of the list, or its Win32 path if it is not below
    // that
    const std::wstring& GetDisplayName() const { return _name; }

    // Why there are no hashes, if there are none
    DWORD GetError() const;

    uint64_t GetSize() const { return _size; }

    FILETIME GetCreationTime() const;

    // Empty for an algorithm that the file was not hashed with
    std::span<const uint8_t> GetHash(size_t algorithm) const { return _digests[algorithm]; }

    const std::vector<ExpectedHash>& GetExpectedHashes() const { return _expected_hashes; }

    // Index of the algorithm whose hash is one of those expected, or one of the states above
    int GetMatchState() const { return _match_state; }
  };

private:
  // What was handed to the engine
  struct Submitted {
    enum class Kind : uint8_t {
      // A path that was asked for
      Input,
      // A file that the sumfile lists
      Listed,
      // A sumfile that may have the hashes of a file
      Sumfile,
      // Nothing that comes of it is of any concern anymore
      Dropped,
    };

    Kind kind{};
    // Whether the engine told what the path is of
    bool located{};
    // Of what the sumfile lists: what it has for it
    std::vector<ExpectedHash> expected;
    // Of a sumfile: the index of what is listed for the file that it is of
    size_t file{};
  };

  // A file that the engine found
  struct Found {
    // The index of what is listed for it
    size_t file;
    // The size that it was found with
    uint64_t size;
  };

  FileListOptions _options;
  HashAlgorithm::Selection _algorithms;
  engine::Session _session;
  std::vector<engine::Event> _events;

  // What was handed to the engine, by what the engine calls it
  std::unordered_map<engine::ItemId, Submitted> _submitted;
  uint64_t _submissions{};
  // The files that the engine found and is not through with, by what it calls them. Those that nothing is listed
  // for are of no concern.
  std::unordered_map<engine::ItemId, Found> _items;

  std::deque<File> _files;
  // What is listed, by its path, as a file is listed once however often it comes up
  std::unordered_map<std::wstring, size_t> _by_path;

  // For telling which file a sumfile in a directory is of: the files that were found in directories by their
  // paths in upper case, and the sumfiles that were found before the file they may be of
  std::unordered_map<std::wstring, size_t> _found;
  std::unordered_map<std::wstring, std::vector<nt::Path>> _sumfiles_of;

  // A single path is looked at for being a sumfile before anything is listed for it
  bool _single{};
  engine::ItemId _single_item{};
  nt::Path _single_path;
  engine::FileDiscovered _single_discovered;

  // Of the paths that were asked for, by the names that the file system has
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
  // The session is what tells that there is something for Process to take note of
  FileList(
    const std::list<nt::Path>& paths,
    const FileListOptions& options,
    const HashAlgorithm::Selection& algorithms,
    engine::Session session
  );

  // Takes note of what the engine has to tell. Whether everything is finished is returned, which is when the
  // files are as they stay.
  bool Process();

  // Gives up on what is not hashed yet, which is then finished as cancelled. Does not wait for that.
  void Cancel();

  // No more is to come. What there is by then stays as it is.
  void Close();

  bool IsFinished() const { return _finished; }

  // How much of what was found so far is hashed, of the resolution
  unsigned GetProgress(unsigned resolution) const;

  const std::deque<File>& GetFiles() const { return _files; }

  // What the files are hashed with, which is more than was asked for if a sumfile is of something else
  const HashAlgorithm::Selection& GetAlgorithms() const { return _algorithms; }

  // -2: not sumfile
  // -1: unknown sumfile
  // 0+: a sumfile belonging to the algorithm given
  int GetSumfileType() const { return _sumfile_type; }

  // The directory that all of the files are in. Empty if there is none, as for files of more than one drive.
  const nt::Path& GetBase() const { return _base; }
};
