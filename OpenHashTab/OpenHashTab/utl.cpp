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

// k_locales, generated from Localization/strings.json. The first one is en, which has every string.
#include <Localization.inc>

  using LocaleList = std::array<const Locale*, std::size(k_locales)>;
} // namespace

// The language names to look for strings under, best first.
static std::vector<std::wstring> PreferredLanguages() {
  std::vector<std::wstring> languages;

  // Windows puts the parents of each language it lists right after it, so do the same for the override. The
  // chain normally ends at the invariant locale, whose name is empty, but a custom locale may loop instead.
  auto name = detail::GetSettingString("LanguageOverride");
  while (!name.empty() && std::ranges::find(languages, name) == languages.end()) {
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
    if (std::find(picked.begin(), end, &locale) == end)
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

std::vector<std::vector<uint8_t>> utl::FindHashesInString(std::wstring_view wv) {
  static constexpr auto runs = ctre::search_all<LR"(\b(?:[0-9a-f]{2})(?: ?+[0-9a-f]{2}){3,}+\b|\b(?:[0-9A-F]{2})(?: ?+[0-9A-F]{2}){3,}+\b)">;
  static constexpr auto groups = ctre::search_all<LR"([0-9a-fA-F]{8,}+)">;

  std::vector<std::vector<uint8_t>> hashes;
  for (const auto run : runs(wv)) {
    const auto run_view = run.to_view();
    hashes.push_back(HashStringToBytes(run_view));
    if (run_view.find(L' ') != std::wstring_view::npos)
      for (const auto group : groups(run_view))
        hashes.push_back(HashStringToBytes(group.to_view()));
  }
  return hashes;
}

int utl::FormattedMessageBox(HWND hwnd, LPCWSTR caption, UINT type, _In_z_ _Printf_format_string_ LPCWSTR fmt, ...) {
  va_list args;
  va_start(args, fmt);
  const auto str = FormatStringV(fmt, args);
  va_end(args);
  return MessageBoxW(hwnd, str.c_str(), caption, type);
}

void utl::ErrorMessageBox(HWND hwnd, UINT string_id, DWORD error) {
  const auto text = GetString(string_id) + FormatString(L"\r\n\r\n%s (0x%08X)", ErrorToString(error).c_str(), error);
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
  // GetWindowTextLength may return more than actual length, so we can't use a std::wstring directly
  const auto len = GetWindowTextLengthW(hwnd);
  // if text is 0 long, GetWindowTextLength returns 0, same as when error happened
  if (len == 0 && GetLastError() != 0)
    return {};
  const auto p = std::make_unique<wchar_t[]>((size_t)len + 1);
  GetWindowTextW(hwnd, p.get(), len + 1);
  return {p.get()};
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

bool utl::AreFilesTheSame(HANDLE a, HANDLE b) {
  if (const auto kernel32 = GetModuleHandleW(L"kernel32")) {
    using fn_t = decltype(GetFileInformationByHandleEx);
    if (const auto pfn = (fn_t*)(void*)GetProcAddress(kernel32, "GetFileInformationByHandleEx")) {
      struct xFILE_ID_INFO {
        ULONGLONG VolumeSerialNumber;
        FILE_ID_128 FileId;
      };

      static constexpr auto FileIdInfo = static_cast<FILE_INFO_BY_HANDLE_CLASS>(18);

      xFILE_ID_INFO fiia{}, fiib{};

      if (pfn(a, FileIdInfo, &fiia, sizeof(fiia)) && pfn(b, FileIdInfo, &fiib, sizeof(fiib))) {
        const auto& ida = fiia.FileId.Identifier;
        const auto& idb = fiib.FileId.Identifier;
        return fiia.VolumeSerialNumber == fiib.VolumeSerialNumber
               && std::equal(std::begin(ida), std::end(ida), std::begin(idb));
      }
    }
  }

  BY_HANDLE_FILE_INFORMATION fia, fib;
  if (!GetFileInformationByHandle(a, &fia) || !GetFileInformationByHandle(b, &fib))
    return false;

  return fia.dwVolumeSerialNumber == fib.dwVolumeSerialNumber
         && fia.nFileIndexLow == fib.nFileIndexLow
         && fia.nFileIndexHigh == fib.nFileIndexHigh;
}

std::wstring utl::MakePathLongCompatible(std::wstring file) {
  static constexpr wchar_t prefix[] = L"\\\\";
  static constexpr auto prefixlen = std::size(prefix) - 1;
  const auto file_cstr = file.c_str();
  if (file.size() < prefixlen || 0 != wcsncmp(file_cstr, prefix, prefixlen))
    file.insert(0, L"\\\\?\\");
  return file;
}

std::wstring utl::StripLongPathPrefix(std::wstring file) {
  static constexpr std::wstring_view prefix = L"\\\\?\\";
  static constexpr std::wstring_view unc_prefix = L"\\\\?\\UNC\\";
  if (file.starts_with(unc_prefix))
    file.replace(0, unc_prefix.size(), L"\\\\");
  else if (file.starts_with(prefix))
    file.erase(0, prefix.size());
  return file;
}

HANDLE utl::OpenForRead(const std::wstring& file, bool async) {
  return CreateFileW(
    MakePathLongCompatible(file).c_str(),
    GENERIC_READ,
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
    nullptr,
    OPEN_EXISTING,
    FILE_ATTRIBUTE_NORMAL | (async ? FILE_FLAG_OVERLAPPED : 0),
    nullptr
  );
}

DWORD utl::SetClipboardText(HWND hwnd, std::wstring_view text) {
  struct GlobalDeleter {
    void operator()(HGLOBAL memory) const { GlobalFree(memory); }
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

std::wstring utl::SaveDialog(HWND hwnd, const wchar_t* defpath, const wchar_t* defname) {
  const auto name = std::make_unique<wchar_t[]>(PATHCCH_MAX_CCH);
  wcscpy_s(name.get(), PATHCCH_MAX_CCH, defname);

  OPENFILENAME of{};
  of.lStructSize = sizeof(OPENFILENAME);
  of.hwndOwner = hwnd;
  of.lpstrFile = name.get();
  of.nMaxFile = PATHCCH_MAX_CCH;
  of.lpstrInitialDir = defpath;
  of.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
  if (!GetSaveFileNameW(&of)) {
    const auto error = CommDlgExtendedError();
    // if error is 0 the user just cancelled the action
    if (error)
      ErrorMessageBox(hwnd, IDS_SAVE_FAILED, error);
    return {};
  }
  // Compiler keeps crying about it even though it's impossible
  name[PATHCCH_MAX_CCH - 1] = 0;
  return {name.get()};
}

DWORD utl::SaveMemoryAsFile(const wchar_t* path, const void* p, DWORD size) {
  const auto h = CreateFileW(
    MakePathLongCompatible(path).c_str(),
    GENERIC_WRITE,
    0,
    nullptr,
    CREATE_ALWAYS,
    FILE_ATTRIBUTE_NORMAL,
    nullptr
  );

  DWORD error = ERROR_SUCCESS;

  if (h == INVALID_HANDLE_VALUE) {
    error = GetLastError();
    return error;
  }

  DWORD written = 0;
  if (!WriteFile(h, p, size, &written, nullptr))
    error = GetLastError();

  CloseHandle(h);
  return error;
}

std::wstring utl::UTF8ToWide(const char* p) {
  const auto wsize = MultiByteToWideChar(
    CP_UTF8,
    0,
    p,
    -1,
    nullptr,
    0
  );

  std::wstring wstr;
  // size includes null
  wstr.resize((size_t)wsize - 1);

  MultiByteToWideChar(
    CP_UTF8,
    0,
    p,
    -1,
    wstr.data(),
    wsize
  );

  return wstr;
}

std::string utl::WideToUTF8(const wchar_t* p) {
  const auto size = WideCharToMultiByte(
    CP_UTF8,
    0,
    p,
    -1,
    nullptr,
    0,
    nullptr,
    nullptr
  );

  std::string str;
  // size includes null
  str.resize((size_t)size - 1);

  WideCharToMultiByte(
    CP_UTF8,
    0,
    p,
    -1,
    str.data(),
    size,
    nullptr,
    nullptr
  );

  return str;
}

std::wstring utl::ErrorToString(DWORD error) {
  std::wstring wstr{};

  // FormatMessageW: "This buffer cannot be larger than 64K bytes."
  wstr.resize(64 * 1024 / sizeof(wchar_t));

  HMODULE source = nullptr;
  DWORD flags = FORMAT_MESSAGE_IGNORE_INSERTS;
  if (error >= WINHTTP_ERROR_BASE && error < WINHTTP_ERROR_BASE + 1000) {
    source = GetModuleHandleW(L"winhttp");
    flags |= FORMAT_MESSAGE_FROM_HMODULE;
  } else {
    flags |= FORMAT_MESSAGE_FROM_SYSTEM;
  }

  const auto size = FormatMessageW(
    flags,
    source,
    error,
    0,
    wstr.data(),
    static_cast<DWORD>(wstr.size()),
    nullptr
  );
  wstr.resize(size);
  const auto pos = wstr.find_last_not_of(L"\r\n");
  if (pos != std::wstring::npos)
    wstr.resize(pos + 1);
  return wstr;
}

std::pair<const char*, size_t> utl::GetResource(LPCWSTR name, LPCWSTR type) {
  const auto rc = FindResourceW(
    GetInstance(),
    name,
    type
  );
  if (rc) {
    const auto rc_data = LoadResource(GetInstance(), rc);
    const auto size = SizeofResource(GetInstance(), rc);
    if (rc_data && size) {
      const auto data = static_cast<const char*>(LockResource(rc_data));
      if (data)
        return {data, size};
    }
  }
  return {nullptr, 0};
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
