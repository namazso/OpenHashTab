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
#include "Coordinator.h"

#include "FileHashTask.h"
#include "Settings.h"
#include "utl.h"
#include "wnd.h"

Coordinator::Coordinator(std::list<nt::Path> files)
    : _files_raw(std::move(files)) {
  std::copy(std::begin(settings.algorithms), std::end(settings.algorithms), enabled_algorithms.begin());
}

Coordinator::~Coordinator() {
  Cancel();
  while (_references != 0)
    ;
}

void Coordinator::RegisterWindow(HWND window) {
  // Turns out the dialog can sometimes be still running at the time we receive a RELEASE, so let's reference here
  Reference();
  std::lock_guard guard{_window_mutex};
  assert(_window == nullptr);
  _window = window;
}

void Coordinator::UnregisterWindow() {
  {
    std::lock_guard guard{_window_mutex};
    assert(_window != nullptr);
    _window = nullptr;
  }
  Dereference();
}

unsigned Coordinator::Reference() {
  const auto references = ++_references;
  DebugMsg("ref+ %d\n", references);
  return references;
}

unsigned Coordinator::Dereference() {
  const auto references = --_references;
  DebugMsg("ref- %d\n", references);
  return references;
}

void Coordinator::AddFile(FileList::File file) {
  const auto task = new FileHashTask(this, std::move(file));
  _size_total += task->GetSize();
  _file_tasks.emplace_back(task);
}

void Coordinator::AddFiles() {
  auto files = ListFiles(_files_raw, {settings.look_for_sumfiles, settings.hash_sumfile_too}, enabled_algorithms);
  _base = std::move(files.base);
  const auto type = files.sumfile_type;
  if (type != -2) {
    _is_sumfile = true;
    // A hash that the sumfile names the algorithm of needs just that one, any other all of those of its size
    LegacyHashAlgorithm::Selection algorithm_expected{};
    bool size_expected[LegacyHashAlgorithm::k_max_size + 1]{};
    for (const auto& file : files.files) {
      for (const auto& expected : file.expected_hashes) {
        if (expected.algorithm >= 0)
          algorithm_expected[static_cast<size_t>(expected.algorithm)] = true;
        else if (expected.hash.size() < std::size(size_expected))
          size_expected[expected.hash.size()] = true;
      }
    }
    if (type != -1) {
      if (settings.sumfile_algorithm_only)
        enabled_algorithms.fill(false);
      enabled_algorithms[type] = true;
      size_expected[LegacyHashAlgorithm::Algorithms()[type].GetSize()] = false;
    }
    for (const auto& algorithm : LegacyHashAlgorithm::Algorithms())
      if (algorithm_expected[static_cast<size_t>(algorithm.Idx())] || size_expected[algorithm.GetSize()])
        enabled_algorithms[algorithm.Idx()] = true;
  }
  for (auto& file : files.files)
    AddFile(std::move(file));
}

void Coordinator::ProcessFiles() {
  // We have 0 files, oops!
  if (_file_tasks.empty() && _window) {
    SendNotifyMessageW(_window, wnd::WM_USER_ALL_FILES_FINISHED, wnd::k_user_magic_wparam, 0);
    return;
  }
  _files_not_finished = static_cast<unsigned>(_file_tasks.size());
  for (const auto& task : _file_tasks)
    task->StartProcessing();
}

void Coordinator::Cancel(bool wait) {
  for (const auto& file : _file_tasks)
    file->SetCancelled();

  if (wait)
    while (_files_not_finished > 0)
      Sleep(1);
}

void Coordinator::FileCompletionCallback(FileHashTask* file) {
  UNREFERENCED_PARAMETER(file);

  std::lock_guard guard{_window_mutex};

  const auto not_finished = --_files_not_finished;

  if (_window && not_finished == 0)
    SendNotifyMessageW(_window, wnd::WM_USER_ALL_FILES_FINISHED, wnd::k_user_magic_wparam, 0);
}

void Coordinator::FileProgressCallback(uint64_t size_progress) {
  if (_size_total == 0)
    return;

  const auto old_progress = _size_progressed.fetch_add(size_progress);
  const auto new_progress = old_progress + size_progress;
  const auto old_part = old_progress * k_progress_resolution / _size_total;
  const auto new_part = new_progress * k_progress_resolution / _size_total;

  if (old_part != new_part) {
    std::lock_guard guard{_window_mutex};
    if (_window)
      SendNotifyMessageW(
        _window,
        wnd::WM_USER_FILE_PROGRESS,
        wnd::k_user_magic_wparam,
        (LPARAM)new_part
      );
  }
}

std::pair<nt::Path, std::wstring> Coordinator::GetSumfileDefaultSavePathAndBaseName() {
  std::wstring name{L"checksums"};
  if (_file_tasks.size() == 1) {
    // Whether it is relative or not, what a file is shown as ends in its name
    const auto& file = _file_tasks.front()->GetDisplayName();
    name = file.substr(file.rfind(L'\\') + 1);
  }
  return {_base, std::move(name)};
}
