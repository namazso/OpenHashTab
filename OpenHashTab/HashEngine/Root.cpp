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

using namespace engine;
using namespace engine::detail;

struct Root::Found {
  std::wstring name;
  bool directory{};
  nt::Path path;
  uint64_t size{};
  uint64_t file_id{};
  int64_t creation_time{};
  ULONG attributes{};
  Ref<File> file;
};

// Results and pre-allocated state from unlocked Root::Probe().
struct Root::Probed {
  NTSTATUS status{};
  nt::Path located;
  HANDLE handle{};
  bool skips{};
  Facts facts;
  Volume* volume{};
  bool content{};
  Ref<Directory> directory;
  std::unique_ptr<std::byte[]> listing;
  Ref<File> file;
  Prepared prepared;
};

NTSTATUS detail::OpenForReading(HANDLE directory, std::wstring_view name, ULONG options, HANDLE& handle) {
  if (name.size() > UNICODE_STRING_MAX_CHARS)
    return STATUS_NAME_TOO_LONG;
  UNICODE_STRING unicode_name;
  unicode_name.Length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
  unicode_name.MaximumLength = unicode_name.Length;
  unicode_name.Buffer = const_cast<wchar_t*>(name.data());

  // Request only read+attributes (GENERIC_READ asks for extra rights); omit SYNCHRONIZE for async I/O.
  constexpr ACCESS_MASK access = FILE_READ_DATA | FILE_READ_ATTRIBUTES;
  constexpr ULONG share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
  OBJECT_ATTRIBUTES attributes{sizeof(attributes), directory, &unicode_name, OBJ_CASE_INSENSITIVE, nullptr, nullptr};
  IO_STATUS_BLOCK io_status;
  HANDLE opened = nullptr;
  const auto status = NtOpenFile(&opened, access, &attributes, &io_status, share, options);
  handle = NT_SUCCESS(status) ? opened : nullptr;
  ++Counts().opens;
  return status;
}

NTSTATUS detail::BindToPort(Engine& engine, HANDLE handle, bool& skips) {
  IO_STATUS_BLOCK io_status;
  // Non-null completion key distinguishes I/O completions from null-keyed worker wake packets.
  FILE_COMPLETION_INFORMATION completion{engine.port, &engine};
  const auto status = NtSetInformationFile(handle, &io_status, &completion, sizeof(completion), FileCompletionInformation);
  if (!NT_SUCCESS(status))
    return status;

  // Avoid IOCP round-trips for operations that finish synchronously.
  FILE_IO_COMPLETION_NOTIFICATION_INFORMATION notification{FILE_SKIP_COMPLETION_PORT_ON_SUCCESS | FILE_SKIP_SET_EVENT_ON_HANDLE};
  skips = NT_SUCCESS(NtSetInformationFile(handle, &io_status, &notification, sizeof(notification), FileIoCompletionNotificationInformation));
  return STATUS_SUCCESS;
}

NTSTATUS detail::QueryFacts(HANDLE handle, Facts& facts, bool all) {
  IO_STATUS_BLOCK io_status;
  FILE_STANDARD_INFORMATION standard{};
  const auto status = NtQueryInformationFile(handle, &io_status, &standard, sizeof(standard), FileStandardInformation);
  if (!NT_SUCCESS(status))
    return status;
  facts.size = static_cast<uint64_t>(std::max<LONGLONG>(standard.EndOfFile.QuadPart, 0));
  facts.directory = standard.Directory != FALSE;
  if (!all)
    return STATUS_SUCCESS;

  // Attributes and file IDs are optional; not all filesystems support them.
  FILE_BASIC_INFORMATION basic{};
  if (NT_SUCCESS(NtQueryInformationFile(handle, &io_status, &basic, sizeof(basic), FileBasicInformation))) {
    facts.attributes = basic.FileAttributes;
    facts.creation_time = basic.CreationTime.QuadPart;
  }
  FILE_INTERNAL_INFORMATION internal{};
  if (NT_SUCCESS(NtQueryInformationFile(handle, &io_status, &internal, sizeof(internal), FileInternalInformation)))
    facts.file_id = static_cast<uint64_t>(internal.IndexNumber.QuadPart);
  return STATUS_SUCCESS;
}

