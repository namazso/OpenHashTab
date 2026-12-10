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
#include <cstring>
#include <new>

using namespace engine;
using namespace engine::detail;

bool Prepared::Make(uint32_t algorithms, bool keep_content, uint64_t size) {
  const auto all = HashAlgorithm::All();
  size_t digests_size = 0;
  unsigned hashers = 0;
  for (const auto& algorithm : all)
    if (algorithms >> algorithm.id & 1) {
      digests_size += algorithm.digest_size;
      ++hashers;
    }

  // The content is the one thing that there may well be no memory for. The file is then hashed without it.
  if (keep_content) {
    try {
      content = std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(size));
    } catch (const std::bad_alloc&) {
      keep_content = false;
    }
  }

  try {
    count = hashers + keep_content;
    strands = std::make_unique<Strand[]>(count);
    digests = std::make_shared<uint8_t[]>(digests_size);
  } catch (const std::bad_alloc&) {
    return false;
  }

  auto strand = strands.get();
  auto digest = digests.get();
  for (const auto& algorithm : all)
    if (algorithms >> algorithm.id & 1) {
      strand->hasher = Hasher{algorithm};
      if (!strand->hasher)
        return false;
      strand->digest = digest;
      digest += algorithm.digest_size;
      ++strand;
    }
  if (keep_content)
    strand->capture = true;
  return true;
}

File::~File() {
  for (const auto leftover : {handle, _opened, _closed, _closed_directory})
    if (leftover)
      NtClose(leftover);
}

Root* File::OriginOf(ItemId id) const {
  for (const auto& item : items)
    if (item.id == id)
      return item.origin.Get();
  return nullptr;
}

bool File::Plan(Critical& critical) {
  auto& engine = critical.engine;
  if (retired || closing)
    return false;

  // What the call before left to be closed
  if (_closed || _closed_directory) {
    closing = true;
    _action = Action::Close;
    return true;
  }

  if (dead) {
    // What is still at it gets here again when it is over
    if (in_flight || strands_running != 0)
      return false;
    if (cleared)
      return false;
    cleared = true;
    device->Leave(critical, this);
    engine.pool.Forget(this);
    DropBlocks(critical);
    LeaveParent(critical, _closed_directory);
    _closed = std::exchange(handle, nullptr);
    // Even with nothing to close, so that it ends where everything else does
    closing = true;
    _action = Action::Close;
    return true;
  }

  if (!is_open) {
    if (!holding)
      return false;
    _action = Action::Open;
    return true;
  }

  if (reads_done) {
    // The hashing of what was read goes on without it
    if (!handle)
      return false;
    _closed = std::exchange(handle, nullptr);
    closing = true;
    _action = Action::Close;
    return true;
  }

  // A read needs a place on the device, room among what is read ahead, and a block. Whichever of them becomes
  // free gets this to look again.
  if (!holding || in_flight || blocks >= engine.tuning.read_ahead || static_cast<Node<PoolTag>*>(this)->IsLinked())
    return false;
  auto block = std::exchange(granted, nullptr);
  if (!block) {
    NTSTATUS status;
    block = engine.pool.Take(critical, this, status);
    if (!block) {
      if (!NT_SUCCESS(status))
        Kill(critical, status);
      return false;
    }
  }
  ++blocks;
  reading = block;
  in_flight = true;
  _read_at = offset;
  _read_length = static_cast<ULONG>(std::min<uint64_t>(engine.pool.BlockSize(), size - offset));
  _action = Action::Read;
  return true;
}

void File::Perform(Engine& engine) {
  switch (_action) {
  case Action::None:
    break;
  case Action::Open:
    Open(engine);
    break;
  case Action::Read:
    Read(engine);
    break;
  case Action::Close:
    if (_closed)
      NtClose(_closed);
    if (_closed_directory)
      NtClose(_closed_directory);
    break;
  }
}

void File::Commit(Critical& critical) {
  switch (std::exchange(_action, Action::None)) {
  case Action::None:
  case Action::Read:
    // What came of a read is taken note of where it is over
    break;
  case Action::Open:
    device->Charge(this, k_operation_cost);
    LeaveParent(critical, _closed_directory);
    if (dead) {
      // What follows ends it
    } else if (!NT_SUCCESS(_status)) {
      Kill(critical, _status);
    } else {
      Opened(critical, _opened, _opened_skips, _opened_size, _prepared);
    }
    // Unless it was taken over
    _closed = std::exchange(_opened, nullptr);
    _prepared = {};
    break;
  case Action::Close:
    _closed = nullptr;
    _closed_directory = nullptr;
    closing = false;
    Retire(critical);
    break;
  }
}

