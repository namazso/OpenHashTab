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

// What a window of hashes is about: the paths that it is of, the settings, and the files with what they hash to.
// All of it is used on the thread of the window only. The files are found and hashed elsewhere, and the window is
// posted a message whenever there is something for Process to take note of.
class Coordinator {
public:
  static constexpr auto k_progress_resolution = 256u;

private:
  std::vector<nt::Path> _files_raw;
  std::optional<FileList> _files;
  // What there is before they are looked for
  const std::deque<FileList::File> _no_files;
  HWND _window{};
  // The property page or whoever else made this, and the window while there is one
  unsigned _references{1};
  bool _finished{};

public:
  explicit Coordinator(std::vector<nt::Path> files);
  virtual ~Coordinator() = default;

  // With the last one gone, this is too
  void Reference();
  void Dereference();

  // Turns out the dialog can sometimes be still running at the time we receive a RELEASE, so it has a reference
  // for as long as it is registered
  virtual void RegisterWindow(HWND window);
  // Nothing more is found or hashed after this, and no more messages are posted
  virtual void UnregisterWindow();

  // Starts finding and hashing the files, with enabled_algorithms
  void Start();

  // To be called when the window gets WM_USER_HASH_EVENTS. Returns true once: when all files are finished, which
  // is when they are to be looked at.
  bool Process();

  // How much of what was found so far is hashed, of k_progress_resolution
  unsigned GetProgress() const;

  // Gives up on the files that are not hashed yet. They are finished nonetheless, as cancelled.
  void Cancel();

  const std::deque<FileList::File>& GetFiles() const;

  bool IsSumfile() const { return _files && _files->GetSumfileType() != -2; }

  // The directory is empty if the files have none in common
  std::pair<nt::Path, std::wstring> GetSumfileDefaultSavePathAndBaseName();

  Settings settings;
  // What the files are hashed with. Once they are finished this is what they were hashed with, which is more if
  // a sumfile is of something else.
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