namespace {
  // Status codes returned when a filesystem doesn't support FileIdFullDirectoryInformation.
  bool IsUnknownQuery(NTSTATUS status) {
    return status == STATUS_INVALID_INFO_CLASS
           || status == STATUS_NOT_SUPPORTED
           || status == STATUS_NOT_IMPLEMENTED
           || status == STATUS_INVALID_PARAMETER
           || status == STATUS_INVALID_DEVICE_REQUEST;
  }
} // namespace

Directory::~Directory() {
  if (handle)
    NtClose(handle);
}

Root::Root()
    : Stream(StreamKind::File) {}

Root::~Root() {
  for (const auto handle : _closed)
    NtClose(handle);
  if (_probed && _probed->handle)
    NtClose(_probed->handle);
}

bool Root::Plan(Critical& critical) {
  auto& engine = critical.engine;
  for (;;) {
    // Drain pending handle closes before finalizing the root so no handles outlive traversal.
    if (!_closed.empty()) {
      _action = Action::Close;
      return true;
    }
    if (_finishing) {
      _finishing = false;
      buffer.reset();
      Release(critical);
      return false;
    }

    switch (phase) {
    case Phase::Hint:
      // Non-resolving waiters are resumed by CommitHint().
      if (!resolves)
        return false;
      _action = Action::Hint;
      return true;

    case Phase::Probe:
      if (cancelled) {
        device->Leave(critical, this);
        Fail(critical, path, reason);
        Finish(critical);
        return false;
      }
      if (!holding)
        return false;
      _action = Action::Probe;
      return true;

    case Phase::Done:
      return false;

    case Phase::Listing:
      break;
    }

    if (in_flight)
      return false;
    if (cancelled || stack.empty()) {
      if (cancelled) {
        Unwind();
        Fail(critical, real, reason);
      }
      device->Leave(critical, this);
      End();
      continue;
    }
    if (!holding)
      return false;
    if (waiting >= engine.tuning.discovery_window || held >= engine.tuning.open_directories) {
      // Backpressure listing so pending files and held directory handles stay bounded.
      paused = true;
      device->Leave(critical, this);
      return false;
    }

    _directory = stack.back();
    if (!_directory->listed) {
      in_flight = true;
      _restart = std::exchange(_directory->fresh, false);
      _action = Action::Query;
      return true;
    }
    if (_directory->entered < _directory->below.size()) {
      _name = std::move(_directory->below[_directory->entered++]);
      _action = Action::Enter;
      return true;
    }

    // Keep finished directory open if child files still need relative opens.
    stack.pop_back();
    _directory->left = true;
    _directory->below = {};
    if (_directory->waiting == 0)
      _closed.push_back(std::exchange(_directory->handle, nullptr));
    else
      ++held;
    _directory = {};
  }
}

void Root::Perform(Engine& engine) {
  switch (_action) {
  case Action::None:
    break;
  case Action::Hint:
    _hinted = engine.ResolveHint(path.Root());
    break;
  case Action::Probe:
    Probe(engine);
    break;
  case Action::Query:
    Query(engine);
    break;
  case Action::Enter:
    Enter(engine);
    break;
  case Action::Close:
    for (const auto handle : _closed)
      NtClose(handle);
    break;
  }
}

void Root::Commit(Critical& critical) {
  switch (std::exchange(_action, Action::None)) {
  case Action::None:
  case Action::Query:
    // Query completions are handled in Completed().
    break;
  case Action::Hint:
    CommitHint(critical);
    break;
  case Action::Probe:
    CommitProbe(critical);
    break;
  case Action::Enter:
    CommitEnter(critical);
    break;
  case Action::Close:
    _closed.clear();
    break;
  }
}

void Root::CommitHint(Critical& critical) {
  auto& hint = critical.engine.hints[path.Root().String()];
  hint.device = _hinted;
  hint.resolving = false;
  for (const auto& waiter : std::exchange(hint.waiting, {})) {
    waiter->resolves = false;
    waiter->phase = Phase::Probe;
    if (waiter->cancelled) {
      waiter->Fail(critical, waiter->path, waiter->reason);
      waiter->Finish(critical);
      continue;
    }
    waiter->device = _hinted;
    waiter->queue = waiter->session->QueueOn(_hinted);
    _hinted->Enqueue(critical, waiter.Get());
  }
}

