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
#include "utl.h"

#include "https.h"
#include "json.h"

// Parses a release tag like "v1.2.3" (ignoring any suffix after the patch number).
static std::optional<utl::Version> ParseVersion(std::string_view tag) {
  if (tag.starts_with('v'))
    tag.remove_prefix(1);
  utl::Version version;
  auto next = tag.data();
  const auto end = tag.data() + tag.size();
  for (const auto part : {&version.major, &version.minor, &version.patch}) {
    if (part != &version.major && (next == end || *next++ != '.'))
      return std::nullopt;
    const auto [rest, error] = std::from_chars(next, end, *part);
    if (error != std::errc{})
      return std::nullopt;
    next = rest;
  }
  return version;
}

utl::Version utl::GetLatestVersion() {
  const auto reply = DoHTTPS({
    .user_agent = L"OpenHashTab_Update_Checker",
    .server_name = L"api.github.com",
    .method = L"GET",
    .uri = L"/repos/namazso/OpenHashTab/releases/latest",
    .headers = L"Content-Type: application/json\r\nAccept: application/vnd.github.v3+json\r\n",
    .body = {},
  });

  const json_parser parser{reply};
  const auto j_root = parser.root();
  const auto j_tag = j_root && json_getType(j_root) == JSON_OBJ ? json_getProperty(j_root, "tag_name") : nullptr;
  if (!j_tag || json_getType(j_tag) != JSON_TEXT)
    ThrowBadReply(reply);

  const auto version = ParseVersion(json_getValue(j_tag));
  if (!version)
    ThrowBadReply(reply);
  return *version;
}
