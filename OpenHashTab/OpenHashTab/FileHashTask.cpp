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
#include "FileHashTask.h"

#include "Coordinator.h"
#include "utl.h"

std::mutex FileHashTask::s_pool_mutex;
size_t FileHashTask::s_blocks_in_use;
std::queue<FileHashTask*> FileHashTask::s_waiting_for_block;

uint8_t* FileHashTask::BlockTryAllocate() {
  if (s_blocks_in_use == k_max_allocations)
    return nullptr;

  const auto p = VirtualAlloc(
    nullptr,
    k_block_size,
    MEM_RESERVE | MEM_COMMIT,
    PAGE_READWRITE
  );

  if (p)
    ++s_blocks_in_use;

  return static_cast<uint8_t*>(p);
}

void FileHashTask::BlockReset(uint8_t* p) {
  VirtualAlloc(
    p,
    k_block_size,
    MEM_RESET,
    PAGE_READWRITE
  );
  // We don't care about errors
}

void FileHashTask::BlockFree(uint8_t* p) {
  const auto ret = VirtualFree(p, 0, MEM_RELEASE);
  (void)ret;
  assert(ret);
  --s_blocks_in_use;
}

VOID NTAPI FileHashTask::HashWorkCallback(
  _Inout_ PTP_CALLBACK_INSTANCE instance,
  _Inout_opt_ PVOID ctx,
  _Inout_ PTP_WORK work
) {
  UNREFERENCED_PARAMETER(instance);
  UNREFERENCED_PARAMETER(work);
  static_cast<FileHashTask*>(ctx)->DoHashRound();
}

VOID WINAPI FileHashTask::IoCallback(
  _Inout_ PTP_CALLBACK_INSTANCE instance,
  _Inout_opt_ PVOID ctx,
  _Inout_opt_ PVOID overlapped,
  _In_ ULONG result,
  _In_ ULONG_PTR bytes_transferred,
  _Inout_ PTP_IO io
) {
  UNREFERENCED_PARAMETER(instance);
  UNREFERENCED_PARAMETER(overlapped);
  UNREFERENCED_PARAMETER(io);
  static_cast<FileHashTask*>(ctx)->OverlappedCompletionRoutine(result, bytes_transferred);
}

void FileHashTask::ReleaseBlock(uint8_t* block) {
  while (block) {
    FileHashTask* waiting_for_block;
    {
      std::lock_guard guard{s_pool_mutex};
      if (s_waiting_for_block.empty()) {
        BlockFree(block);
        return;
      }
      waiting_for_block = s_waiting_for_block.front();
      s_waiting_for_block.pop();
    }
    block = waiting_for_block->ReadBlockAsync(block);
  }
}

FileHashTask::FileHashTask(Coordinator* prop_page, const std::wstring& path, ProcessedFileList::FileInfo file_info)
    : _hash_contexts{}
    , _prop_page{prop_page}
    , _file_info{std::move(file_info)} {
  // Instead of exception, set _error because a failed file is still a finished
  // file task. Finish mechanism will trigger on first block read

  for (auto i = 0u; i < LegacyHashAlgorithm::k_count; ++i) {
    _lparam_idx[i] = static_cast<uint8_t>(i);
    if (_prop_page->enabled_algorithms[i]) {
      _hash_contexts[i] = LegacyHashAlgorithm::Algorithms()[i].MakeContext();
      if (!_hash_contexts[i].IsInitialized())
        _error = ERROR_NOT_ENOUGH_MEMORY;
    }
  }

  _handle = utl::OpenForRead(path, true);

  if (_handle == INVALID_HANDLE_VALUE) {
    _error = GetLastError();
    return;
  }

  BY_HANDLE_FILE_INFORMATION fi;
  if (!GetFileInformationByHandle(_handle, &fi)) {
    _error = GetLastError();
    return;
  }

  _file_size = static_cast<uint64_t>(fi.nFileSizeHigh) << 32 | fi.nFileSizeLow;
  _file_index = static_cast<uint64_t>(fi.nFileIndexHigh) << 32 | fi.nFileIndexLow;
  _creation_time = fi.ftCreationTime;

  // TODO: use this in queue so a lot of files from a slower device can't slow down another faster device
  _volume_serial = fi.dwVolumeSerialNumber;

  _threadpool_hash_work = CreateThreadpoolWork(
    HashWorkCallback,
    this,
    utl::GetCallbackEnvironment()
  );

  if (!_threadpool_hash_work) {
    _error = GetLastError();
    return;
  }

  _threadpool_io = CreateThreadpoolIo(
    _handle,
    IoCallback,
    this,
    utl::GetCallbackEnvironment()
  );

  if (!_threadpool_io) {
    _error = GetLastError();
    return;
  }
}

void FileHashTask::SetCancelled() {
  _cancelled = true;
  CancelIoEx(_handle, &_overlapped);
}

FileHashTask::~FileHashTask() {
  assert(_block == nullptr);

  CloseFile();
  if (_threadpool_hash_work)
    CloseThreadpoolWork(_threadpool_hash_work);
}

void FileHashTask::StartProcessing() {
  _prop_page->Reference();
  ReleaseBlock(ReadBlockAsync());
}

