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

struct FileSum {
  // Empty if the sumfile does not say which file the hash is of
  std::wstring name;
  std::vector<uint8_t> hash;
  // Index of the algorithm that the sumfile says the hash is of, -1 if it does not say
  int algorithm{-1};
};

using FileSumList = std::vector<FileSum>;

// Returns error code if reading failed. If the file is not a sumfile or empty success is returned, but output is empty
//
// A lenient reading skips the lines it can make nothing of, which is for files that are known to be sumfiles by
// their name. Otherwise such a line means that the file is something else.
DWORD TryParseSumFile(HANDLE h, bool lenient, FileSumList& output);
