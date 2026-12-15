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

#include "Https.h"

#include "Localization.h"
#include "Utilities.h"

#include <Utf8.h>

#include <cstddef>
#include <expected>
#include <format>
#include <memory>
#include <string>
#include <string_view>

namespace {
  struct InternetCloser {
    static void operator()(HINTERNET handle) { WinHttpCloseHandle(handle); }
  };

  using InternetHandle = std::unique_ptr<void, InternetCloser>;

  // WinHTTP enables TLS 1.2 by default starting with Windows 8.1 (6.3).
  bool IsTls12EnabledByDefault() {
    RTL_OSVERSIONINFOW version{};
    version.dwOSVersionInfoSize = sizeof(version);
    RtlGetVersion(&version);
    return version.dwMajorVersion > 6 || (version.dwMajorVersion == 6 && version.dwMinorVersion >= 3);
  }

  InternetHandle OpenSession(const wchar_t* user_agent) {
    // Prefer automatic proxy (Win 8.1+) and fall back to default proxy on older Windows.
    static constexpr DWORD k_access_types[] = {WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY};
    for (const auto access_type : k_access_types) {
      InternetHandle session{WinHttpOpen(
        user_agent,
        access_type,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
      )};
      if (session) {
        if (!IsTls12EnabledByDefault()) {
          DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
          WinHttpSetOption(session.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
        }
        return session;
      }
    }
    return nullptr;
  }

  std::string Excerpt(std::string_view reply) {
    static constexpr size_t k_max_size = 512;
    return reply.size() > k_max_size ? std::format("{}...", reply.substr(0, k_max_size)) : std::string{reply};
  }

  std::unexpected<std::wstring> UserError(StringId string_id, std::wstring_view details) {
    return std::unexpected{std::format(L"{}\r\n\r\n{}", GetString(string_id), details)};
  }

  // Formats GetLastError(); location identifies which WinHTTP step failed.
  std::unexpected<std::wstring> NetworkError(DWORD location) {
    const auto error = GetLastError();
    return UserError(IDS_NET_FAILED, std::format(L"{} (0x{:08X}, {})", utl::ErrorToString(error), error, location));
  }
} // namespace

NetworkResult<std::string> DoHttps(const HttpRequest& request) {
  const auto session = OpenSession(request.user_agent);
  if (!session)
    return NetworkError(2);

  const InternetHandle connection{WinHttpConnect(
    session.get(),
    request.server_name,
    INTERNET_DEFAULT_HTTPS_PORT,
    0
  )};
  if (!connection)
    return NetworkError(3);

  const InternetHandle request_handle{WinHttpOpenRequest(
    connection.get(),
    request.method,
    request.uri,
    nullptr,
    WINHTTP_NO_REFERER,
    WINHTTP_DEFAULT_ACCEPT_TYPES,
    WINHTTP_FLAG_SECURE
  )};
  if (!request_handle)
    return NetworkError(4);

  const auto body_size = static_cast<DWORD>(request.body.size());
  if (!WinHttpSendRequest(request_handle.get(), request.headers, static_cast<DWORD>(-1L), const_cast<char*>(request.body.data()), body_size, body_size, 0))
    return NetworkError(5);

  if (!WinHttpReceiveResponse(request_handle.get(), nullptr))
    return NetworkError(6);

  DWORD http_code = 0;
  DWORD size = sizeof(http_code);
  if (!WinHttpQueryHeaders(
        request_handle.get(),
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &http_code,
        &size,
        WINHTTP_NO_HEADER_INDEX
      ))
    return NetworkError(7);

  std::string reply;
  while (true) {
    DWORD bytes_available = 0;
    if (!WinHttpQueryDataAvailable(request_handle.get(), &bytes_available))
      return NetworkError(8);
    if (bytes_available == 0)
      break;

    DWORD bytes_read = 0;
    const auto old_size = reply.size();
    reply.resize(old_size + bytes_available);
    if (!WinHttpReadData(request_handle.get(), reply.data() + old_size, bytes_available, &bytes_read))
      return NetworkError(8);
    reply.resize(old_size + bytes_read);
  }

  if (http_code != 200)
    return UserError(IDS_NET_SERVER_ERROR, std::format(L"HTTP {}: {}", http_code, Utf8ToWide(Excerpt(reply))));

  return reply;
}

std::unexpected<std::wstring> BadReply(std::string_view reply) {
  return UserError(IDS_NET_BAD_REPLY, Utf8ToWide(Excerpt(reply)));
}
