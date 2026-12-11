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

#include "Settings.h"
#include "utl.h"
#include "wnd.h"

Coordinator::Coordinator(std::vector<nt::Path> files)
    : _files_raw(std::move(files)) {
  std::ranges::copy(settings.algorithms, enabled_algorithms.begin());
}

void Coordinator::Reference() {
  ++_references;
  DebugMsg("ref+ {}\n", _references);
}

void Coordinator::Dereference() {
  DebugMsg("ref- {}\n", _references - 1);
  if (--_references == 0)
    delete this;
}

void Coordinator::RegisterWindow(HWND window) {
  Reference();
  assert(_window == nullptr);
  _window = window;
}

void Coordinator::UnregisterWindow() {
  assert(_window != nullptr);
  _window = nullptr;
  if (_files)
    _files->Close();
  Dereference();
}

void Coordinator::Start() {
  assert(_window != nullptr && !_files);
  _files.emplace(
    _files_raw,
    FileListOptions{
      .look_for_sumfiles = settings.look_for_sumfiles,
      .hash_sumfile_too = settings.hash_sumfile_too,
      .sumfile_algorithm_only = settings.sumfile_algorithm_only,
    },
    enabled_algorithms,
    engine::Session{_window, wnd::WM_USER_HASH_EVENTS, wnd::k_user_magic_wparam}
  );
  // With nothing to find there is nothing to be told about either, so the window gets to finishing this way
  if (_files->IsFinished())
    PostMessageW(_window, wnd::WM_USER_HASH_EVENTS, wnd::k_user_magic_wparam, 0);
}

bool Coordinator::Process() {
  if (!_files || _finished || !_files->Process())
    return false;
  _finished = true;
  enabled_algorithms = _files->GetAlgorithms();
  return true;
}

unsigned Coordinator::GetProgress() const {
  return _files ? _files->GetProgress(k_progress_resolution) : 0;
}

void Coordinator::Cancel() {
  if (_files)
    _files->Cancel();
}

const std::deque<FileList::File>& Coordinator::GetFiles() const {
  return _files ? _files->GetFiles() : _no_files;
}

std::pair<nt::Path, std::wstring> Coordinator::GetSumfileDefaultSavePathAndBaseName() {
  std::wstring name{L"checksums"};
  const auto& files = GetFiles();
  if (files.size() == 1) {
    // Whether it is relative or not, what a file is shown as ends in its name
    const auto& file = files.front().GetDisplayName();
    name = file.substr(file.rfind(L'\\') + 1);
  }
  return {_files ? _files->GetBase() : nt::Path{}, std::move(name)};
}
