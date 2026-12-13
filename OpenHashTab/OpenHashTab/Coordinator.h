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
#include "Settings.h"

// Owns the file list and settings for one hashing window (property page or standalone dialog).
// UI-thread only; background hashing notifies the window via WM_USER_HASH_EVENTS.
class Coordinator {
public:
  static constexpr auto k_progress_resolution = 256u;

private:
  std::vector<nt::Path> _files_raw;
  std::optional<FileList> _files;
  const std::deque<FileList::File> _no_files;
  HWND _window{};
  // Refcounted by the owner (property page or standalone runner) and the active dialog.
  unsigned _references{1};
  bool _finished{};

public:
  explicit Coordinator(std::vector<nt::Path> files);
  virtual ~Coordinator() = default;

  void Reference();
  void Dereference();

  // The dialog holds a reference because PSPCB_RELEASE can arrive while the window is still alive.
  virtual void RegisterWindow(HWND window);
  // Stops hashing, detaches the window, and releases its reference.
  virtual void UnregisterWindow();

  void Start();

  // Drains engine events on WM_USER_HASH_EVENTS. Returns true once, when all files finish.
  bool Process();

  unsigned GetProgress() const;

  void Cancel();

  const std::deque<FileList::File>& GetFiles() const;

  bool IsSumfile() const { return _files && _files->GetSumfileType() != -2; }

  // Returns an empty directory if the files share no common root.
  std::pair<nt::Path, std::wstring> GetSumfileDefaultSavePathAndBaseName();

  Settings settings;
  // Algorithms to hash with; updated on finish if a sumfile pulled in extra ones.
  HashAlgorithm::Selection enabled_algorithms{};
};

class PropPageCoordinator : public Coordinator {
public:
  using Coordinator::Coordinator;
  ~PropPageCoordinator() override = default;

  void AddRef(HWND, LPPROPSHEETPAGEW) {}

  UINT Create(HWND, LPPROPSHEETPAGEW) { return 1; }

  void Release(HWND, LPPROPSHEETPAGEW) { Dereference(); }
};

class StandaloneCoordinator : public Coordinator {
public:
  using Coordinator::Coordinator;
  ~StandaloneCoordinator() override = default;

  void UnregisterWindow() override {
    PostQuitMessage(0);
    Coordinator::UnregisterWindow();
  }
};
