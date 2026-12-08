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

utl::Version utl::GetLatestVersion() {
  HTTPRequest r{};
  r.user_agent = L"OpenHashTab_Update_Checker";
  r.server_name = L"api.github.com";
  r.method = L"GET";
  r.uri = L"/repos/namazso/OpenHashTab/releases/latest";
  r.headers = L"Content-Type: application/json\r\nAccept: application/vnd.github.v3+json\r\n";

  const auto reply = DoHTTPS(r);

  reply.ThrowIfFailed();

  json_parser parser{reply.body.c_str()};
  const auto j_root = parser.root();

  if (!j_root)
    reply.ThrowBadReply();

  const json_t* j_tag;

  if (json_getType(j_root) != JSON_OBJ || !((j_tag = json_getProperty(j_root, "tag_name"))) || json_getType(j_tag) != JSON_TEXT)
    reply.ThrowBadReply();

  const auto ver = json_getValue(j_tag);
  Version v{};
  if (3 != sscanf_s(*ver == 'v' ? ver + 1 : ver, "%hu.%hu.%hu", &v.major, &v.minor, &v.patch))
    reply.ThrowBadReply();

  return v;
}
