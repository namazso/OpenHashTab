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
#include "json.h"
#include "Settings.h"
#include "utl.h"

#include "virustotal_api.h"

bool vt::CheckForToS(Settings& settings, HWND hwnd) {
  if (!settings.virustotal_tos) {
    const auto answer = MessageBoxW(
      hwnd,
      utl::GetString(IDS_VT_TOS).c_str(),
      utl::GetString(IDS_VT_TOS_TITLE).c_str(),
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
std::string vt::MakeQuery(std::span<const FileList::File* const> files, size_t algo) {
  std::string query = "[";
  bool first = true;
  for (const auto h : files) {
    if (h->GetError() != ERROR_SUCCESS)
      continue;

    if (first)
      first = false;
    else
      query += ',';

    const auto ft = h->GetCreationTime();
    SYSTEMTIME st{};
    FileTimeToSystemTime(&ft, &st);

    std::format_to(
      std::back_inserter(query),
      R"({{
        "autostart_location": "",
        "autostart_entry": "",
        "hash": "{}",
        "image_path": "{}",
        "creation_datetime": "{:04}-{:02}-{:02} {:02}:{:02}:{:02}"
        }})",
      utl::HashBytesToString<char>(h->GetHash(algo)),
      EscapeJsonString(utl::WideToUTF8(h->GetDisplayName())),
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

vt::Reports vt::Query(std::string_view query) {
  const auto reply = DoHTTPS({
    .user_agent = L"" VT_USERAGENT,
    .server_name = L"www.virustotal.com",
    .method = L"POST",
    .uri = L"/partners/sysinternals/file-reports?\x0061\x0070\x0069\x006b\x0065\x0079=" VT_MAGICNUMBERS,
    .headers = L"Content-Type: application/json\r\n",
    .body = query,
  });

  const json_parser parser{reply};
  const auto root = parser.root();

  if (!root)
    ThrowBadReply(reply);

  const auto j_data = json_getProperty(root, "data");
  if (!j_data || json_getType(j_data) != JSON_ARRAY)
    ThrowBadReply(reply);

  Reports reports;
  for (auto j_child = json_getChild(j_data); j_child; j_child = json_getSibling(j_child)) {
    if (json_getType(j_child) != JSON_OBJ)
      continue;
    const auto j_found = json_getProperty(j_child, "found");
    const auto j_hash = json_getProperty(j_child, "hash");
    if (j_found && j_hash && json_getType(j_found) == JSON_BOOLEAN && json_getType(j_hash) == JSON_TEXT) {
      Report res{};
      if (json_getBoolean(j_found)) {
        res.found = true;
        const auto j_permalink = json_getProperty(j_child, "permalink");
        const auto j_positives = json_getProperty(j_child, "positives");
        const auto j_total = json_getProperty(j_child, "total");

        if (j_permalink && json_getType(j_permalink) == JSON_TEXT)
          res.permalink = json_getValue(j_permalink);
        if (j_positives && json_getType(j_positives) == JSON_INTEGER)
          res.positives = static_cast<int>(json_getInteger(j_positives));
        if (j_total && json_getType(j_total) == JSON_INTEGER)
          res.total = static_cast<int>(json_getInteger(j_total));
      }
      reports[json_getValue(j_hash)] = res;
    }
  }

  return reports;
}