void Root::Probe(Engine& engine) {
  _probed = std::make_unique<Probed>();
  auto& probed = *_probed;
  probed.located = session->resolver.Locate(path);

  // Follow symlinks/junctions for directly submitted paths.
  probed.status = OpenForReading(nullptr, probed.located.String(), FILE_SEQUENTIAL_ONLY, probed.handle);
  if (NT_SUCCESS(probed.status))
    probed.status = QueryFacts(probed.handle, probed.facts, true);
  if (NT_SUCCESS(probed.status))
    probed.status = BindToPort(engine, probed.handle, probed.skips);
  if (!NT_SUCCESS(probed.status))
    return;
  probed.volume = engine.FindVolume(probed.handle, probed.located);

  probed.content = content_limit != 0 && probed.facts.size <= content_limit;
  if (probed.facts.directory) {
    probed.directory = new Directory;
    probed.directory->path = probed.located;
    probed.listing = std::make_unique_for_overwrite<std::byte[]>(k_listing_size);
  } else if (algorithms != 0 || probed.content) {
    probed.file = new File;
    if (!probed.prepared.Make(algorithms, probed.content, probed.facts.size))
      probed.status = STATUS_NO_MEMORY;
  }
}

void Root::CommitProbe(Critical& critical) {
  const auto probed = std::move(_probed);
  device->Charge(this, k_operation_cost);
  if (cancelled && NT_SUCCESS(probed->status))
    probed->status = reason;

  if (!NT_SUCCESS(probed->status)) {
    device->Leave(critical, this);
    Fail(critical, probed->located, probed->status);
    End();
  } else {
    volume = probed->volume;
    // Switch device queue if a junction or mount point crossed onto a different device.
    if (volume->device != device) {
      device->Leave(critical, this);
      device = volume->device;
      queue = session->QueueOn(device);
    }

    if (!probed->directory) {
      AdoptFile(critical, *probed);
    } else {
      probed->directory->handle = std::exchange(probed->handle, nullptr);
      probed->directory->skips = probed->skips;
      session->Emit(critical, DirectoryEntered{id, probed->located});
      real = std::move(probed->located);
      stack.push_back(std::move(probed->directory));
      buffer = std::move(probed->listing);
      kind = StreamKind::Listing;
      phase = Phase::Listing;
      if (!holding)
        device->Enqueue(critical, this);
    }
  }

  // Close handle if AdoptFile() or directory setup didn't take ownership.
  if (probed->handle)
    _closed.push_back(probed->handle);
}

void Root::AdoptFile(Critical& critical, Probed& probed) {
  auto& engine = critical.engine;
  const auto state = session.Get();
  const auto& facts = probed.facts;
  // Named streams share their file's ID, so key them by path.
  const auto is_stream = probed.located.Name().contains(L':');
  auto path_key = probed.located.String();
  state->Emit(critical, FileDiscovered{id, id, std::move(probed.located), facts.size, facts.file_id, facts.creation_time, facts.attributes});

  const auto& file = probed.file;
  if (!file) {
    state->Emit(critical, FileFinished{id, STATUS_SUCCESS, 0, {}, nullptr});
    device->Leave(critical, this);
    End();
    return;
  }

  Item item{id, this, algorithms, probed.content};
  ++pending;

  // Deduplicate by (volume, file_id) when reliable, falling back to canonical path.
  const FileKey key{volume, facts.file_id};
  const auto keyed = volume->identifies && IsFileId(facts.file_id) && !is_stream;
  Ref<File> known;
  if (keyed) {
    if (const auto found = state->identities.find(key); found != state->identities.end())
      known = found->second;
  } else if (const auto found = state->paths.find(path_key); found != state->paths.end()) {
    known = found->second;
  }
  if (known && known->Attach(critical, item)) {
    device->Leave(critical, this);
    End();
    return;
  }

  file->owner = this;
  ++pending;
  file->session = state;
  file->algorithms = algorithms;
  file->items.push_back(std::move(item));
  if (keyed) {
    file->key = key;
    state->identities.insert_or_assign(key, file);
  } else {
    file->path_key = std::move(path_key);
    state->paths.insert_or_assign(file->path_key, file);
  }
  state->items.emplace(id, file);

  // Hand off our device slot directly to the already-open File.
  if (holding) {
    device->Hand(this, file.Get());
  } else {
    file->device = device;
    file->queue = queue;
    device->Enqueue(critical, file.Get());
  }
  file->Opened(critical, probed.handle, probed.skips, facts.size, probed.prepared);
  engine.Schedule(critical, file.Get());
  End();
}

