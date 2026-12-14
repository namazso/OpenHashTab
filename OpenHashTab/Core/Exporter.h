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

#include <HashAlgorithm.h>

#include <array>
#include <ctime>
#include <optional>
#include <span>
#include <string>

struct ExportOptions {
  bool uppercase{};
  // Use LF instead of CRLF.
  bool lf{};
  // Use "  " instead of " *" separator.
  bool double_space{};
  bool forward_slashes{};
  // Include corz .hash comment lines in single-algorithm sumfiles.
  bool dot_hash{};
  // Prepend a generator banner comment.
  bool banner{};
  // Optional timestamp to include in the banner.
  std::optional<time_t> banner_date;
};

// Formats hashed file lists into checksum files (per-algorithm sumfiles, .hash, and SFV).
class Exporter {
protected:
  ~Exporter() = default;

  constexpr Exporter() = default;

public:
  [[nodiscard]] virtual const char* GetName() const = 0;
  [[nodiscard]] virtual const char* GetExtension() const = 0;
  virtual bool IsEnabled(const HashAlgorithm::Selection& algorithms) const = 0;
  // Formats all hashed files sorted by name.
  virtual std::string GetExportString(const ExportOptions& options, std::span<const FileList::File> files) const = 0;

  static constexpr auto k_count = HashAlgorithm::k_count + 2;
  static const std::array<const Exporter*, k_count> k_exporters;

  // Formats a single sumfile line for the given file and algorithm (no trailing newline).
  static std::string GetSumfileLine(const ExportOptions& options, const FileList::File& file, HashAlgorithm::Id algorithm);
};
