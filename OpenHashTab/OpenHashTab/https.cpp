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
#include "https.h"

#include "utl.h"

extern "C" NTSTATUS NTAPI RtlGetVersion(PRTL_OSVERSIONINFOW version);

static bool IsTls12EnabledByDefault() {
  RTL_OSVERSIONINFOW version{};
  version.dwOSVersionInfoSize = sizeof(version);
  RtlGetVersion(&version);
  return version.dwMajorVersion > 6 || (version.dwMajorVersion == 6 && version.dwMinorVersion >= 3);
}

static HINTERNET OpenSession(const wchar_t* user_agent) {
  static constexpr DWORD access_types[] = {WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY};
  for (const auto access_type : access_types) {
    const auto session = WinHttpOpen(
      user_agent,
      access_type,
      WINHTTP_NO_PROXY_NAME,
      WINHTTP_NO_PROXY_BYPASS,
      0
    );
    if (session) {
      if (!IsTls12EnabledByDefault()) {
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
      }
      return session;
    }
  }
  return nullptr;
}

std::string HTTPResult::BodyExcerpt() const {
  static constexpr size_t k_max_size = 512;
  return body.size() > k_max_size ? body.substr(0, k_max_size) + "..." : body;
}

static std::runtime_error UserError(UINT string_id, const std::wstring& details) {
  return std::runtime_error{utl::WideToUTF8((utl::GetString(string_id) + L"\r\n\r\n" + details).c_str())};
}

void HTTPResult::ThrowIfFailed() const {
  if (error_code)
    throw UserError(
      IDS_NET_FAILED,
      utl::FormatString(L"%s (0x%08X, %u)", utl::ErrorToString(error_code).c_str(), error_code, error_location)
    );

  if (http_code != 200)
    throw UserError(
      IDS_NET_SERVER_ERROR,
      utl::FormatString(L"HTTP %u: %s", http_code, utl::UTF8ToWide(BodyExcerpt().c_str()).c_str())
    );
}

void HTTPResult::ThrowBadReply() const {
  throw UserError(IDS_NET_BAD_REPLY, utl::UTF8ToWide(BodyExcerpt().c_str()));
}

HTTPResult DoHTTPS(const HTTPRequest& r) {
  HTTPResult result{};

  // Use WinHttpOpen to obtain a session handle.
  const auto session = OpenSession(r.user_agent);

  if (session) {
    // Specify an HTTP server.
    const auto connection = WinHttpConnect(
      session,
      r.server_name,
      INTERNET_DEFAULT_HTTPS_PORT,
      0
    );

    if (connection) {
      // Create an HTTP Request handle.
      const auto request = WinHttpOpenRequest(
        connection,
        r.method,
        r.uri,
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE
      );

      if (request) {
        // Send a Request.
        auto ret = WinHttpSendRequest(
          request,
          r.headers,
          static_cast<DWORD>(-1L),
          const_cast<LPVOID>(r.body),
          r.body_size,
          r.body_size,
          0
        );

        if (ret) {
          ret = WinHttpReceiveResponse(
            request,
            nullptr
          );

          if (ret) {
            DWORD http_code = 0;
            DWORD size = sizeof(http_code);
            ret = WinHttpQueryHeaders(
              request,
              WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
              WINHTTP_HEADER_NAME_BY_INDEX,
              &http_code,
              &size,
              WINHTTP_NO_HEADER_INDEX
            );

            if (ret) {
              DWORD bytes_available;
              std::string out;
              do {
                bytes_available = 0;
                ret = WinHttpQueryDataAvailable(
                  request,
                  &bytes_available
                );
                if (!ret) {
                  result.error_location = 8;
                  break;
                }

                if (bytes_available == 0) {
                  result.error_code = 0;
                  result.http_code = http_code;
                  result.body = std::move(out);
                  goto success;
                }

                DWORD bytes_read = 0;
                const auto old_size = out.size();
                out.resize(old_size + bytes_available);
                ret = WinHttpReadData(
                  request,
                  (LPVOID)(out.data() + old_size),
                  bytes_available,
                  &bytes_read
                );
                if (!ret) {
                  result.error_location = 8;
                  break;
                }
                out.resize(old_size + bytes_read);
              } while (true);

              result.error_code = GetLastError();

success:;
            } else {
              result.error_code = GetLastError();
              result.error_location = 7;
            }
          } else {
            result.error_code = GetLastError();
            result.error_location = 6;
          }
        } else {
          result.error_code = GetLastError();
          result.error_location = 5;
        }
        WinHttpCloseHandle(request);
      } else {
        result.error_code = GetLastError();
        result.error_location = 4;
      }
      WinHttpCloseHandle(connection);
    } else {
      result.error_code = GetLastError();
      result.error_location = 3;
    }
    WinHttpCloseHandle(session);
  } else {
    result.error_code = GetLastError();
    result.error_location = 2;
  }

  return result;
}
