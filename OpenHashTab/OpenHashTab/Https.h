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
#include <expected>
#include <string>
#include <string_view>

struct HttpRequest {
  const wchar_t* user_agent;
  const wchar_t* server_name;
  const wchar_t* method;
  const wchar_t* uri;
  const wchar_t* headers;
  std::string_view body;
};

// Result of a network call, or a localized user-facing error message.
template <typename T>
using NetworkResult = std::expected<T, std::wstring>;

// Sends an HTTPS request and returns the response body (non-200 is an error).
NetworkResult<std::string> DoHttps(const HttpRequest& request);

// Formats an error for a malformed server response.
std::unexpected<std::wstring> BadReply(std::string_view reply);
