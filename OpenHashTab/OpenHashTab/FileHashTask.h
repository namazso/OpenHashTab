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

#include "FileList.h"

class Coordinator;

class FileHashTask {
  // Increasing this will make CPU use more efficient,
  // but also increase memory usage
  static constexpr size_t k_block_size = 2 << 20; // 2 MB

  // Increasing this will increase memory use and reduce
  // possibility of a slower disk clogging up the queue
  static constexpr size_t k_max_allocations = 512; // 1 GB

  static std::mutex s_pool_mutex;
  static size_t s_blocks_in_use;
  static std::queue<FileHashTask*> s_waiting_for_block;

  static uint8_t* BlockTryAllocate();
  static void BlockReset(uint8_t* p);
  static void BlockFree(uint8_t* p);

  static VOID NTAPI HashWorkCallback(
    _Inout_ PTP_CALLBACK_INSTANCE instance,
    _Inout_opt_ PVOID ctx,
    _Inout_ PTP_WORK work
  );

  static VOID WINAPI IoCallback(
    _Inout_ PTP_CALLBACK_INSTANCE instance,
    _Inout_opt_ PVOID ctx,
    _Inout_opt_ PVOID overlapped,
    _In_ ULONG result,
    _In_ ULONG_PTR bytes_transferred,
    _Inout_ PTP_IO io
  );

  static void ReleaseBlock(uint8_t* block);

  uint8_t* _block{nullptr};

  PTP_WORK _threadpool_hash_work = nullptr;

  PTP_IO _threadpool_io = nullptr;

  // Only those of the enabled algorithms are usable
  Hasher _hashers[HashAlgorithm::k_count];

  OVERLAPPED _overlapped{};

  using hash_results_t = std::array<std::vector<uint8_t>, HashAlgorithm::k_count>;

  hash_results_t _hash_results;

  std::atomic<HANDLE> _handle;

  Coordinator* _prop_page;

  std::wstring _name;

  std::list<FileList::ExpectedHash> _expected_hashes;

  uint64_t _file_size{};
  uint64_t _current_offset{};

  uint64_t _file_index;
  uint32_t _volume_serial;

  FILETIME _creation_time{};

  DWORD _error{ERROR_SUCCESS};

  std::atomic<unsigned> _hash_start_counter{0};
  std::atomic<unsigned> _hash_finish_counter{0};

  int _match_state{};
  std::atomic<bool> _cancelled{};

  uint8_t _lparam_idx[HashAlgorithm::k_count]{};

public:
  FileHashTask(const FileHashTask&) = delete;
  FileHashTask(FileHashTask&&) = delete;
  FileHashTask& operator=(const FileHashTask&) = delete;
  FileHashTask& operator=(FileHashTask&&) = delete;

  // Takes over the handle of the file
  FileHashTask(Coordinator* prop_page, FileList::File file);

  // You should only ever delete this object after Finish() was called or StartProcessing() was never called.
  // TODO: check this somehow
  ~FileHashTask();

  void StartProcessing();

private:
  // Enqueue the next block for reading
  // Returns the block if it ended up unused, for the caller to release
  uint8_t* ReadBlockAsync(uint8_t* block = nullptr);

  void OverlappedCompletionRoutine(ULONG error_code, ULONG_PTR bytes_transferred);

  void AddToHashQueue();

  void DoHashRound();

  void FinishedBlock();

  void CloseFile();

  // Do NOT use "this" after calling Finish(), as it might be deleted
  // This may be the last reference to Coordinator, which then deletes us in destructor.
  void Finish();

  size_t GetCurrentBlockSize() const {
    auto size = _file_size - _current_offset;
    if (size > k_block_size)
      size = k_block_size;
    return (size_t)size;
  }

public:
  LPARAM ToLparam(size_t hasher) const { return reinterpret_cast<LPARAM>(&_lparam_idx[hasher]); }

  static std::pair<FileHashTask*, size_t> FromLparam(LPARAM lparam) {
    const auto lp = reinterpret_cast<const uint8_t*>(lparam);
    return {CONTAINING_RECORD(lp - *lp, FileHashTask, _lparam_idx), *lp};
  }

  DWORD GetError() const { return _error; }

  uint64_t GetSize() const { return _file_size; }

  FILETIME GetCreationTime() const { return _creation_time; }

  const hash_results_t& GetHashResult() const { return _hash_results; }

  const std::wstring& GetDisplayName() const { return _name; }

  enum : int {
    MatchState_None = -1,
    MatchState_Mismatch = -2
  };

  int GetMatchState() const { return _match_state; }

  void SetCancelled();
};
