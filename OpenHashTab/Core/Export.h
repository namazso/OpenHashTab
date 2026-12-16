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

#include <cstdint>
#include <ctime>
#include <optional>
#include <span>
#include <string>
#include <vector>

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
  // Target directory; paths under it are made relative, others use full paths. Empty keeps file.name.
  nt::Path directory;
};

struct ExportFormat {
  enum class Kind : uint8_t {
    Sums,    // Single-algorithm sumfile (md5sum/sha256sum style)
    DotHash, // All algorithms in corz .hash format
    Sfv,     // SFV (filename followed by CRC32)
  };

  Kind kind{};
  // Only used for Kind::Sums.
  HashAlgorithm::Id algorithm{};

  [[nodiscard]] const char* GetName() const;
  // Default file extension (without leading dot).
  [[nodiscard]] const char* GetExtension() const;

  bool operator==(const ExportFormat&) const = default;
};

// Returns available export formats for the given algorithms, in display order.
[[nodiscard]] std::vector<ExportFormat> GetExportFormats(const HashAlgorithm::Selection& algorithms);

// True if at least one file has a digest for this format.
[[nodiscard]] bool CanExport(const ExportFormat& format, std::span<const FileList::File> files);

// Formats files that have a digest for this format, sorted by name.
[[nodiscard]] std::string Export(const ExportFormat& format, const ExportOptions& options, std::span<const FileList::File> files);

// Formats a single sumfile line (no trailing newline).
[[nodiscard]] std::string ExportLine(const ExportOptions& options, const FileList::File& file, HashAlgorithm::Id algorithm);