// Opens a file that was found in a directory
void File::Open(Engine& engine) {
  // By its name in the directory, which is one step instead of all the way down from the root, and gets to what
  // was listed whatever became of the path in the meantime
  Facts facts;
  _status = OpenForReading(parent->handle, name, FILE_NON_DIRECTORY_FILE | FILE_SEQUENTIAL_ONLY, _opened);
  // The size that the directory had for it may be an old one
  if (NT_SUCCESS(_status))
    _status = QueryFacts(_opened, facts, false);
  if (NT_SUCCESS(_status))
    _status = BindToPort(engine, _opened, _opened_skips);
  if (NT_SUCCESS(_status) && !_prepared.Make(algorithms, false, facts.size))
    _status = STATUS_NO_MEMORY;
  _opened_size = facts.size;
}

void File::Opened(Critical& critical, HANDLE& opened, bool skips_port, uint64_t opened_size, Prepared& prepared) {
  handle = std::exchange(opened, nullptr);
  skips = skips_port;
  size = opened_size;
  is_open = true;

  strands = std::move(prepared.strands);
  strand_count = prepared.count;
  strands_left = prepared.count;
  digest_bytes = std::move(prepared.digests);
  content = std::move(prepared.content);

  if (size == 0)
    EndReads(critical);
}

void File::Read(Engine& engine) {
  // For the read, until what came of it is taken note of
  Retain();
  const auto skips_port = skips;
  LARGE_INTEGER position;
  position.QuadPart = static_cast<LONGLONG>(_read_at);
  const auto status = NtReadFile(handle, nullptr, nullptr, static_cast<Stream*>(this), &io_status, reading->data, _read_length, &position, nullptr);

  // The port tells when it is over: always if it is not yet, and never if it failed before it began. If it is
  // over already, it depends on what the port was asked to do then.
  ++Counts().reads;
  if (status == STATUS_PENDING || (!NT_ERROR(status) && !skips_port))
    return;
  ++Counts().immediate;
  Completed(engine, status, NT_ERROR(status) ? 0 : io_status.Information);
  Drop();
}

void File::Completed(Engine& engine, NTSTATUS status, ULONG_PTR information) {
  HANDLE finished_with = nullptr;
  {
    Critical critical{engine};
    in_flight = false;
    const auto block = std::exchange(reading, nullptr);
    const auto read = std::min<ULONG_PTR>(information, engine.pool.BlockSize());

    if (dead || !NT_SUCCESS(status) || read == 0) {
      --blocks;
      engine.pool.Give(critical, block);
      // A file that ends before the size it was opened with is hashed up to where it ends. One that was given
      // up on is so whatever came of the read, which may still have gone through.
      if (!dead) {
        if (status == STATUS_END_OF_FILE || NT_SUCCESS(status))
          EndReads(critical);
        else
          Kill(critical, status);
      }
    } else {
      block->size = static_cast<ULONG>(read);
      offset += read;
      Counts().bytes += read;
      device->Charge(this, read);
      Append(critical, block);
      if (offset >= size) {
        EndReads(critical);
      } else if (device->ShouldYield(this, engine.tuning.quantum)) {
        device->Leave(critical, this);
        device->Enqueue(critical, this, true);
      }
    }

    // The hashing of what was read goes on without the handle, which is closed right here. Anything else is for
    // whoever goes through what the file has to do.
    if (reads_done && !dead && !closing && handle) {
      finished_with = std::exchange(handle, nullptr);
      closing = true;
    } else {
      engine.Schedule(critical, this);
    }
  }

  if (!finished_with)
    return;
  NtClose(finished_with);
  Critical critical{engine};
  closing = false;
  Retire(critical);
  // Given up on in the meantime, it has more to give back
  if (dead)
    engine.Schedule(critical, this);
}

// What was read is to be hashed
void File::Append(Critical& critical, Block* block) {
  block->pending = strand_count;
  block->next = nullptr;
  (last ? last->next : first) = block;
  last = block;

  // Those that are behind get to it by themselves
  for (unsigned i = 0; i < strand_count; ++i)
    if (auto& strand = strands[i]; !strand.active && !strand.runnable) {
      strand.block = block;
      Runnable(critical, strand);
    }
}

