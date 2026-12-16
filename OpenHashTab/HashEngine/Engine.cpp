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
#include <WindowsSupport.h>

#include "Internal.h"

#include <algorithm>
#include <new>

EXTERN_C IMAGE_DOS_HEADER __ImageBase;

using namespace engine;
using namespace engine::detail;

namespace {
  // Heap-allocated rather than static so process exit never tears down locks or lists
  // while terminated worker threads still hold them; lives from first session to last thread.
  constinit Lock s_lock;
  constinit Engine* s_engine = nullptr;

  // Defaults tuned on a 32-core machine with cached and uncached files on a non-seeking volume.
  constexpr Tuning k_default_tuning{
    // 256 KB-4 MB perform identically; 1 MB keeps syscall overhead low.
    .block_size = 1 << 20,
#ifdef _WIN64
    // Covers in-flight + read-ahead across devices (8 files: 6.2 GB/s at >=16 blocks vs 3.6 at 4).
    .blocks = 64,
#else
    // Conservative for 32-bit host processes (2 GB VA space); enough for 8 concurrent files.
    .blocks = 16,
#endif
    // Double-buffering overlaps hashing and reading (6.2 vs 5.5 GB/s; >2 gives no gain).
    .read_ahead = 2,
    // Hash small reads inline on one thread (8 KB files: 1000 MB/s inline vs 760 MB/s fanned out).
    .inline_size = 64 << 10,
    // 0 = CPU count (capped at k_max_concurrency); large files scale linearly, 8 KB peak at 16-32.
    .concurrency = 0,
    // Spare threads for blocking opens (matches network stream cap; ~3% cost on cached 8 KB files).
    .spare_threads = 4,
    // ~90% disk utilization on a ~150 MB/s HDD with 10 ms seeks (unmeasured).
    .quantum = 64ull << 20,
    .discovery_window = 4096,
    .open_directories = 64,
    // Listing-first has identical total time on 50k-file trees while reporting total work sooner.
    .devices = {{
      // Rotational: avoid concurrent seeks.
      {1, true},
      // SolidState: uncached small files scale 76->440 MB/s (1->16 streams); large saturate by 8.
      {16, true},
      // Removable: poor random seek behavior.
      {1, true},
      // Network: enough pipelining for RTT without overloading shared servers (unmeasured).
      {4, true},
      // Unknown: compromise between HDD seek penalty and SSD parallelism.
      {2, true},
    }},
    .failing_threads = 0,
  };

  constinit Tuning s_tuning = k_default_tuning;

  constinit Counters s_counters{};

  // Keep UI and host process responsive while hashing saturates CPU.
  constexpr LONG k_worker_priority = THREAD_PRIORITY_BELOW_NORMAL;

  // Upper bound on worker concurrency when running inside a host process.
  constexpr unsigned k_max_concurrency = 32;

  // Small batch size spreads completions across waiting workers.
  constexpr ULONG k_packets = 8;

  unsigned ProcessorCount() {
    SYSTEM_BASIC_INFORMATION basic{};
    if (!NT_SUCCESS(NtQuerySystemInformation(SystemBasicInformation, &basic, sizeof(basic), nullptr)))
      return 1;
    return std::max<unsigned>(static_cast<unsigned>(basic.NumberOfProcessors), 1);
  }

  Tuning Sanitized(Tuning tuning) {
    tuning.block_size = std::clamp<size_t>(tuning.block_size, 4096, 1 << 30);
    tuning.blocks = std::max(tuning.blocks, 1u);
    tuning.read_ahead = std::max(tuning.read_ahead, 1u);
    tuning.discovery_window = std::max(tuning.discovery_window, 2u);
    tuning.open_directories = std::max(tuning.open_directories, 1u);
    for (auto& limits : tuning.devices)
      limits.streams = std::max(limits.streams, 1u);
    return tuning;
  }
} // namespace

Tuning engine::DefaultTuning() {
  return k_default_tuning;
}

bool engine::SetTuning(const Tuning& tuning) {
  const Guard guard{s_lock};
  if (s_engine)
    return false;
  s_tuning = tuning;
  return true;
}

Statistics engine::GetStatistics() {
  return {s_counters.opens, s_counters.queries, s_counters.reads, s_counters.bytes, s_counters.immediate};
}

Counters& detail::Counts() {
  return s_counters;
}

Engine* Engine::Acquire(NTSTATUS& status) {
  const Guard guard{s_lock};
  if (!s_engine) {
    const auto tuning = Sanitized(s_tuning);
    const auto concurrency = tuning.concurrency ? tuning.concurrency : std::min(ProcessorCount(), k_max_concurrency);
    HANDLE port = nullptr;
    status = NtCreateIoCompletion(&port, IO_COMPLETION_ALL_ACCESS, nullptr, concurrency);
    if (!NT_SUCCESS(status))
      return nullptr;
    s_engine = new (std::nothrow) Engine{port, tuning, concurrency};
    if (!s_engine) {
      NtClose(port);
      status = STATUS_NO_MEMORY;
      return nullptr;
    }
  }
  ++s_engine->_references;
  status = STATUS_SUCCESS;
  return s_engine;
}

