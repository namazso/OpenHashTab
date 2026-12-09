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
#include <Hasher.h>

#include "Settings.h"

struct ProcessedFileList {
  // -2: not sumfile
  // -1: unknown sumfile
  // 0+: a sumfile belonging to the algorithm given
  //
  // If the main file is a sumfile of a hash format we don't have enabled we want to enable it for this session.
  int sumfile_type{-2};

  // A Win32 path to a directory that supposedly contains all files hashed. Ends with a slash.
  std::wstring base_path;

  struct ExpectedHash {
    std::vector<uint8_t> hash;

    // Index of the algorithm that the sumfile says the hash is of. If it is -1 the sumfile does not say, and we'll
    // try to figure out which algorithm the hash belongs to.
    int algorithm{-1};
  };

  struct FileInfo {
    // Path relative to base_path, absolute if base_path is not root for the file
    std::wstring relative_path;

    std::list<ExpectedHash> expected_hashes;
  };

  // Files to hash, keyed by normalized path
  std::unordered_map<std::wstring, FileInfo> files;
};

ProcessedFileList ProcessEverything(std::list<std::wstring> list, const Settings* settings, const LegacyHashAlgorithm::Selection& algorithms);