void Root::Enter(Engine& engine) {
  // Open subdirectory relative to its parent handle.
  const auto parent = std::move(_directory);
  _directory = new Directory;
  _directory->path = parent->path / _name;
  _status = OpenForReading(parent->handle, _name, FILE_DIRECTORY_FILE, _directory->handle);
  if (NT_SUCCESS(_status))
    _status = BindToPort(engine, _directory->handle, _directory->skips);
}

void Root::CommitEnter(Critical& critical) {
  const auto directory = std::move(_directory);
  device->Charge(this, k_operation_cost);
  if (!cancelled && NT_SUCCESS(_status)) {
    stack.push_back(directory);
  } else {
    if (!cancelled)
      Fail(critical, directory->path, _status);
    if (directory->handle)
      _closed.push_back(std::exchange(directory->handle, nullptr));
  }
  GiveWay(critical);
}

void Root::Query(Engine& engine) {
  // Hold ref until Completed() runs.
  Retain();
  const auto skips = _directory->skips;
  const auto status = NtQueryDirectoryFile(
    _directory->handle,
    nullptr,
    nullptr,
    static_cast<Stream*>(this),
    &io_status,
    buffer.get(),
    k_listing_size,
    with_ids ? FileIdFullDirectoryInformation : FileFullDirectoryInformation,
    FALSE,
    nullptr,
    _restart
  );

  // IOCP notifies on STATUS_PENDING, or on synchronous non-error completion without skip-on-success.
  ++Counts().queries;
  if (status == STATUS_PENDING || (!NT_ERROR(status) && !skips))
    return;
  ++Counts().immediate;
  Completed(engine, status, NT_ERROR(status) ? 0 : io_status.Information);
  Drop();
}

void Root::Completed(Engine& engine, NTSTATUS status, ULONG_PTR information) {
  // Safe unlocked: no other worker steps this Root while a query is in flight.
  const auto directory = stack.back().Get();
  std::vector<Found> found;
  if (NT_SUCCESS(status)) {
    const auto size = std::min<size_t>(information, k_listing_size);
    status = nt::ReadEntries({buffer.get(), size}, with_ids, [&](const nt::Entry& entry) {
      // Skip symlinks and junctions during traversal to avoid cycles and escaping the tree.
      if (entry.IsLink())
        return;

      auto& one = found.emplace_back();
      one.name = entry.name;
      one.directory = entry.IsDirectory();
      if (one.directory)
        return;
      one.path = directory->path / entry.name;
      one.size = entry.size;
      one.file_id = entry.file_id;
      one.creation_time = entry.creation_time;
      one.attributes = entry.attributes;
      if (algorithms != 0)
        one.file = new File;
    });
  }

  Critical critical{engine};
  in_flight = false;
  device->Charge(this, k_operation_cost);
  if (!cancelled && with_ids && IsUnknownQuery(status)) {
    // Fall back to FileFullDirectoryInformation when the filesystem lacks file IDs.
    with_ids = false;
    directory->fresh = true;
  } else if (!cancelled) {
    for (auto& one : found) {
      if (one.directory)
        directory->below.push_back(std::move(one.name));
      else
        Discover(critical, directory, one);
    }

    // Empty directories without "."/".." (e.g., FAT roots) return STATUS_NO_SUCH_FILE.
    if (status == STATUS_NO_MORE_FILES || status == STATUS_NO_SUCH_FILE) {
      directory->listed = true;
    } else if (!NT_SUCCESS(status)) {
      directory->listed = true;
      Fail(critical, directory->path, status);
    }
    GiveWay(critical);
  }
  engine.Schedule(critical, this);
}

