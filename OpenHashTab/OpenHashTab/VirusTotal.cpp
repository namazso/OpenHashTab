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
#include <WindowsSupport.h>

#include "VirusTotal.h"

#include "Https.h"
#include "Localization.h"
#include "Settings.h"
#include "Utilities.h"

#include <Hex.h>
#include <Json.h>
#include <Utf8.h>

#include <expected>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>

// https://github.com/m417z/winbindex/blob/a22c6608f4e9115793ece1b9242691c4ac72ee26/data/upd04_get_virustotal_data.py#L52C1-L64

// The API checks this.
static constexpr auto k_user_agent = L"VirusTotal";

static constexpr auto k_uri =
  L"/partners/sysinternals/file-reports?\x0061\x0070\x0069\x006b\x0065\x0079="
  L"4e3202fdb"
  L"e953d628f"
  L"650229af5"
  L"b3eb49cd4"
  L"6b2d3bfe5"
  L"546ae3c5f"
  L"a48b554e0"
  L"c";

bool vt::CheckForTos(Settings& settings, HWND hwnd) {
  if (!settings.virustotal_tos) {
    const auto answer = MessageBoxW(
      hwnd,
      GetString(IDS_VT_TOS),
      GetString(IDS_VT_TOS_TITLE),
      MB_YESNO
    );

    if (answer == IDYES)
      settings.virustotal_tos.Set(true);
  }
  return settings.virustotal_tos;
}

static std::string EscapeJsonString(std::string_view text) {
  std::string escaped;
  escaped.reserve(text.size());
  for (const auto c : text) {
    if (c == '"' || c == '\\') {
      escaped += '\\';
      escaped += c;
    } else if (static_cast<unsigned char>(c) < 0x20) {
      std::format_to(std::back_inserter(escaped), "\\u{:04x}", static_cast<unsigned char>(c));
    } else {
      escaped += c;
    }
  }
  return escaped;
}

// Builds a JSON array in the format expected by VT's Sysinternals file-reports API.
std::string vt::MakeQuery(std::span<const FileList::File> files, HashAlgorithm::Id algorithm) {
  std::string query = "[";
  bool first = true;
  for (const auto& file : files) {
    if (file.error != ERROR_SUCCESS)
      continue;

    if (first)
      first = false;
    else
      query += ',';

    SYSTEMTIME created{};
    FileTimeToSystemTime(&file.creation_time, &created);

    std::format_to(
      std::back_inserter(query),
      R"({{
        "autostart_location": "",
        "autostart_entry": "",
        "hash": "{}",
        "image_path": "{}",
        "creation_datetime": "{:04}-{:02}-{:02} {:02}:{:02}:{:02}"
        }})",
      HashBytesToString<char>(file.digests[algorithm]),
      EscapeJsonString(WideToUtf8(file.name)),
      created.wYear,
      created.wMonth,
      created.wDay,
      created.wHour,
      created.wMinute,
      created.wSecond
    );
  }
  query += ']';
  return query;
}

NetworkResult<vt::Reports> vt::Query(std::string_view query) {
  const auto reply = DoHttps({
    .user_agent = k_user_agent,
    .server_name = L"www.virustotal.com",
    .method = L"POST",
    .uri = k_uri,
    .headers = L"Content-Type: application/json\r\n",
    .body = query,
  });
  if (!reply)
    return std::unexpected{reply.error()};

  Reports reports;
  std::string hash;
  Report current{};

  const auto item = sj::object(
    sj::member<"found">(sj::boolean(sj::into(current.found))),
    sj::member<"hash">(sj::string(sj::into(hash))),
    sj::optional_member<"permalink">(sj::nullable(sj::string(sj::into(current.permalink)))),
    sj::optional_member<"positives">(sj::nullable(sj::integer(sj::into(current.positives)))),
    sj::optional_member<"total">(sj::nullable(sj::integer(sj::into(current.total)))),
    [&] { reports.insert_or_assign(std::move(hash), std::exchange(current, {})); }
  );

  const auto shape = sj::object(
    sj::member<"data">(sj::array(item))
  );

  if (!sj::parse(*reply, shape))
    return BadReply(*reply);

  return reports;
}