// Nothing more is read. What has hashed all there is has its digest to make.
void File::EndReads(Critical& critical) {
  reads_done = true;
  device->Leave(critical, this);
  for (unsigned i = 0; i < strand_count; ++i)
    if (auto& strand = strands[i]; !strand.active && !strand.runnable && !strand.done)
      Runnable(critical, strand);
}

bool File::IsSmall(const Strand& strand, const Engine& engine) const {
  return !strand.block || strand.block->size <= engine.tuning.inline_size;
}

// The strand has something to do, for which it waits for a worker
void File::Runnable(Critical& critical, Strand& strand) {
  auto& engine = critical.engine;
  const auto before = Units();
  strand.runnable = true;
  ++(IsSmall(strand, engine) ? runnable_small : runnable_large);
  engine.ready += Units() - before;

  if (static_cast<Node<HashTag>*>(this)->IsLinked())
    return;
  if (!static_cast<Node<TurnTag>*>(session)->IsLinked())
    engine.hashing.PushBack(session);
  session->hashable.PushBack(this);
}

void File::Take(Critical& critical, Work& work) {
  auto& engine = critical.engine;
  const auto before = Units();

  // One strand of those that have a lot to hash, for the others to be taken by other workers. Or all of those
  // that have little, which this worker is through with before another one would have got to them.
  auto together = false;
  for (unsigned i = 0; i < strand_count; ++i) {
    auto& strand = strands[i];
    if (!strand.runnable)
      continue;
    const auto little = IsSmall(strand, engine);
    if (work.count == 0)
      together = little;
    else if (!little)
      continue;

    strand.runnable = false;
    strand.active = true;
    --(little ? runnable_small : runnable_large);
    work.strands[work.count] = &strand;
    // With the last block comes the digest, so that the strand is not taken up once more for that alone
    work.last[work.count] = !strand.block || (reads_done && !strand.block->next);
    ++work.count;
    if (!together)
      break;
  }
  strands_running += work.count;
  work.file = this;
  work.skip = dead;
  engine.ready -= before - Units();

  // The other files of the session have their turn before it has another
  session->hashable.Remove(this);
  if (runnable_small + runnable_large != 0)
    session->hashable.PushBack(this);
}

void File::Hash(const Work& work) {
  if (work.skip)
    return;
  const auto file = work.file.Get();
  for (unsigned i = 0; i < work.count; ++i) {
    auto& strand = *work.strands[i];
    // Not changed by anything else while a worker is at the strand
    const auto block = strand.block;
    if (block && strand.capture) {
      std::memcpy(file->content->data() + strand.position, block->data, block->size);
      strand.position += block->size;
    } else if (block) {
      strand.hasher.Update(block->data, block->size);
    }
    if (work.last[i] && !strand.capture)
      strand.hasher.Finish(strand.digest);
  }
}

void File::Hashed(Critical& critical, const Work& work) {
  auto& engine = critical.engine;
  strands_running -= work.count;
  for (unsigned i = 0; i < work.count; ++i) {
    auto& strand = *work.strands[i];
    strand.active = false;
    // The blocks are not given back while one of them is hashed, which is why that waits for this
    if (dead)
      continue;

    if (const auto block = strand.block) {
      strand.block = block->next;
      if (--block->pending == 0) {
        // By all of them, which is the first block as they go in order
        first = block->next;
        if (!first)
          last = nullptr;
        hashed += block->size;
        for (const auto& item : items)
          session->Emit(critical, BytesHashed{item.id, block->size});
        --blocks;
        engine.pool.Give(critical, block);
        // There is room to read ahead again
        if (!reads_done)
          engine.Schedule(critical, this);
      }
    }

    if (work.last[i]) {
      strand.done = true;
      --strands_left;
    } else if (strand.block || reads_done) {
      Runnable(critical, strand);
    }
  }

  if (dead) {
    engine.Schedule(critical, this);
  } else if (strands_left == 0) {
    Succeed(critical);
    Retire(critical);
  }
}

void File::Succeed(Critical& critical) {
  finished = true;
  // Less than it was opened with, if it ended before that
  if (content && content->size() > hashed)
    content->resize(static_cast<size_t>(hashed));

  for (const auto& item : std::exchange(items, {})) {
    session->items.erase(item.id);
    // Of what the file was hashed with, each path gets what it asked for
    Digests digests{algorithms, item.algorithms, digest_bytes};
    session->Emit(critical, FileFinished{item.id, STATUS_SUCCESS, hashed, std::move(digests), item.content ? content : nullptr});
    item.origin->Release(critical);
  }
  // Only those that were told have a use for it
  content.reset();
}