void Root::Discover(Critical& critical, Directory* directory, Found& one) {
  const auto state = session.Get();
  const auto item_id = state->next_item++;
  state->Emit(critical, FileDiscovered{item_id, id, std::move(one.path), one.size, one.file_id, one.creation_time, one.attributes});

  if (!one.file) {
    state->Emit(critical, FileFinished{item_id, STATUS_SUCCESS, 0, {}, nullptr});
    return;
  }

  Item item{item_id, this, algorithms, false};
  ++pending;

  const FileKey key{volume, one.file_id};
  const auto keyed = volume->identifies && IsFileId(one.file_id);
  if (keyed)
    if (const auto found = state->identities.find(key); found != state->identities.end())
      if (const auto known = found->second; known->Attach(critical, item))
        return;

  const auto& file = one.file;
  file->owner = this;
  ++pending;
  file->session = state;
  file->algorithms = algorithms;
  file->items.push_back(std::move(item));
  file->parent = directory;
  file->name = std::move(one.name);
  file->size = one.size;
  if (keyed) {
    file->key = key;
    state->identities.insert_or_assign(key, file);
  }
  state->items.emplace(item_id, file);

  ++directory->waiting;
  ++waiting;
  file->device = device;
  file->queue = queue;
  device->Enqueue(critical, file.Get());
}

void Root::GiveWay(Critical& critical) {
  if (!holding || !device->ShouldYield(this, critical.engine.tuning.quantum))
    return;
  device->Leave(critical, this);
  device->Enqueue(critical, this, true);
}

void Root::Cancel(Critical& critical, NTSTATUS why) {
  if (cancelled || !session)
    return;
  cancelled = true;
  reason = why;
  auto& engine = critical.engine;

  std::vector<std::pair<ItemId, Ref<File>>> files;
  for (const auto& [item, file] : session->items)
    if (file->OriginOf(item) == this)
      files.emplace_back(item, file);

  switch (phase) {
  case Phase::Hint:
    // Let the resolving root finish its hint lookup; CommitHint() checks cancelled.
    if (!resolves) {
      std::erase_if(engine.hints[path.Root().String()].waiting, [&](const Ref<Root>& root) { return root.Get() == this; });
      Fail(critical, path, why);
      Finish(critical);
    }
    break;
  case Phase::Probe:
    if (queued) {
      device->Leave(critical, this);
      Fail(critical, path, why);
      Finish(critical);
    } else {
      engine.Schedule(critical, this);
    }
    break;
  case Phase::Listing:
    if (in_flight) {
      IO_STATUS_BLOCK ignored;
      NtCancelIoFileEx(stack.back()->handle, &io_status, &ignored);
    } else {
      engine.Schedule(critical, this);
    }
    break;
  case Phase::Done:
    break;
  }

  // Cancel child items last because their Release() can finish the root.
  for (const auto& [item, file] : files)
    file->CancelItem(critical, item, why);
}

void Root::Abandon(Critical& critical, NTSTATUS why) {
  if (phase == Phase::Hint) {
    auto& hint = critical.engine.hints[path.Root().String()];
    std::erase_if(hint.waiting, [&](const Ref<Root>& root) { return root.Get() == this; });
    // Clear resolving flag so a future submission can retry hint lookup.
    if (std::exchange(resolves, false))
      hint.resolving = false;
  } else if (phase == Phase::Probe) {
    device->Leave(critical, this);
  } else {
    return;
  }
  // Preserve an earlier cancellation reason if already cancelled.
  if (!std::exchange(cancelled, true))
    reason = why;
  Fail(critical, path, reason);
  Finish(critical);
}

void Root::Fail(Critical& critical, const nt::Path& where, NTSTATUS status) {
  session->Emit(critical, PathFailed{id, where, status});
}

void Root::Unwind() {
  for (const auto& directory : stack) {
    directory->left = true;
    if (directory->waiting != 0)
      ++held;
    else if (directory->handle)
      _closed.push_back(std::exchange(directory->handle, nullptr));
  }
  stack.clear();
}

void Root::Finish(Critical& critical) {
  phase = Phase::Done;
  Release(critical);
}

// Defers Release() until Plan() closes any handles in _closed.
void Root::End() {
  phase = Phase::Done;
  _finishing = true;
}

void Root::Release(Critical& critical) {
  if (--pending == 0)
    session->RootDone(critical, this);
}
