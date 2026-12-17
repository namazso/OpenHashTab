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
#include <iterator>
#include <new>

using namespace engine;
using namespace engine::detail;

namespace {
  // Algorithms are tracked in a 64-bit bitmask.
  static_assert(HashAlgorithm::k_count <= 64);

  SessionState* MakeState() {
    const auto state = new (std::nothrow) SessionState;
    if (!state)
      return nullptr;
    state->Retain();
    state->engine = Engine::Acquire(state->failure);
    if (state->engine) {
      const Guard guard{state->engine->lock};
      state->engine->sessions.PushBack(state);
    }
    return state;
  }

  void CancelAll(Critical& critical, SessionState& state) {
    // Snapshot roots because Cancel() can erase entries via RootDone().
    std::vector<Ref<Root>> roots;
    roots.reserve(state.roots.size());
    for (const auto& [id, root] : state.roots)
      roots.push_back(root);
    for (const auto& root : roots)
      root->Cancel(critical, STATUS_CANCELLED);
  }
} // namespace

uint64_t detail::ToMask(const HashAlgorithm::Selection& algorithms) {
  uint64_t mask = 0;
  for (size_t i = 0; i < algorithms.size(); ++i)
    if (algorithms[i])
      mask |= uint64_t{1} << i;
  return mask;
}

std::span<const uint8_t> Digests::operator[](size_t algorithm) const {
  if (algorithm >= HashAlgorithm::k_count || !(_shown >> algorithm & 1))
    return {};
  const auto algorithms = HashAlgorithm::All();
  size_t offset = 0;
  for (size_t i = 0; i < algorithm; ++i)
    if (_stored >> i & 1)
      offset += algorithms[i].digest_size;
  return {_bytes.get() + offset, algorithms[algorithm].digest_size};
}

Session::Session(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
    : _state(MakeState()) {
  if (!_state)
    return;
  _state->window = window;
  _state->message = message;
  _state->wparam = wparam;
  _state->lparam = lparam;
}

Session::Session(HANDLE event) {
  // Duplicate caller's event so they can close their handle immediately.
  HANDLE duplicate = nullptr;
  if (!NT_SUCCESS(NtDuplicateObject(NtCurrentProcess(), event, NtCurrentProcess(), &duplicate, EVENT_MODIFY_STATE, 0, 0)))
    return;
  _state = MakeState();
  if (_state)
    _state->event = duplicate;
  else
    NtClose(duplicate);
}

ItemId Session::Submit(const nt::Path& path, const Request& request) {
  if (!_state)
    return 0;
  auto& state = *_state;

  if (!state.engine || path.IsEmpty()) {
    // Reject immediately; take engine.lock when available to synchronize next_item/submissions.
    const auto status = state.engine ? STATUS_OBJECT_PATH_SYNTAX_BAD : state.failure;
    const auto fail = [&] {
      const Guard guard{state.queue_lock};
      const auto id = state.next_item++;
      ++state.submissions;
      state.events.emplace_back(PathFailed{id, path, status});
      if (state.roots.empty())
        state.events.emplace_back(SessionIdle{state.submissions});
      if (!state.signalled)
        state.signalled = state.Signal();
      return id;
    };
    if (!state.engine)
      return fail();
    const Guard guard{state.engine->lock};
    return fail();
  }

  const Ref<Root> root{new Root};
  root->session = &state;
  root->path = path;
  root->algorithms = ToMask(request.algorithms);
  root->content_limit = request.content_limit;

  Critical critical{*state.engine};
  root->id = state.next_item++;
  ++state.submissions;
  state.roots.emplace(root->id, root);
  ++state.engine->outstanding;
  root->pending = 1;

  // Route by path root hint until Probe() resolves the actual volume/device.
  auto& hint = state.engine->hints[path.Root().String()];
  if (hint.device) {
    root->phase = Root::Phase::Probe;
    root->device = hint.device;
    root->queue = state.QueueOn(hint.device);
    hint.device->Enqueue(critical, root.Get());
  } else {
    hint.waiting.push_back(root);
    if (!hint.resolving) {
      hint.resolving = true;
      root->resolves = true;
      state.engine->Schedule(critical, root.Get());
    }
  }
  return root->id;
}

void Session::Cancel(ItemId item) {
  if (!_state || !_state->engine)
    return;
  Critical critical{*_state->engine};
  if (const auto root = _state->roots.find(item); root != _state->roots.end()) {
    const auto keep = root->second;
    keep->Cancel(critical, STATUS_CANCELLED);
  } else if (const auto file = _state->items.find(item); file != _state->items.end()) {
    const auto keep = file->second;
    keep->CancelItem(critical, item, STATUS_CANCELLED);
  }
}

void Session::Cancel() {
  if (!_state || !_state->engine)
    return;
  Critical critical{*_state->engine};
  CancelAll(critical, *_state);
}

bool Session::Drain(std::vector<Event>& events, size_t limit) {
  if (!_state) {
    events.clear();
    return false;
  }
  auto& state = *_state;

  const Guard guard{state.queue_lock};
  state.signalled = false;
  const auto first = state.events.begin();
  const auto last = first + static_cast<ptrdiff_t>(std::min(limit, state.events.size()));
  events.assign(std::make_move_iterator(first), std::make_move_iterator(last));
  state.events.erase(first, last);
  if (state.events.empty())
    return false;
  state.signalled = state.Signal();
  return true;
}

void Session::Close() {
  const auto state = std::exchange(_state, nullptr);
  if (!state)
    return;
  {
    const Guard guard{state->queue_lock};
    state->closed = true;
    state->events.clear();
  }
  if (state->engine) {
    Critical critical{*state->engine};
    CancelAll(critical, *state);
  }
  state->Drop();
}

SessionState::~SessionState() {
  if (event)
    NtClose(event);
  if (engine) {
    {
      const Guard guard{engine->lock};
      engine->sessions.Remove(this);
    }
    engine->Release();
  }
}

void SessionState::Emit(Critical& critical, Event what) {
  const Guard guard{queue_lock};
  if (closed)
    return;

  // Coalesce consecutive BytesHashed events for the same item.
  if (const auto hashed = std::get_if<BytesHashed>(&what); hashed && !events.empty())
    if (const auto last = std::get_if<BytesHashed>(&events.back()); last && last->item == hashed->item) {
      last->bytes += hashed->bytes;
      return;
    }

  events.push_back(std::move(what));
  if (!signalled)
    critical.Tell(this);
}

void SessionState::Tell() {
  const Guard guard{queue_lock};
  if (closed || signalled || events.empty())
    return;
  signalled = Signal();
}

bool SessionState::Signal() {
  // If PostMessageW fails (e.g., full queue), leave signalled=false so the next event retries.
  if (window)
    return PostMessageW(window, message, wparam, lparam) != FALSE;
  return NT_SUCCESS(NtSetEvent(event, nullptr));
}

SessionQueue* SessionState::QueueOn(Device* device) {
  for (const auto& queue : queues)
    if (queue->device == device)
      return queue.get();
  auto& queue = queues.emplace_back(std::make_unique<SessionQueue>());
  queue->session = this;
  queue->device = device;
  return queue.get();
}

void SessionState::RootDone(Critical& critical, Root* root) {
  // Defer session ref drop until unlock; ~SessionState acquires engine.lock.
  critical.Keep(std::move(root->session));
  roots.erase(root->id);
  --critical.engine.outstanding;
  if (!roots.empty())
    return;
  Emit(critical, SessionIdle{submissions});
  critical.Rest(this);
}
