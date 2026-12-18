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

#include "Utilities.h"

#include "Localization.h"

#include <NtFile.h>

#include <algorithm>
#include <cstddef>
#include <cwchar>
#include <format>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>

// Pin this DLL while threadpool callbacks run so COM doesn't unload it underneath them.
PTP_CALLBACK_ENVIRON utl::GetCallbackEnvironment() {
  static TP_CALLBACK_ENVIRON environment = [] {
    TP_CALLBACK_ENVIRON library_environment;
    InitializeThreadpoolEnvironment(&library_environment);
    SetThreadpoolCallbackLibrary(&library_environment, GetInstance());
    return library_environment;
  }();
  return &environment;
}

void utl::ErrorMessageBox(HWND hwnd, StringId string_id, DWORD error) {
  const auto text = std::format(L"{}\r\n\r\n{} (0x{:08X})", GetString(string_id), ErrorToString(error), error);
  MessageBoxW(hwnd, text.c_str(), GetString(IDS_ERROR), MB_ICONERROR | MB_OK);
}

std::wstring utl::GetWindowTextString(HWND hwnd) {
  SetLastError(0);
  const auto length = GetWindowTextLengthW(hwnd);
  // GetWindowTextLengthW returns 0 both for empty text and on error.
  if (length == 0 && GetLastError() != 0)
    return {};
  std::wstring text;
  // GetWindowTextLengthW is an upper bound; size includes the null terminator.
  text.resize_and_overwrite(static_cast<size_t>(length) + 1, [hwnd](wchar_t* buffer, size_t size) {
    return GetWindowTextW(hwnd, buffer, static_cast<int>(size));
  });
  return text;
}

static long FloorIconSize(long size) {
  static constexpr long k_icon_sizes[] = {256, 192, 128, 96, 64, 48, 40, 32, 24, 20, 16};
  for (auto icon_size : k_icon_sizes)
    if (size >= icon_size) {
      size = icon_size;
      break;
    }
  return size;
}

utl::UniqueIcon utl::SetIconButton(HWND button, int resource) {
  RECT rect{};
  GetWindowRect(button, &rect);
  const auto max_raw = std::min(rect.right - rect.left, rect.bottom - rect.top);
  const auto max = FloorIconSize(max_raw * 3 / 4);

  const auto icon = LoadImageW(
    GetInstance(),
    MAKEINTRESOURCEW(resource),
    IMAGE_ICON,
    max,
    max,
    LR_DEFAULTCOLOR
  );

  SendMessageW(button, BM_SETIMAGE, (WPARAM)IMAGE_ICON, (LPARAM)icon);
  return UniqueIcon{static_cast<HICON>(icon)};
}

utl::UniqueBitmap utl::LoadMenuBitmap(int resource) {
  const auto width = GetSystemMetrics(SM_CXSMICON);
  const auto height = GetSystemMetrics(SM_CYSMICON);
  const UniqueIcon icon{static_cast<HICON>(LoadImageW(
    GetInstance(),
    MAKEINTRESOURCEW(resource),
    IMAGE_ICON,
    width,
    height,
    LR_DEFAULTCOLOR
  ))};

  // Menus need a 32-bit premultiplied-alpha bitmap for transparency, which
  // DrawIconEx produces on a blank DIB section.
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(info.bmiHeader);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* bits;
  UniqueBitmap bitmap{CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0)};

  const auto dc = CreateCompatibleDC(nullptr);
  const auto previous = SelectObject(dc, bitmap.get());
  DrawIconEx(dc, 0, 0, icon.get(), width, height, 0, nullptr, DI_NORMAL);
  SelectObject(dc, previous);
  DeleteDC(dc);
  return bitmap;
}

HWND utl::AddTextTooltips(HWND owner, std::initializer_list<HWND> controls) {
  // Destroyed automatically with its owner.
  const auto tooltips = CreateWindowExW(
    0,
    TOOLTIPS_CLASSW,
    nullptr,
    WS_POPUP | TTS_ALWAYSTIP,
    CW_USEDEFAULT,
    CW_USEDEFAULT,
    CW_USEDEFAULT,
    CW_USEDEFAULT,
    owner,
    nullptr,
    GetInstance(),
    nullptr
  );

  for (const auto control : controls) {
    auto text = GetWindowTextString(control);
    TOOLINFOW tool{};
    tool.cbSize = sizeof(tool);
    tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    tool.hwnd = owner;
    tool.uId = reinterpret_cast<UINT_PTR>(control);
    tool.lpszText = text.data();
    SendMessageW(tooltips, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
  }
  return tooltips;
}

DWORD utl::SetClipboardText(HWND hwnd, std::wstring_view text) {
  struct GlobalDeleter {
    static void operator()(HGLOBAL memory) { GlobalFree(memory); }
  };

  std::unique_ptr<void, GlobalDeleter> memory{GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t))};
  if (!memory)
    return GetLastError();

  const auto buffer = static_cast<wchar_t*>(GlobalLock(memory.get()));
  if (!buffer)
    return GetLastError();
  *std::copy(text.begin(), text.end(), buffer) = 0;
  GlobalUnlock(memory.get());

  if (!OpenClipboard(hwnd))
    return GetLastError();

  DWORD error = ERROR_SUCCESS;
  if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory.get()))
    (void)memory.release();
  else
    error = GetLastError();

  CloseClipboard();
  return error;
}

