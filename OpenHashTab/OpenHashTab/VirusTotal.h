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
#include "Https.h"

#include <FileList.h>

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

struct Settings;

namespace vt {
  bool CheckForTos(Settings& settings, HWND hwnd);

  struct Report {
    std::string permalink;
    int positives{};
    int total{};
    bool found{};
  };

  using Reports = std::unordered_map<std::string, Report>;

  std::string MakeQuery(std::span<const FileList::File> files, HashAlgorithm::Id algorithm);

  NetworkResult<Reports> Query(std::string_view query);
} // namespace vt
