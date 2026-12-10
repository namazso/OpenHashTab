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
#include "Internal.h"

#include <algorithm>
#include <new>

EXTERN_C IMAGE_DOS_HEADER __ImageBase;

using namespace engine;
using namespace engine::detail;

namespace {
  // The engine is not a static object: one would be destroyed when the process exits, by which time its threads
  // were killed wherever they were, with locks held and lists half linked. So it is allocated, there from the
  // first session until the last one and the last thread are gone, and these have nothing to destroy.
  constinit Lock s_lock;
  constinit Engine* s_engine = nullptr;

  // These are what was measured to be best with the benchmark, on 32 processors and a volume that neither has to
  // seek nor says so, with files that the system had in its cache and with files that it did not. Where a number
  // is of a kind of device that there was none of to measure, that is said.
  constexpr Tuning k_default_tuning{
    // From 256 KB to 4 MB it makes no difference. Less takes more calls for the same.
    .block_size = 1 << 20,
#ifdef _WIN64
    // What the devices of two kinds have in flight and read ahead at once. With less than one of them has, it
    // is held up: 8 files at once got through 6.2 GB/s with 16 blocks or more, and through 3.6 GB/s with 4.
    .blocks = 64,
#else
    // Where there are 2 GB for all of the process that this is a guest of. Enough for 8 files at once.
    .blocks = 16,
#endif
    // One block is hashed while the next one is read. Without that it was 5.5 GB/s instead of 6.2, and with
    // more it is no more.
    .read_ahead = 2,
    // Files of 8 KB got through at 1000 MB/s with all algorithms on one thread, and at 760 MB/s with a thread
    // for each. It makes no difference for blocks of 1 MB, which there are enough other threads for.
    .inline_size = 64 << 10,
    // One for each processor: large files hash as fast as there are threads for it, all the way up. Files of
    // 8 KB are through fastest with 16, at 1250 MB/s, and at 1000 MB/s with 8 or with 32. Either is more than a
    // device delivers that does not have them cached.
    .concurrency = 0,
    // As many as a device on the network has in flight, so that a server that does not answer takes none of the
    // threads that run. No open took long enough here for them to show: files that were not cached took the same
    // time with 0, 4, 8 and 16. Having them costs 3 % with cached files of 8 KB, as the port lets one go for a
    // thread that only waits for a lock as well.
    .spare_threads = 4,
    // At some 150 MB/s and 10 ms for getting from one file to another, a hard disk still reads for nine tenths
    // of the time when it is shared like this. Not measured, for want of one.
    .quantum = 64ull << 20,
    .discovery_window = 4096,
    .open_directories = 64,
    // Listing first or reading first got through a tree of 50000 files in the same time, cached or not. So what
    // decides is that listing first tells how much there is to hash sooner.
    .devices = {{
      // Rotational: more than one at a time is seeking back and forth
      {1, true},
      // SolidState: what was not cached got through at 76, 137, 256, 368, 440 and 484 MB/s with 1, 2, 4, 8, 16
      // and 32 small files at once, and large files as fast as they hash from 8 on
      {16, true},
      // Removable: cards and discs are no better at seeking than hard disks
      {1, true},
      // Network: not measured, for want of a server. A few at once are what waiting for answers takes, without
      // being much to a server that others use as well.
      {4, true},
      // Unknown: may be either of the first two. What it costs one that has to seek is less than what a higher
      // number would, and it is twice as fast as one at a time for one that does not.
      {2, true},
    }},
    .failing_threads = 0,
  };

  constinit Tuning s_tuning = k_default_tuning;

  constinit Counters s_counters{};

  // One step below what the threads of the process have otherwise. Hashing takes all processors for as long as
  // it goes on, and what the user does in the meantime, in this process or in another, is to come first.
  constexpr LONG k_worker_priority = THREAD_PRIORITY_BELOW_NORMAL;

  // More threads than this are of no use to what is read from one or two devices, and a lot for a guest to have
  constexpr unsigned k_max_concurrency = 32;