uint8_t* FileHashTask::ReadBlockAsync(uint8_t* block) {
  if (_cancelled && _error == ERROR_SUCCESS)
    _error = ERROR_CANCELLED;

  if (_error != ERROR_SUCCESS) {
    Finish();
    return block;
  }

  // Set up OVERLAPPED fields for either reading or enqueueing for read
  _overlapped.Internal = 0;     // reserved
  _overlapped.InternalHigh = 0; // reserved
  _overlapped.Offset = static_cast<DWORD>(_current_offset);
  _overlapped.OffsetHigh = static_cast<DWORD>(_current_offset >> 32);
  //_overlapped.hEvent = this; // for caller use

  if (!block) {
    std::lock_guard guard{s_pool_mutex};
    block = BlockTryAllocate();
    if (!block && s_blocks_in_use != 0) {
      s_waiting_for_block.push(this);
      return nullptr;
    }
  }

  if (!block) {
    _error = ERROR_NOT_ENOUGH_MEMORY;
    Finish();
    return nullptr;
  }

  const auto read_size = static_cast<DWORD>(GetCurrentBlockSize());

  StartThreadpoolIo(_threadpool_io);

  _block = block;

  const auto ret = ReadFile(
    _handle,
    block,
    read_size,
    nullptr,
    &_overlapped
  );

  const auto error = GetLastError();

  if (ret || error == ERROR_IO_PENDING) // succeeded
    return nullptr;

  _block = nullptr;

  CancelThreadpoolIo(_threadpool_io);

  // If we got some unknown error don't reschedule, fail instead
  if (error != ERROR_INVALID_USER_BUFFER && error != ERROR_NOT_ENOUGH_MEMORY) {
    assert(error != ERROR_SUCCESS);
    _error = error;
    Finish();
    return block;
  }

  // If we just ran out of memory or outstanding async ios, requeue
  {
    std::lock_guard guard{s_pool_mutex};
    if (s_blocks_in_use != 1) {
      BlockFree(block);
      s_waiting_for_block.push(this);
      return nullptr;
    }
  }

  _error = ERROR_NOT_ENOUGH_MEMORY;
  Finish();
  return block;
}

void FileHashTask::OverlappedCompletionRoutine(ULONG error_code, ULONG_PTR bytes_transferred) {
  if (_cancelled)
    error_code = ERROR_CANCELLED;
  else if (error_code == ERROR_SUCCESS && bytes_transferred != GetCurrentBlockSize())
    error_code = ERROR_HANDLE_EOF;

  if (error_code != ERROR_SUCCESS) {
    _error = error_code;
    const auto block = _block;
    _block = nullptr;
    BlockReset(block);
    Finish();
    ReleaseBlock(block);
  } else {
    AddToHashQueue();
  }
}

void FileHashTask::AddToHashQueue() {
  assert(_block);

  _hash_start_counter.store(LegacyHashAlgorithm::k_count, std::memory_order_relaxed);
  _hash_finish_counter.store(LegacyHashAlgorithm::k_count, std::memory_order_relaxed);

  for (auto i = 0u; i < LegacyHashAlgorithm::k_count; ++i)
    SubmitThreadpoolWork(_threadpool_hash_work);
}

void FileHashTask::DoHashRound() {
  const auto ctx_index = --_hash_start_counter;
  auto& ctx = _hash_contexts[ctx_index];
  const auto block_size = GetCurrentBlockSize();
  if (ctx.IsInitialized() && !_cancelled)
    ctx.Update(_block, block_size);
  const auto locks_on_this = --_hash_finish_counter;
  if (locks_on_this == 0)
    FinishedBlock();
}

void FileHashTask::FinishedBlock() {
  const auto block_size = GetCurrentBlockSize();
  _prop_page->FileProgressCallback(block_size);
  _current_offset += block_size;
  auto reuse_block = _block;
  _block = nullptr;
  BlockReset(reuse_block);

  if (GetCurrentBlockSize() > 0 && !_cancelled) {
    reuse_block = ReadBlockAsync(reuse_block);
  } else {
    if (_cancelled)
      _error = ERROR_CANCELLED;
    Finish();
  }

  ReleaseBlock(reuse_block);
}

void FileHashTask::CloseFile() {
  if (const auto handle = _handle.exchange(INVALID_HANDLE_VALUE); handle != INVALID_HANDLE_VALUE)
    CloseHandle(handle);
  if (_threadpool_io) {
    CloseThreadpoolIo(_threadpool_io);
    _threadpool_io = nullptr;
  }
}

void FileHashTask::Finish() {
  CloseFile();

  if (!_error) {
    _match_state = MatchState_None;

    for (auto i = 0u; i < LegacyHashAlgorithm::k_count; ++i) {
      auto& it_result = _hash_results[i];
      auto& it_ctx = _hash_contexts[i];
      if (it_ctx.IsInitialized()) {
        it_result.resize(it_ctx.GetOutputSize());
        it_ctx.Finish(it_result.data());
      }

      // TODO: O(n^2) BABY HERE WE GO
      for (const auto& expected : _file_info.expected_hashes) {
        if (expected.algorithm >= 0 && expected.algorithm != static_cast<int>(i))
          continue;
        if (it_result.size() != expected.hash.size())
          continue;
        if (it_result != expected.hash) {
          if (_match_state == MatchState_None)
            _match_state = MatchState_Mismatch;
          continue;
        }
        // secure algorithms trump insecure ones
        if (_match_state == MatchState_None || _match_state == MatchState_Mismatch || !LegacyHashAlgorithm::Algorithms()[_match_state].IsSecure())
          _match_state = (int)i; // TODO: store all matches somehow
      }
    }
  }

  _prop_page->FileCompletionCallback(this);
  _prop_page->Dereference();
}