void Engine::Release() {
  {
    const Guard guard{s_lock};
    if (--_references != 0)
      return;
    s_engine = nullptr;
  }
  delete this;
}

Engine::Engine(HANDLE port, const Tuning& tuning, unsigned concurrency)
    : _failing(tuning.failing_threads)
    , tuning(tuning)
    , concurrency(concurrency)
    , max_threads(concurrency + tuning.spare_threads)
    , port(port) {
  pool.Configure(tuning.block_size, tuning.blocks);
}

Engine::~Engine() {
  // Clean up actors stranded when worker creation failed.
  while (const auto actor = steps.PopFront())
    actor->Drop();
  Pool::Free(pool.TakeUnused());
  NtClose(port);
}

Critical::Critical(Engine& engine)
    : engine(engine) {
  engine.lock.Acquire();
}

Critical::~Critical() {
  engine.Settle(*this);
  engine.lock.Release();

  unsigned lost = 0;
  for (; _wakes != 0; --_wakes)
    if (!NT_SUCCESS(NtSetIoCompletion(engine.port, nullptr, nullptr, STATUS_SUCCESS, 0)))
      ++lost;
  for (const auto& session : _tell)
    session->Tell();
  for (const auto& session : _rest)
    session->resolver.Rest();

  auto stranded = false;
  if (_spawn && !engine.Spawn()) {
    engine.lock.Acquire();
    stranded = --engine.threads == 0 && engine.outstanding != 0;
    engine.lock.Release();
  }
  if (lost != 0) {
    // Let the next Settle() repost any wake packets that failed.
    engine.lock.Acquire();
    engine.wakes -= lost;
    engine.lock.Release();
  }
  if (stranded)
    engine.Abandon(STATUS_NO_MEMORY);
}

void Critical::Tell(SessionState* session) {
  if (_tell.empty() || _tell.back().Get() != session)
    _tell.emplace_back(session);
}

void Critical::Rest(SessionState* session) {
  _rest.emplace_back(session);
}

void Critical::Keep(Ref<SessionState> session) {
  _keep.push_back(std::move(session));
}

void Engine::Settle(Critical& critical) {
  // Wake sleepers for runnable work up to concurrency, plus 1 spare for IOCP to admit if a worker
  // blocks in synchronous I/O. When completely idle, wake all sleepers so they exit.
  const auto idle = outstanding == 0 && ready == 0;
  const auto awake = threads - sleepers;
  const auto room = awake < concurrency ? concurrency - awake : 1;
  const auto wanted = idle ? sleepers : static_cast<unsigned>(std::min<size_t>({sleepers, ready, room}));
  for (; wakes < wanted; ++wakes)
    ++critical._wakes;

  if (ready != 0 && sleepers == 0 && threads < max_threads && !critical._spawn) {
    ++threads;
    critical._spawn = true;
  }
}

bool Engine::Spawn() {
  // Pin our DLL until the worker exits so Explorer can safely unload the shell extension.
  // Needs CreateThread + FreeLibraryAndExitThread (no safe ntdll equivalent; workers call PostMessageW).
  LdrAddRefDll(0, &__ImageBase);
  auto fails = false;
  {
    const Guard guard{s_lock};
    ++_references;
    fails = (_failing & 1) != 0;
    _failing >>= 1;
  }
  if (const auto thread = fails ? nullptr : CreateThread(nullptr, 0, &ThreadMain, this, 0, nullptr)) {
    NtClose(thread);
    return true;
  }
  {
    // Safe: caller still holds a reference.
    const Guard guard{s_lock};
    --_references;
  }
  LdrUnloadDll(&__ImageBase);
  return false;
}

DWORD WINAPI Engine::ThreadMain(void* parameter) {
  const auto engine = static_cast<Engine*>(parameter);
  auto priority = k_worker_priority;
  NtSetInformationThread(NtCurrentThread(), ThreadBasePriority, &priority, sizeof(priority));
  engine->Run();
  engine->Release();
  FreeLibraryAndExitThread(reinterpret_cast<HMODULE>(&__ImageBase), 0);
}

