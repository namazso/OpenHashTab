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

#include "Settings.h"

namespace {
  struct Locale {
    // A Windows language name, like "en-US" or the neutral "en"
    const wchar_t* name;
    // Returns nullptr for a string the locale does not have
    const wchar_t* (*string)(UINT id);
  };

// k_locales, generated from ../Localization/strings.json. The first one is en, which has every string.
#include <Localization.inc>

  using LocaleList = std::array<const Locale*, std::size(k_locales)>;

  // Not a constant expression unless the string is a format string for the arguments in every locale that has it
  template <typename... Args>
  consteval bool IsFormatStringFor(UINT id) {
    for (const auto& locale : k_locales)
      if (const auto text = locale.string(id))
        (void)std::wformat_string<Args...>{text};
    return true;
  }

  // The strings that utl::FormatString is called with, and what with. A translation that does not take the
  // arguments fails the build here rather than throwing when it is shown.
  static_assert(IsFormatStringFor<std::wstring, unsigned>(IDS_SUMMARY_LINE));
  static_assert(IsFormatStringFor<uint16_t, uint16_t, uint16_t>(IDS_UPDATE_AVAILABLE));
} // namespace

// The language names to look for strings under, best first.
static std::vector<std::wstring> PreferredLanguages() {
  std::vector<std::wstring> languages;

  // Windows puts the parents of each language it lists right after it, so do the same for the override. The
  // chain normally ends at the invariant locale, whose name is empty, but a custom locale may loop instead.
  auto name = detail::GetSettingString("LanguageOverride");
  while (!name.empty() && !std::ranges::contains(languages, name)) {
    languages.push_back(name);
    wchar_t parent[LOCALE_NAME_MAX_LENGTH];
    if (!GetLocaleInfoEx(name.c_str(), LOCALE_SPARENT, parent, static_cast<int>(std::size(parent))))
      break;
    name = parent;
  }

  // With both fallback flags this is the list the resource loader goes through, neutral languages included.
  constexpr DWORD flags = MUI_LANGUAGE_NAME | MUI_MERGE_USER_FALLBACK | MUI_MERGE_SYSTEM_FALLBACK;
  ULONG count = 0;
  ULONG size = 0;
  if (GetThreadPreferredUILanguages(flags, &count, nullptr, &size)) {
    std::wstring buffer(size, L'\0');
    if (GetThreadPreferredUILanguages(flags, &count, buffer.data(), &size))
      for (auto language = buffer.c_str(); *language; language += wcslen(language) + 1)
        languages.emplace_back(language);
  }

  return languages;
}

// The locales to take strings from, best first. Only names Windows asks for are matched, the way the resource
// loader does it: a regional variant gets the strings of its neutral language, never those of another region.
static LocaleList PickLocales() {
  LocaleList picked{};
  auto end = picked.begin();
  const auto pick = [&](const Locale& locale) {
    if (!std::ranges::contains(picked.begin(), end, &locale))
      *end++ = &locale;
  };

  for (const auto& language : PreferredLanguages())
    for (const auto& locale : k_locales)
      if (_wcsicmp(language.c_str(), locale.name) == 0)
        pick(locale);
  pick(k_locales[0]);

  return picked;
}

PTP_CALLBACK_ENVIRON utl::GetCallbackEnvironment() {
  static TP_CALLBACK_ENVIRON environment = [] {
    TP_CALLBACK_ENVIRON library_environment;
    InitializeThreadpoolEnvironment(&library_environment);
    SetThreadpoolCallbackLibrary(&library_environment, GetInstance());
    return library_environment;
  }();
  return &environment;
}

void utl::ErrorMessageBox(HWND hwnd, UINT string_id, DWORD error) {
  const auto text = std::format(L"{}\r\n\r\n{} (0x{:08X})", GetString(string_id), ErrorToString(error), error);
  MessageBoxW(hwnd, text.c_str(), GetString(IDS_ERROR).c_str(), MB_ICONERROR | MB_OK);
}

std::wstring utl::GetString(UINT id) {
  static const auto locales = PickLocales();
  // Unused entries at the end of the list are null.
  for (const auto locale : locales)
    if (locale)
      if (const auto text = locale->string(id))
        return text;
  return {};
}

std::wstring utl::GetPlainString(UINT id) {
  auto text = GetString(id);
  // Besides the &, this drops the "(&X)" that East Asian translations append for the access key.
  SHStripMneumonicW(text.data());
  text.resize(wcslen(text.c_str()));
  return text;
}

std::wstring utl::GetWindowTextString(HWND hwnd) {
  SetLastError(0);
  const auto len = GetWindowTextLengthW(hwnd);
  // if text is 0 long, GetWindowTextLength returns 0, same as when error happened
  if (len == 0 && GetLastError() != 0)
    return {};
  std::wstring text;
  // GetWindowTextLength may return more than the actual length, which GetWindowText returns. The size that
  // GetWindowText is given includes the terminator.
  text.resize_and_overwrite(static_cast<size_t>(len) + 1, [hwnd](wchar_t* buffer, size_t size) {
    return GetWindowTextW(hwnd, buffer, static_cast<int>(size));
  });
  return text;
}

void utl::SetWindowTextStringFromTable(HWND hwnd, UINT id) {
  SetWindowTextW(hwnd, utl::GetString(id).c_str());
}