std::wstring utl::GetClipboardText(HWND hwnd) {
  std::wstring text;
  if (OpenClipboard(hwnd)) {
    const auto data = GetClipboardData(CF_UNICODETEXT);
    if (data) {
      const auto locked = static_cast<LPCWSTR>(GlobalLock(data));

      if (locked) {
        text = locked;
        GlobalUnlock(data);
      }
    }

    CloseClipboard();
  }

  return text;
}

nt::Path utl::SaveDialog(HWND hwnd, const nt::Path& directory, const wchar_t* default_name) {
  static constexpr auto k_size = UNICODE_STRING_MAX_CHARS + 1;
  const auto name = std::make_unique<wchar_t[]>(k_size);
  wcsncpy_s(name.get(), k_size, default_name, _TRUNCATE);

  const auto initial_directory = directory.ToWin32();

  OPENFILENAME dialog{};
  dialog.lStructSize = sizeof(OPENFILENAME);
  dialog.hwndOwner = hwnd;
  dialog.lpstrFile = name.get();
  dialog.nMaxFile = k_size;
  dialog.lpstrInitialDir = initial_directory.c_str();
  dialog.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
  if (!GetSaveFileNameW(&dialog)) {
    const auto error = CommDlgExtendedError();
    // CommDlgExtendedError() == 0 means the user cancelled.
    if (error)
      ErrorMessageBox(hwnd, IDS_SAVE_FAILED, error);
    return {};
  }
  // Keep static analysis happy about null termination.
  name[k_size - 1] = 0;

  nt::Path path;
  if (const auto status = nt::Path::FromWin32(name.get(), path); !NT_SUCCESS(status))
    ErrorMessageBox(hwnd, IDS_SAVE_FAILED, RtlNtStatusToDosError(status));
  return path;
}

std::wstring utl::ErrorToString(DWORD error) {
  std::wstring message{};

  HMODULE source = nullptr;
  DWORD flags = FORMAT_MESSAGE_IGNORE_INSERTS;
  if (error >= WINHTTP_ERROR_BASE && error < WINHTTP_ERROR_BASE + 1000) {
    source = GetModuleHandleW(L"winhttp");
    flags |= FORMAT_MESSAGE_FROM_HMODULE;
  } else {
    flags |= FORMAT_MESSAGE_FROM_SYSTEM;
  }

  // FormatMessageW: "This buffer cannot be larger than 64K bytes."
  message.resize_and_overwrite(64 * 1024 / sizeof(wchar_t), [&](wchar_t* buffer, size_t size) {
    return FormatMessageW(
      flags,
      source,
      error,
      0,
      buffer,
      static_cast<DWORD>(size),
      nullptr
    );
  });
  const auto last = message.find_last_not_of(L"\r\n");
  if (last != std::wstring::npos)
    message.resize(last + 1);
  return message;
}

void utl::OpenLink(HWND hwnd, const wchar_t* url) {
  // Only allow https since URLs can be untrusted and ShellExecute can launch programs.
  PARSEDURLW parsed{};
  parsed.cbSize = sizeof(parsed);
  if (SUCCEEDED(ParseURLW(url, &parsed)) && parsed.nScheme == URL_SCHEME_HTTPS)
    ShellExecuteW(hwnd, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
}

std::span<const std::byte> utl::GetResource(LPCWSTR name, LPCWSTR type) {
  const auto resource = FindResourceW(GetInstance(), name, type);
  if (!resource)
    return {};
  const auto loaded = LoadResource(GetInstance(), resource);
  const auto data = loaded ? static_cast<const std::byte*>(LockResource(loaded)) : nullptr;
  if (!data)
    return {};
  return {data, SizeofResource(GetInstance(), resource)};
}

utl::UniqueFont utl::GetDpiScaledFont(const wchar_t* face_name) {
  NONCLIENTMETRICS metrics;
  metrics.cbSize = sizeof(metrics);
  SystemParametersInfoW(
    SPI_GETNONCLIENTMETRICS,
    0,
    &metrics,
    0
  );
  auto font = metrics.lfStatusFont;
  if (face_name) {
    wcscpy_s(font.lfFaceName, face_name);
  }
  return {CreateFontIndirectW(&font), {}};
}

void utl::SetFontForChildren(HWND hwnd, HFONT font) {
  for (auto child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    SetWindowFont(child, font, TRUE);
}

static int GetDpi(HWND hwnd) {
  const auto dc = GetDC(hwnd);
  const auto dpi = GetDeviceCaps(dc, LOGPIXELSY);
  ReleaseDC(hwnd, dc);
  return dpi;
}

int utl::GetDpiScaledPixels(HWND hwnd, int pixels) {
  return MulDiv(pixels, GetDpi(hwnd), 96);
}

int utl::GetDpiUnscaledPixels(HWND hwnd, int pixels) {
  return MulDiv(pixels, 96, GetDpi(hwnd));
}