void Engine::Run() {
  FILE_IO_COMPLETION_INFORMATION packets[k_packets];
  Work work;
  // True if the last IOCP dequeue returned packets (port-admitted thread).
  auto admitted = false;
  for (;;) {
    auto wait = false;
    auto leave = false;
    Block* unused = nullptr;
    {
      Critical critical{*this};
      Done(critical, work);
      // Stay within concurrency unless IOCP admitted us to replace a blocked worker.
      if (!work && ready != 0 && (admitted || threads - sleepers <= concurrency))
        Take(critical, work);
      if (work) {
        // Non-blocking poll below harvests completions before running work.
      } else if (outstanding == 0 && ready == 0) {
        leave = true;
        if (--threads == 0)
          unused = pool.TakeUnused();
      } else {
        wait = true;
        ++sleepers;
      }
    }
    if (leave) {
      Pool::Free(unused);
      return;
    }

    ULONG count = 0;
    LARGE_INTEGER no_time{};
    if (NtRemoveIoCompletionEx(port, packets, k_packets, &count, wait ? nullptr : &no_time, FALSE) != STATUS_SUCCESS)
      count = 0;
    admitted = count != 0;

    unsigned woken = 0;
    for (const auto& packet : std::span{packets, count})
      woken += !packet.KeyContext;
    if (wait) {
      const Guard guard{lock};
      --sleepers;
      wakes -= woken;
    } else if (woken != 0) {
      // Re-post stolen wake packets so IOCP can admit a spare if our work blocks.
      Critical critical{*this};
      wakes -= woken;
    }

    for (const auto& packet : std::span{packets, count}) {
      if (!packet.KeyContext)
        continue;
      const auto stream = static_cast<Stream*>(packet.ApcContext);
      stream->Completed(*this, packet.IoStatusBlock.Status, packet.IoStatusBlock.Information);
      // Release the in-flight reference acquired before issuing the async I/O.
      stream->Drop();
    }

    if (work.actor)
      work.actor->Perform(*this);
    else if (work.file)
      File::Hash(work);
  }
}

// Commit completed work; keep stepping the same actor if it has another immediate step.
void Engine::Done(Critical& critical, Work& work) {
  if (const auto actor = work.actor.Get()) {
    actor->Commit(critical);
    if (actor->Plan(critical))
      return;
    actor->stepping = false;
    if (std::exchange(actor->poked, false))
      Schedule(critical, actor);
    work.actor = {};
  } else if (work.file) {
    work.file->Hashed(critical, work);
    work.file = {};
    work.count = 0;
  }
}

void Engine::Take(Critical& critical, Work& work) {
  // Prioritize I/O actor steps over CPU hashing to keep devices fed.
  while (const auto actor = steps.PopFront()) {
    --ready;
    actor->scheduled = false;
    Ref<Actor> keep{actor};
    // Transfer list reference into keep.
    actor->Drop();
    actor->stepping = true;
    if (actor->Plan(critical)) {
      work.actor = std::move(keep);
      return;
    }
    actor->stepping = false;
    if (std::exchange(actor->poked, false))
      Schedule(critical, actor);
  }

  if (const auto session = hashing.Front()) {
    // Round-robin hashing across sessions.
    hashing.Remove(session);
    session->hashable.Front()->Take(critical, work);
    if (!session->hashable.IsEmpty())
      hashing.PushBack(session);
  }
}

void Engine::Schedule(Critical&, Actor* actor) {
  if (actor->stepping) {
    actor->poked = true;
    return;
  }
  if (actor->scheduled)
    return;
  actor->scheduled = true;
  actor->Retain();
  steps.PushBack(actor);
  ++ready;
}

void Engine::Abandon(NTSTATUS why) {
  Critical critical{*this};
  // Another thread spawned a worker in the meantime.
  if (threads != 0)
    return;

  // With zero workers running, no root can have open handles or in-flight I/O.
  for (auto session = sessions.Front(); session; session = sessions.After(session)) {
    std::vector<Ref<Root>> roots;
    for (const auto& [id, root] : session->roots)
      roots.push_back(root);
    for (const auto& root : roots)
      root->Abandon(critical, why);
  }

  // Clear queued steps so Settle() won't try spawning again.
  while (const auto actor = steps.PopFront()) {
    --ready;
    actor->scheduled = false;
    actor->Drop();
  }
}

Block* Pool::Take(Critical&, File* file, NTSTATUS& status) {
  status = STATUS_SUCCESS;
  if (const auto block = _free) {
    _free = block->next;
    block->next = nullptr;
    return block;
  }

  if (_allocated < _limit) {
    const auto block = new (std::nothrow) Block;
    PVOID base = nullptr;
    SIZE_T size = _block_size;
    if (block && NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), &base, 0, &size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) {
      block->data = static_cast<std::byte*>(base);
      ++_allocated;
      return block;
    }
    delete block;
    // Fail immediately if we couldn't allocate even a single block.
    if (_allocated == 0) {
      status = STATUS_NO_MEMORY;
      return nullptr;
    }
  }

  _waiting.PushBack(file);
  return nullptr;
}

void Pool::Give(Critical& critical, Block* block) {
  block->size = 0;
  block->pending = 0;
  block->next = nullptr;
  if (const auto file = _waiting.PopFront()) {
    file->granted = block;
    critical.engine.Schedule(critical, file);
    return;
  }
  block->next = _free;
  _free = block;
}

void Pool::Forget(File* file) {
  if (static_cast<Node<PoolTag>*>(file)->IsLinked())
    _waiting.Remove(file);
}

Block* Pool::TakeUnused() {
  for (auto block = _free; block; block = block->next)
    --_allocated;
  return std::exchange(_free, nullptr);
}

void Pool::Free(Block* blocks) {
  while (blocks) {
    const auto block = blocks;
    blocks = block->next;
    PVOID base = block->data;
    SIZE_T size = 0;
    NtFreeVirtualMemory(NtCurrentProcess(), &base, &size, MEM_RELEASE);
    delete block;
  }
}