long utl::FloorIconSize(long size) {
  static constexpr long icon_sizes[] = {256, 192, 128, 96, 64, 48, 40, 32, 24, 16};
  for (auto v : icon_sizes)
    if (size >= v) {
      size = v;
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
  std::wstring wstr;
  if (OpenClipboard(hwnd)) {
    const auto hglb = GetClipboardData(CF_UNICODETEXT);
    if (hglb) {
      const auto text = static_cast<LPCWSTR>(GlobalLock(hglb));

      if (text) {
        wstr = text;
        GlobalUnlock(hglb);
      }
    }

    CloseClipboard();
  }

  return wstr;
}

nt::Path utl::SaveDialog(HWND hwnd, const nt::Path& directory, const wchar_t* defname) {
  // No path that a file can be opened by is longer
  static constexpr auto k_size = UNICODE_STRING_MAX_CHARS + 1;
  const auto name = std::make_unique<wchar_t[]>(k_size);
  wcsncpy_s(name.get(), k_size, defname, _TRUNCATE);

  // The dialog is a part of Win32, so it takes paths of that and gives one back
  const auto initial_directory = directory.ToWin32();

  OPENFILENAME of{};
  of.lStructSize = sizeof(OPENFILENAME);
  of.hwndOwner = hwnd;
  of.lpstrFile = name.get();
  of.nMaxFile = k_size;
  of.lpstrInitialDir = initial_directory.c_str();
  of.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
  if (!GetSaveFileNameW(&of)) {
    const auto error = CommDlgExtendedError();
    // if error is 0 the user just cancelled the action
    if (error)
      ErrorMessageBox(hwnd, IDS_SAVE_FAILED, error);
    return {};
  }
  // Compiler keeps crying about it even though it's impossible
  name[k_size - 1] = 0;

  nt::Path path;
  if (const auto status = nt::Path::FromWin32(name.get(), path); !NT_SUCCESS(status))
    ErrorMessageBox(hwnd, IDS_SAVE_FAILED, RtlNtStatusToDosError(status));
  return path;
}

std::wstring utl::UTF8ToWide(std::string_view utf8) {
  const auto utf8_size = static_cast<int>(utf8.size());
  // 0 for nothing to convert as well, which the function takes for an error
  const auto size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), utf8_size, nullptr, 0);
  std::wstring wide;
  if (size > 0)
    wide.resize_and_overwrite(static_cast<size_t>(size), [&](wchar_t* buffer, size_t buffer_size) {
      return MultiByteToWideChar(CP_UTF8, 0, utf8.data(), utf8_size, buffer, static_cast<int>(buffer_size));
    });
  return wide;
}

std::string utl::WideToUTF8(std::wstring_view wide) {
  const auto wide_size = static_cast<int>(wide.size());
  // 0 for nothing to convert as well, which the function takes for an error
  const auto size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_size, nullptr, 0, nullptr, nullptr);
  std::string utf8;
  if (size > 0)
    utf8.resize_and_overwrite(static_cast<size_t>(size), [&](char* buffer, size_t buffer_size) {
      return WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_size, buffer, static_cast<int>(buffer_size), nullptr, nullptr);
    });
  return utf8;
}

std::wstring utl::ErrorToString(DWORD error) {
  std::wstring wstr{};

  HMODULE source = nullptr;
  DWORD flags = FORMAT_MESSAGE_IGNORE_INSERTS;
  if (error >= WINHTTP_ERROR_BASE && error < WINHTTP_ERROR_BASE + 1000) {
    source = GetModuleHandleW(L"winhttp");
    flags |= FORMAT_MESSAGE_FROM_HMODULE;
  } else {
    flags |= FORMAT_MESSAGE_FROM_SYSTEM;
  }

  // FormatMessageW: "This buffer cannot be larger than 64K bytes."
  wstr.resize_and_overwrite(64 * 1024 / sizeof(wchar_t), [&](wchar_t* buffer, size_t size) {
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
  const auto pos = wstr.find_last_not_of(L"\r\n");
  if (pos != std::wstring::npos)
    wstr.resize(pos + 1);
  return wstr;
}

std::span<const std::byte> utl::GetResource(LPCWSTR name, LPCWSTR type) {
  const auto rc = FindResourceW(GetInstance(), name, type);
  if (!rc)
    return {};
  const auto rc_data = LoadResource(GetInstance(), rc);
  const auto data = rc_data ? static_cast<const std::byte*>(LockResource(rc_data)) : nullptr;
  if (!data)
    return {};
  return {data, SizeofResource(GetInstance(), rc)};
}

utl::UniqueFont utl::GetDPIScaledFont(const wchar_t* face_name) {
  NONCLIENTMETRICS ncm;
  ncm.cbSize = sizeof(ncm);
  SystemParametersInfoW(
    SPI_GETNONCLIENTMETRICS,
    0,
    &ncm,
    0
  );
  auto font = ncm.lfStatusFont;
  if (face_name) {
    wcscpy_s(font.lfFaceName, face_name);
  }
  return {CreateFontIndirectW(&font), {}};
}

void utl::SetFontForChildren(HWND hwnd, HFONT font) {
  for (auto wnd = GetWindow(hwnd, GW_CHILD); wnd; wnd = GetWindow(wnd, GW_HWNDNEXT))
    SetWindowFont(wnd, font, TRUE);
}

int utl::GetDPIScaledPixels(HWND hwnd, int px) {
  const auto hdc = GetDC(hwnd);
  const auto ret = MulDiv(px, GetDeviceCaps(hdc, LOGPIXELSY), 96);
  ReleaseDC(hwnd, hdc);
  return ret;
}
