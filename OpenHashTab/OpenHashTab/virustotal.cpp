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
#include "virustotal.h"

#include "https.h"
#include "Localization.h"
#include "Settings.h"
#include "utl.h"
#include "virustotal_api.h"

#include <Hex.h>
#include <Json.h>
#include <Utf8.h>

bool vt::CheckForToS(Settings& settings, HWND hwnd) {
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

static std::string EscapeJsonString(std::string_view str) {
  std::string escaped;
  escaped.reserve(str.size());
  for (const auto c : str) {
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
std::string vt::MakeQuery(std::span<const FileList::File> files, HashAlgorithm::Id algo) {
  std::string query = "[";
  bool first = true;
  for (const auto& file : files) {
    if (file.error != ERROR_SUCCESS)
      continue;

    if (first)
      first = false;
    else
      query += ',';

    SYSTEMTIME st{};
    FileTimeToSystemTime(&file.creation_time, &st);

    std::format_to(
      std::back_inserter(query),
      R"({{
        "autostart_location": "",
        "autostart_entry": "",
        "hash": "{}",
        "image_path": "{}",
        "creation_datetime": "{:04}-{:02}-{:02} {:02}:{:02}:{:02}"
        }})",
      HashBytesToString<char>(file.digests[algo]),
      EscapeJsonString(WideToUTF8(file.name)),
      st.wYear,
      st.wMonth,
      st.wDay,
      st.wHour,
      st.wMinute,
      st.wSecond
    );
  }
  query += ']';
  return query;
}

NetworkResult<vt::Reports> vt::Query(std::string_view query) {
  const auto reply = DoHTTPS({
    .user_agent = L"" VT_USERAGENT,
    .server_name = L"www.virustotal.com",
    .method = L"POST",
    .uri = L"/partners/sysinternals/file-reports?\x0061\x0070\x0069\x006b\x0065\x0079=" VT_MAGICNUMBERS,
    .headers = L"Content-Type: application/json\r\n",
    .body = query,
  });
  if (!reply)
    return std::unexpected{reply.error()};

  Reports reports;
  std::string hash;
  Report cur{};

  const auto item = sj::object(
    sj::member<"found">(sj::boolean(sj::into(cur.found))),
    sj::member<"hash">(sj::string(sj::into(hash))),
    sj::optional_member<"permalink">(sj::nullable(sj::string(sj::into(cur.permalink)))),
    sj::optional_member<"positives">(sj::nullable(sj::integer(sj::into(cur.positives)))),
    sj::optional_member<"total">(sj::nullable(sj::integer(sj::into(cur.total)))),
    [&] { reports.insert_or_assign(std::move(hash), std::exchange(cur, {})); }
  );

  const auto shape = sj::object(
    sj::member<"data">(sj::array(item))
  );

  if (!sj::parse(*reply, shape))
    return BadReply(*reply);

  return reports;
}
