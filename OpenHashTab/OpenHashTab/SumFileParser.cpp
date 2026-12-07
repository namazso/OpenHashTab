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
#include "SumFileParser.h"

#include "base64.h"
#include "utl.h"
#include <Hasher.h>

static auto k_regex_hex = ctre::match<R"((?:XXH3_)?+([0-9a-fA-F]{8,512}) [ \*](.++))">;
static auto k_regex_b64 = ctre::match<R"(([0-9a-zA-Z=+\/,\-_]{6,512}) [ \*](.++))">;

static constexpr std::string_view k_blanks = "\t\f\v ";
static constexpr size_t k_sfv_hash_length = 8;

static std::pair<std::string_view, std::string_view> SplitSfvLine(std::string_view line) {
  const auto hash_end = line.find_last_not_of(k_blanks);
  if (hash_end == std::string_view::npos)
    return {};
  const auto separator = line.find_last_of(k_blanks, hash_end);
  if (separator == std::string_view::npos || hash_end - separator != k_sfv_hash_length)
    return {};
  const auto file_end = line.find_last_not_of(k_blanks, separator);
  if (file_end == std::string_view::npos)
    return {};
  return {line.substr(0, file_end + 1), line.substr(separator + 1, k_sfv_hash_length)};
}

static std::optional<std::string> UnescapeFileName(std::string_view escaped) {
  std::string file;
  file.reserve(escaped.size());
  for (auto it = escaped.begin(); it != escaped.end(); ++it) {
    if (*it != '\\') {
      file += *it;
      continue;
    }
    if (++it == escaped.end())
      return std::nullopt;
    switch (*it) {
    case '\\':
      file += '\\';
      break;
    case 'n':
      file += '\n';
      break;
    case 'r':
      file += '\r';
      break;
    default:
      return std::nullopt;
    }
  }
  return file;
}

class SumFileParser2 {
  enum class CommentStyle {
    Unknown,
    Semicolon,
    Hash
  } _comment{CommentStyle::Unknown};

  enum class HashStyle {
    Unknown,
    Hex,
    Sfv,
    Base64
  } _hash{HashStyle::Unknown};

  bool AddFile(std::string_view file, bool escaped, std::vector<uint8_t> hash) {
    if (!escaped) {
      files.emplace_back(file, std::move(hash));
      return true;
    }
    auto unescaped = UnescapeFileName(file);
    if (!unescaped)
      return false;
    files.emplace_back(std::move(*unescaped), std::move(hash));
    return true;
  }

public:
  FileSumList files{};

  bool ProcessLine(std::string_view sv) {
    if (sv.find_first_not_of("\r\n\t\f\v ") == std::string_view::npos)
      return true; // empty line

    if ((_comment == CommentStyle::Unknown || _comment == CommentStyle::Hash) && sv[0] == L'#') {
      _comment = CommentStyle::Hash;
      return true;
    }

    if ((_comment == CommentStyle::Unknown || _comment == CommentStyle::Semicolon) && sv[0] == L';') {
      _comment = CommentStyle::Semicolon;
      return true;
    }

    const auto escaped = sv[0] == '\\';
    const auto line = escaped ? sv.substr(1) : sv;

    if ((_hash == HashStyle::Unknown || _hash == HashStyle::Hex)) {
      if (auto [whole, hash_str, file] = k_regex_hex(line); whole) {
        _hash = HashStyle::Hex;
        auto hash = utl::HashStringToBytes(std::string_view{hash_str});
        if (!hash.empty() && AddFile(file.to_view(), escaped, std::move(hash)))
          return true;
      }
    }

    if ((_hash == HashStyle::Unknown || _hash == HashStyle::Sfv)) {
      if (const auto [file, hash_str] = SplitSfvLine(sv); !file.empty()) {
        auto hash = utl::HashStringToBytes(hash_str);
        if (!hash.empty()) {
          _hash = HashStyle::Sfv;
          files.emplace_back(file, std::move(hash));
          return true;
        }
      }
    }

    if ((_hash == HashStyle::Unknown || _hash == HashStyle::Base64)) {
      if (auto [whole, hash_match, file] = k_regex_b64(line); whole) {
        _hash = HashStyle::Base64;
        const auto hash_str = std::string(hash_match);
        auto hash = b64::decode(hash_str.c_str(), hash_str.size());
        if (!hash.empty() && AddFile(file.to_view(), escaped, std::move(hash)))
          return true;
      }
    }

    return false;
  }

