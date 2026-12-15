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

#include "UpdateCheck.h"

#include "Https.h"

#include <Json.h>

#include <charconv>
#include <expected>
#include <optional>
#include <string_view>
#include <system_error>

// Parses a release tag like "v1.2.3" (ignoring any suffix after the patch number).
static std::optional<Version> ParseVersion(std::string_view tag) {
  if (tag.starts_with('v'))
    tag.remove_prefix(1);
  Version version;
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

NetworkResult<Version> GetLatestVersion() {
  const auto reply = DoHttps({
    .user_agent = L"OpenHashTab_Update_Checker",
    .server_name = L"api.github.com",
    .method = L"GET",
    .uri = L"/repos/namazso/OpenHashTab/releases/latest",
    .headers = L"Content-Type: application/json\r\nAccept: application/vnd.github.v3+json\r\n",
    .body = {},
  });
  if (!reply)
    return std::unexpected{reply.error()};

  std::optional<Version> version;
  const auto shape = sj::object(
    sj::member<"tag_name">(sj::string([&](std::string_view tag) { version = ParseVersion(tag); }))
  );
  if (!sj::parse(*reply, shape) || !version)
    return BadReply(*reply);
  return *version;
}