  // Taken off the port at once. Few, so that what completed is spread over the workers that wait.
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
  // Only what no thread could be made for is left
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
    // Whoever settles next posts them again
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

// Sees to it that there are workers for what there is to do
void Engine::Settle(Critical& critical) {
  // A worker that waits on the port is only woken by a packet. There is one for each that has something to do
  // and may run. Beyond that there is one for the port to hand out when a worker that runs gets to wait in a
  // call, which only the port knows of. All of them have one when there is nothing left to do, which is when
  // they leave.
  const auto idle = outstanding == 0 && ready == 0;
  const auto awake = threads - sleepers;
  const auto room = awake < concurrency ? concurrency - awake : 1;
  const auto wanted = idle ? sleepers : static_cast<unsigned>(std::min<size_t>({sleepers, ready, room}));
  for (; wakes < wanted; ++wakes)
    ++critical._wakes;

  // All that there are have something to do already
  if (ready != 0 && sleepers == 0 && threads < max_threads && !critical._spawn) {
    ++threads;
    critical._spawn = true;
  }
}

bool Engine::Spawn() {
  // The thread runs in this module, which is that of a shell extension and unloaded when nothing of it is in use
  // anymore. So the thread has a reference to it, from before it is created until it has left the module for
  // good, which only FreeLibraryAndExitThread can do for it: that has no counterpart in ntdll that is safe to
  // call from within the module. Neither has CreateThread, which makes a thread that the rest of Win32 knows
  // about, as these threads end up in it when they post a message.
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
    // Not the last one, as who is here has one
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

// What a worker does: over and over, it takes note of what completed, does one thing, and looks at the port again
void Engine::Run() {
  FILE_IO_COMPLETION_INFORMATION packets[k_packets];
  Work work;
  // Whether the port handed something out when it was last asked. It does that for no more threads than are to
  // run at once, of which it leaves out those that wait in a call.
  auto admitted = false;
  for (;;) {
    auto wait = false;
    auto leave = false;
    Block* unused = nullptr;
    {
      Critical critical{*this};
      Done(critical, work);
      // Not with more threads at work than are to run at once, unless the port let this one go nonetheless:
      // then another one waits for a file to open, in whose place this one runs. Once that one is back, the
      // port hands nothing out to any of them, and the first to get here waits for the port to let it go.
      if (!work && ready != 0 && (admitted || threads - sleepers <= concurrency))
        Take(critical, work);
      if (work) {
        // The port is only looked at for what completed in the meantime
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
    if (wait || woken != 0) {
      const Guard guard{lock};
      sleepers -= wait;
      wakes -= woken;
    }

    for (const auto& packet : std::span{packets, count}) {
      if (!packet.KeyContext)
        continue;
      const auto stream = static_cast<Stream*>(packet.ApcContext);
      stream->Completed(*this, packet.IoStatusBlock.Status, packet.IoStatusBlock.Information);
      // What it had for being in flight
      stream->Drop();
    }

    if (work.actor)
      work.actor->Perform(*this);
    else if (work.file)
      File::Hash(work);
  }
}

// Takes note of what came of what the worker did. If that was a call for something that has another one to make
// right away, that is what the worker does next.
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
  // What keeps the devices busy goes before what keeps the processors busy
  while (const auto actor = steps.PopFront()) {
    --ready;
    actor->scheduled = false;
    Ref<Actor> keep{actor};
    // What it had for being in the list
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
    // The other sessions have their turn before it has another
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
  // One was made in the meantime after all, which sees to everything
  if (threads != 0)
    return;

  // The last worker only left when nothing was outstanding. So no worker ever got to what is outstanding now:
  // nothing of it is open or in flight, and each path is where it was put when it was submitted.
  for (auto session = sessions.Front(); session; session = sessions.After(session)) {
    std::vector<Ref<Root>> roots;
    for (const auto& [id, root] : session->roots)
      roots.push_back(root);
    for (const auto& root : roots)
      root->Abandon(critical, why);
  }

  // Nothing is left that a worker would be needed for, which is not tried for again then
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
    // Without any block there is none to wait for either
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