// Nothing comes of it. The paths that are left are told why. Who calls this has it for the time of the call.
void File::Kill(Critical& critical, NTSTATUS status) {
  if (dead || finished)
    return;
  dead = true;
  auto& engine = critical.engine;

  // Another path that leads to it is to try for itself
  if (key.volume)
    if (const auto known = session->identities.find(key); known != session->identities.end() && known->second.Get() == this)
      session->identities.erase(known);
  if (!path_key.empty())
    if (const auto known = session->paths.find(path_key); known != session->paths.end() && known->second.Get() == this)
      session->paths.erase(known);

  // No worker is to take up what there was to hash
  if (static_cast<Node<HashTag>*>(this)->IsLinked()) {
    engine.ready -= Units();
    for (unsigned i = 0; i < strand_count; ++i)
      strands[i].runnable = false;
    runnable_small = 0;
    runnable_large = 0;
    session->hashable.Remove(this);
    if (session->hashable.IsEmpty())
      engine.hashing.Remove(session);
  }

  if (in_flight) {
    IO_STATUS_BLOCK ignored;
    NtCancelIoFileEx(handle, &io_status, &ignored);
  }

  for (const auto& item : std::exchange(items, {})) {
    session->items.erase(item.id);
    session->Emit(critical, FileFinished{item.id, status, hashed, {}, nullptr});
    item.origin->Release(critical);
  }

  // What it has is given back once nothing is at it anymore
  engine.Schedule(critical, this);
}

bool File::Attach(Critical& critical, const Item& item) {
  if (dead || (item.algorithms & ~algorithms) != 0)
    return false;
  // The content is only there if it is kept, and until the paths are told
  if (item.content && (finished || !content))
    return false;

  if (hashed != 0)
    session->Emit(critical, BytesHashed{item.id, hashed});
  if (finished) {
    Digests digests{algorithms, item.algorithms, digest_bytes};
    session->Emit(critical, FileFinished{item.id, STATUS_SUCCESS, hashed, std::move(digests), nullptr});
    item.origin->Release(critical);
    return true;
  }
  session->items.emplace(item.id, this);
  items.push_back(item);
  return true;
}

void File::CancelItem(Critical& critical, ItemId id, NTSTATUS why) {
  // What follows may take away all that refers to it
  const Ref<File> keep{this};
  const auto found = std::ranges::find(items, id, &Item::id);
  if (found == items.end())
    return;
  const auto item = std::move(*found);
  items.erase(found);
  session->items.erase(id);
  session->Emit(critical, FileFinished{id, why, hashed, {}, nullptr});
  if (items.empty())
    Kill(critical, why);
  item.origin->Release(critical);
}

void File::DropBlocks(Critical& critical) {
  auto& pool = critical.engine.pool;
  if (granted)
    pool.Give(critical, std::exchange(granted, nullptr));
  for (auto block = std::exchange(first, nullptr); block;) {
    const auto next = block->next;
    pool.Give(critical, block);
    block = next;
  }
  last = nullptr;
  blocks = 0;
}

// The file is not waiting to be opened in its directory anymore
void File::LeaveParent(Critical& critical, HANDLE& closed_directory) {
  if (!parent)
    return;
  const auto directory = std::move(parent);
  const auto root = owner.Get();
  const auto& tuning = critical.engine.tuning;
  --directory->waiting;
  --root->waiting;
  // The last one that the directory was kept open for
  if (directory->left && directory->waiting == 0) {
    closed_directory = std::exchange(directory->handle, nullptr);
    --root->held;
  }

  // The listing that found it may have waited for there to be fewer
  if (root->paused && root->waiting <= tuning.discovery_window / 2 && root->held <= tuning.open_directories / 2) {
    root->paused = false;
    if (root->phase == Root::Phase::Listing && !root->cancelled)
      root->device->Enqueue(critical, root);
  }
}

// Once nothing of it is in use anymore, what it was found for is not waiting for it either
void File::Retire(Critical& critical) {
  if (retired || !(finished || (dead && cleared)) || handle || closing || _closed || _closed_directory || in_flight || strands_running != 0 || blocks != 0)
    return;
  retired = true;
  strands.reset();
  strand_count = 0;
  name = {};
  const auto root = std::move(owner);
  root->Release(critical);
}
