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
#include "Localization.h"

#include <NtFile.h>

#include <cstddef>
#include <format>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#ifdef _DEBUG
inline constexpr bool k_debug_build = true;
#else
inline constexpr bool k_debug_build = false;
#endif

// Logs via OutputDebugStringA in debug builds while still checking format strings in release.
template <typename... Args>
void DebugMessage(std::format_string<Args...> format, Args&&... args) {
  if constexpr (k_debug_build)
    OutputDebugStringA(std::format(format, std::forward<Args>(args)...).c_str());
}

// Linker-defined symbol at the module's base address (HINSTANCE).
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreserved-identifier"
EXTERN_C IMAGE_DOS_HEADER __ImageBase;
#pragma clang diagnostic pop

namespace utl {
  inline HINSTANCE GetInstance() {
    const auto base = __builtin_assume_aligned((const char*)&__ImageBase, 0x1000);
    return (HINSTANCE)base;
  }

  PTP_CALLBACK_ENVIRON GetCallbackEnvironment();

  // Shows a localized error dialog with the formatted Win32 error message.
  void ErrorMessageBox(HWND hwnd, StringId string_id, DWORD error);

  std::wstring GetWindowTextString(HWND hwnd);

  DWORD SetClipboardText(HWND hwnd, std::wstring_view text);

  std::wstring GetClipboardText(HWND hwnd);

  // Shows a Save dialog starting in directory. Returns empty on cancel or error (after alerting).
  nt::Path SaveDialog(HWND hwnd, const nt::Path& directory, const wchar_t* default_name);

  std::wstring ErrorToString(DWORD error);

  // Opens an https URL in the default browser; ignores other schemes.
  void OpenLink(HWND hwnd, const wchar_t* url);

  // Returns an empty span if the resource is not found.
  std::span<const std::byte> GetResource(LPCWSTR name, LPCWSTR type);

  struct GdiObjectDeleter {
    static void operator()(HGDIOBJ object) {
      if (object)
        DeleteObject(object);
    }
  };

  using UniqueFont = std::unique_ptr<std::remove_pointer_t<HFONT>, GdiObjectDeleter>;

  using UniqueBitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, GdiObjectDeleter>;

  using UniqueBrush = std::unique_ptr<std::remove_pointer_t<HBRUSH>, GdiObjectDeleter>;

  struct IconDeleter {
    static void operator()(HICON icon) { DestroyIcon(icon); }
  };

  using UniqueIcon = std::unique_ptr<std::remove_pointer_t<HICON>, IconDeleter>;

  UniqueIcon SetIconButton(HWND button, int resource);

  // Loads an icon at small-icon size as a bitmap for a menu item.
  UniqueBitmap LoadMenuBitmap(int resource);

  // Adds tooltips showing each control's window text.
  HWND AddTextTooltips(HWND owner, std::initializer_list<HWND> controls);

  UniqueFont GetDpiScaledFont(const wchar_t* face_name = nullptr);

  void SetFontForChildren(HWND hwnd, HFONT font);

  // Scale from 96 DPI to hwnd's DPI.
  int GetDpiScaledPixels(HWND hwnd, int pixels);

  // Scale from hwnd's DPI back to 96 DPI.
  int GetDpiUnscaledPixels(HWND hwnd, int pixels);
} // namespace utl