  bool ProcessLine(std::wstring_view sv) {
    std::string utf8(sv.size() * 3, '\0');
    const auto size = WideCharToMultiByte(CP_UTF8, 0, sv.data(), static_cast<int>(sv.size()), utf8.data(), static_cast<int>(utf8.size()), nullptr, nullptr);
    utf8.resize(static_cast<size_t>(size));
    return ProcessLine(std::string_view{utf8});
  }
};

static bool IsUtf8(const std::string& str) {
  return str.empty() || 0 != MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str.data(), static_cast<int>(str.size()), nullptr, 0);
}

static std::string AnsiToUtf8(const std::string& str) {
  std::wstring wide(str.size(), L'\0');
  const auto size = MultiByteToWideChar(CP_ACP, 0, str.data(), static_cast<int>(str.size()), wide.data(), static_cast<int>(wide.size()));
  wide.resize(static_cast<size_t>(size));
  return utl::WideToUTF8(wide.c_str());
}

template <typename Char>
static FileSumList ParseSumFileText(std::basic_string_view<Char> text) {
  static constexpr Char k_whitespace[] = {'\r', '\n', '\t', '\f', '\v', ' ', '\0'};
  static constexpr size_t k_max_line_length = 0x20000;

  // special handling files with only a single hash in them
  if (text.size() <= LegacyHashAlgorithm::k_max_size * 2 * 2) // longest hash, hexed, and extra for newlines / spaces
  {
    const auto nwfirst = text.find_first_not_of(k_whitespace);
    if (nwfirst != text.npos) {
      const auto nwlast = text.find_last_not_of(k_whitespace);
      auto hash = utl::HashStringToBytes(text.substr(nwfirst, nwlast + 1 - nwfirst));
      if (!hash.empty()) {
        FileSumList files;
        files.emplace_back(std::string{}, std::move(hash));
        return files;
      }
    }
  }

  SumFileParser2 sfp;
  for (auto it = text.begin(); it != text.end();) {
    // for CRLF we just accidentally interpret an extra empty line, which is valid in all formats
    const auto newline = std::find_if(it, text.end(), [](Char c) { return c == '\n' || c == '\r'; });
    // skip empty line
    if (newline == it) {
      ++it;
      continue;
    }

    const std::basic_string_view<Char> line{it, newline};
    if (line.size() > k_max_line_length || !sfp.ProcessLine(line))
      return {};

    it = newline;
  }

  for (auto& file : sfp.files) {
    if (!IsUtf8(file.first))
      file.first = AnsiToUtf8(file.first);
    if (!file.first.empty() && utl::UTF8ToWide(file.first.c_str()).empty())
      return {};
  }

  return std::move(sfp.files);
}

static FileSumList ParseSumFileContent(std::string_view content) {
  if (content.starts_with("\xFF\xFE")) {
    content.remove_prefix(2);
    return ParseSumFileText(std::wstring_view{reinterpret_cast<const wchar_t*>(content.data()), content.size() / sizeof(wchar_t)});
  }

  // skip UTF-8 BOM if any
  if (content.starts_with("\xEF\xBB\xBF"))
    content.remove_prefix(3);

  return ParseSumFileText(content);
}

// Returns error code if reading failed. If the file is not a sumfile or empty success is returned, but output is empty
DWORD TryParseSumFile(HANDLE h, FileSumList& output) {
  static constexpr auto k_min_sumfile_size = 6; // 6 bytes for base64 CRC

  output.clear();

  BY_HANDLE_FILE_INFORMATION fi;
  if (!GetFileInformationByHandle(h, &fi))
    return GetLastError();

  if (fi.nFileSizeHigh > 0 || fi.nFileSizeLow < k_min_sumfile_size)
    return ERROR_SUCCESS;

  const auto size = static_cast<size_t>(fi.nFileSizeLow);
  const auto mapping = CreateFileMappingW(
    h,
    nullptr,
    PAGE_READONLY,
    0,
    0,
    nullptr
  );

  if (!mapping)
    return GetLastError();

  const auto address = MapViewOfFile(
    mapping,
    FILE_MAP_READ,
    0,
    0,
    0
  );

  if (!address) {
    const auto error = GetLastError();
    CloseHandle(mapping);
    return error;
  }

  output = ParseSumFileContent({static_cast<const char*>(address), size});

  UnmapViewOfFile(address);
  CloseHandle(mapping);

  return ERROR_SUCCESS;
}
