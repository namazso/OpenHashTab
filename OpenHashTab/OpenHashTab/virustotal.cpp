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

#include "FileHashTask.h"
#include "https.h"
#include "json.h"
#include "Settings.h"
#include "utl.h"

#include "virustotal_api.h"

bool vt::CheckForToS(Settings* settings, HWND hwnd) {
  if (!settings->virustotal_tos) {
    const auto answer = utl::FormattedMessageBox(
      hwnd,
      L"VirusTotal Terms of Service",
      MB_YESNO,
      L"The following data will be sent: file path, creation date, hash\r\n"
      L"You must agree to VirusTotal's terms of service to use this.\r\n"
      L"The ToS is available at https://www.virustotal.com/about/terms-of-service\r\n"
      L"Do you agree to the VirusTotal Terms of Service?"
    );

    if (answer == IDYES)
      settings->virustotal_tos.Set(true);
  }
  return settings->virustotal_tos;
}

static std::string EscapeJsonString(std::string_view str) {
  std::string escaped;
  escaped.reserve(str.size());
  for (const auto c : str) {
    if (c == '"' || c == '\\') {
      escaped += '\\';
      escaped += c;
    } else if (static_cast<unsigned char>(c) < 0x20) {
      escaped += utl::FormatString("\\u%04x", static_cast<unsigned>(c));
    } else {
      escaped += c;
    }
  }
  return escaped;
}

std::list<vt::Result> vt::Query(const std::list<FileHashTask*>& files, size_t algo) {
  std::string query_str;
  {
    std::stringstream query;
    query << "[";
    bool first = true;
    for (const auto& h : files) {
      if (h->GetError() != 0)
        continue;

      if (first)
        first = false;
      else
        query << ",";

      const auto hash = utl::HashBytesToString<char>(h->GetHashResult()[algo]);

      FILETIME ft{};
      GetFileTime(h->GetHandle(), &ft, nullptr, nullptr);
      SYSTEMTIME st{};
      FileTimeToSystemTime(&ft, &st);

      query << utl::FormatString(R"({
        "autostart_location": "",
        "autostart_entry": "",
        "hash": "%s",
        "image_path": "%s",
        "creation_datetime": "%04u-%02u-%02u %02u:%02u:%02u"
        })",
                                 hash.c_str(),
                                 EscapeJsonString(utl::WideToUTF8(h->GetDisplayName().c_str())).c_str(),
                                 st.wYear,
                                 st.wMonth,
                                 st.wDay,
                                 st.wHour,
                                 st.wMinute,
                                 st.wSecond);
    }
    query << "]";
    query_str = query.str();
  }

  HTTPRequest r{};
  r.user_agent = L"" VT_USERAGENT;
  r.server_name = L"www.virustotal.com";
  r.method = L"POST";
  r.uri = L"/partners/sysinternals/file-reports?\x0061\x0070\x0069\x006b\x0065\x0079=" VT_MAGICNUMBERS;
  r.headers = L"Content-Type: application/json\r\n";
  r.body = query_str.c_str();
  r.body_size = static_cast<DWORD>(query_str.size());

  const auto reply = DoHTTPS(r);

  if (reply.error_code)
    throw std::runtime_error(utl::FormatString(
      "Error %08X at %d: %s",
      reply.error_code,
      reply.error_location,
      utl::WideToUTF8(utl::ErrorToString(reply.error_code).c_str()).c_str()
    ));

  if (reply.http_code != 200)
    throw std::runtime_error(utl::FormatString(
      "HTTP Status %d received. Server says: %s",
      reply.http_code,
      reply.body.c_str()
    ));


  json_parser parser{reply.body.c_str()};
  const auto root = parser.root();

  if (!root)
    throw std::runtime_error(utl::FormatString(
      "JSON parse error. Body: %s",
      reply.body.c_str()
    ));

  const auto j_data = json_getProperty(root, "data");
  if (!j_data || json_getType(j_data) != JSON_ARRAY)
    throw std::runtime_error(utl::FormatString(
      "Malformed reply. Body: %s",
      reply.body.c_str()
    ));

  std::unordered_map<std::string, Result> result_map;
  for (auto j_child = json_getChild(j_data); j_child; j_child = json_getSibling(j_child)) {
    const auto j_found = json_getProperty(j_child, "found");
    const auto j_hash = json_getProperty(j_child, "hash");
    if (j_found && j_hash && json_getType(j_found) == JSON_BOOLEAN && json_getType(j_hash) == JSON_TEXT) {
      Result res{};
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
      result_map[json_getValue(j_hash)] = res;
    }
  }

  std::list<Result> result;
  for (const auto f : files) {
    const auto res = result_map.find(utl::HashBytesToString<char>(f->GetHashResult()[algo]));
    if (res != end(result_map)) {
      auto copy = res->second;
      copy.file = f;
      result.push_back(copy);
    }
  }

  return result;
}
