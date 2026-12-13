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
  // Empty if the line had no filename.
  std::wstring name;
  std::vector<uint8_t> hash;
  // Algorithm index from the sumfile, or -1 if unspecified.
  int algorithm{-1};
};

using FileSumList = std::vector<FileSum>;

// Parses checksum file bytes into entries; returns empty if the file is not a valid sumfile.
// Lenient mode (for known sumfile extensions) skips unrecognized lines instead of failing.
FileSumList ParseSumFile(std::span<const uint8_t> data, bool lenient);
