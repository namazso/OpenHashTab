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
#include <HashAlgorithm.h>
#include <NtFile.h>

struct FileList {
  // -2: not sumfile
  // -1: unknown sumfile
  // 0+: a sumfile belonging to the algorithm given
  //
  // If the main file is a sumfile of a hash format we don't have enabled we want to enable it for this session.
  int sumfile_type{-2};

  // The directory that all of the files are in. Empty if there is none, as for files of more than one drive.
  nt::Path base;

  struct ExpectedHash {
    std::vector<uint8_t> hash;

    // Index of the algorithm that the sumfile says the hash is of. If it is -1 the sumfile does not say, and we'll
    // try to figure out which algorithm the hash belongs to.
    int algorithm{-1};
  };

  struct File {
    // What the file is shown as: its path relative to base, or its Win32 path if it is not below that
    std::wstring name;

    std::list<ExpectedHash> expected_hashes;

    // Open for reading that does not wait for the data, unless the status is why it could not be opened
    nt::Handle handle;
    NTSTATUS status{STATUS_SUCCESS};
  };

  std::list<File> files;
};

struct FileListOptions {
  // Take what the sumfiles next to a file have for it as its expected hashes
  bool look_for_sumfiles{};

  // List a sumfile as well as the files that it lists
  bool hash_sumfile_too{};
};

// The files to hash for the paths that were asked for: the files among them and all that is in the directories among
// them, or the files that it lists if it is a single sumfile.
FileList ListFiles(const std::list<nt::Path>& paths, const FileListOptions& options, const HashAlgorithm::Selection& algorithms);
