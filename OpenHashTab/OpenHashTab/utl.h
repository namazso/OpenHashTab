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

#ifdef _DEBUG
inline constexpr bool k_debug_build = true;
#else
inline constexpr bool k_debug_build = false;
#endif

// Goes to the debugger in debug builds only, but the format string is checked in every build
template <typename... Args>
void DebugMsg(std::format_string<Args...> format, Args&&... args) {
  if constexpr (k_debug_build)
    OutputDebugStringA(std::format(format, std::forward<Args>(args)...).c_str());
}

namespace utl {
  inline HINSTANCE GetInstance() {
    const auto base = __builtin_assume_aligned((const char*)&__ImageBase, 0x1000);
    return (HINSTANCE)base;
  }

  template <typename Char>
  std::basic_string<Char> HashBytesToString(std::span<const uint8_t> hash, bool upper = true) {
    const auto digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    std::basic_string<Char> str;
    str.reserve(hash.size() * 2);
    for (const auto byte : hash) {
      str.push_back(static_cast<Char>(digits[byte >> 4]));
      str.push_back(static_cast<Char>(digits[byte & 0xF]));
    }
    return str;
  }

  // Bytes as pairs of hex digits, with any number of spaces between the pairs. Empty for anything else.
  template <typename Char>
  std::vector<uint8_t> HashStringToBytes(std::basic_string_view<Char> str) {
    // -1 for what is no hex digit
    const auto digit = [](Char ch) -> int {
      if (ch >= '0' && ch <= '9')
        return ch - '0';
      if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 0xA;
      if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 0xA;
      return -1;
    };

    std::vector<uint8_t> res;
    size_t i = 0;
    while ((i = str.find_first_not_of(Char(' '), i)) != str.npos) {
      if (str.size() - i < 2)
        return {};
      const auto high = digit(str[i]);
      const auto low = digit(str[i + 1]);
      if (high < 0 || low < 0)
        return {};
      res.push_back(static_cast<uint8_t>(high << 4 | low));
      i += 2;
    }
    return res;
  }

  PTP_CALLBACK_ENVIRON GetCallbackEnvironment();

  // Shows the string as an error message, followed by what Windows has to say about the error code.
  void ErrorMessageBox(HWND hwnd, UINT string_id, DWORD error);

  std::wstring GetString(UINT id);

  // A string that is a std::format format string, with the arguments in place. utl.cpp checks at compile time that
  // the string takes these arguments in every language.
  template <typename... Args>
  std::wstring FormatString(UINT id, const Args&... args) {
    return std::vformat(GetString(id), std::make_wformat_args(args...));
  }

  // The string without the marker of its access key, for places that have no access keys.
  std::wstring GetPlainString(UINT id);

  std::wstring GetWindowTextString(HWND hwnd);

  void SetWindowTextStringFromTable(HWND hwnd, UINT id);

  long FloorIconSize(long size);

  DWORD SetClipboardText(HWND hwnd, std::wstring_view text);

  std::wstring GetClipboardText(HWND hwnd);

  // Asks where to save a file, starting in the directory if there is one. The path is empty if none was chosen,
  // which the user was told the reason of unless it was them who cancelled.
  nt::Path SaveDialog(HWND hwnd, const nt::Path& directory, const wchar_t* defname);

  std::wstring UTF8ToWide(std::string_view utf8);
  std::string WideToUTF8(std::wstring_view wide);

  std::wstring ErrorToString(DWORD error);

  // Empty if there is no such resource
  std::span<const std::byte> GetResource(LPCWSTR name, LPCWSTR type);

  struct GdiObjectDeleter {
    static void operator()(HGDIOBJ hobj) {
      if (hobj)
        DeleteObject(hobj);
    }
  };

  template <typename T>
  using UniqueObject = std::unique_ptr<std::remove_pointer_t<T>, GdiObjectDeleter>;

  using UniquePen = UniqueObject<HPEN>;
  using UniqueBrush = UniqueObject<HBRUSH>;
  using UniqueRgn = UniqueObject<HRGN>;
  using UniquePalette = UniqueObject<HPALETTE>;
  using UniqueFont = UniqueObject<HFONT>;
  using UniqueBitmap = UniqueObject<HBITMAP>;

  struct IconDeleter {
    static void operator()(HICON icon) { DestroyIcon(icon); }
  };

  using UniqueIcon = std::unique_ptr<std::remove_pointer_t<HICON>, IconDeleter>;

  UniqueIcon SetIconButton(HWND button, int resource);

  UniqueFont GetDPIScaledFont(const wchar_t* face_name = nullptr);

  void SetFontForChildren(HWND hwnd, HFONT font);

  int GetDPIScaledPixels(HWND hwnd, int px);

  struct Version {
    uint16_t major{};
    uint16_t minor{};
    uint16_t patch{};

    constexpr auto operator<=>(const Version&) const = default;
  };

  Version GetLatestVersion();
} // namespace utl
