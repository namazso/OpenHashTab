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

#include "DarkMode.h"

#include "Utilities.h"

#include <iterator>
#include <memory>
#include <optional>
#include <utility>

namespace {
  // Explicit theme names avoid depending on the host process's dark mode state.
  constexpr auto k_theme = L"DarkMode_DarkTheme";

  struct ControlTheme {
    const wchar_t* window_class;
    const wchar_t* theme;
  };

  // Controls that need a specific theme instead of k_theme.
  constexpr ControlTheme k_control_themes[] = {
    {  WC_BUTTONW,  L"DarkMode_Explorer"},
    {WC_COMBOBOXW,       L"DarkMode_CFD"},
    {    WC_EDITW,       L"DarkMode_CFD"},
    {  WC_HEADERW, L"DarkMode_ItemsView"},
    {WC_LISTVIEWW,  L"DarkMode_Explorer"},
  };

  struct ThemeCloser {
    static void operator()(HTHEME theme) { CloseThemeData(theme); }
  };

  using UniqueTheme = std::unique_ptr<void, ThemeCloser>;

  bool AppsUseDarkTheme() {
    DWORD light = TRUE;
    DWORD size = sizeof(light);
    RegGetValueW(
      HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme",
      RRF_RT_REG_DWORD,
      nullptr,
      &light,
      &size
    );
    return !light;
  }

  std::optional<COLORREF> ThemeColor(HTHEME theme, int part, int state, int property) {
    COLORREF color;
    if (!theme || FAILED(GetThemeColor(theme, part, state, property, &color)))
      return std::nullopt;
    return color;
  }

  std::optional<DarkMode::Surface> LoadSurface(const wchar_t* theme_class, int part, int state, int text_part, int text_state) {
    const UniqueTheme theme{OpenThemeData(nullptr, theme_class)};
    const auto background = ThemeColor(theme.get(), part, state, TMT_FILLCOLOR);
    const auto text = ThemeColor(theme.get(), text_part, text_state, TMT_TEXTCOLOR);
    if (!background || !text)
      return std::nullopt;
    return DarkMode::Surface{*background, *text, utl::UniqueBrush{CreateSolidBrush(*background)}};
  }

  // List view headers ignore their theme text color, so set it via parent custom draw.
  LRESULT CALLBACK HeaderTextSubclassProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR ref) {
    if (msg == WM_NCDESTROY)
      RemoveWindowSubclass(hwnd, &HeaderTextSubclassProc, id);

    if (msg == WM_NOTIFY) {
      const auto draw = reinterpret_cast<const NMCUSTOMDRAW*>(lparam);
      if (draw->hdr.code == NM_CUSTOMDRAW && draw->hdr.hwndFrom == ListView_GetHeader(hwnd)) {
        if (draw->dwDrawStage == CDDS_PREPAINT)
          return CDRF_NOTIFYITEMDRAW;
        if (draw->dwDrawStage == CDDS_ITEMPREPAINT) {
          SetTextColor(draw->hdc, static_cast<COLORREF>(ref));
          return CDRF_DODEFAULT;
        }
      }
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }

  // List view checkboxes ignore the list's theme, so render them from the themed Button class.
  void SetCheckboxImages(HWND list, COLORREF background) {
    const UniqueTheme theme{OpenThemeData(list, VSCLASS_BUTTON)};
    const auto dc = GetDC(list);
    SIZE size;
    if (theme && SUCCEEDED(GetThemePartSize(theme.get(), dc, BP_CHECKBOX, CBS_UNCHECKEDNORMAL, nullptr, TS_DRAW, &size))) {
      const utl::UniqueBitmap bitmap{CreateCompatibleBitmap(dc, size.cx * 2, size.cy)};
      const auto memory_dc = CreateCompatibleDC(dc);
      const auto previous = SelectObject(memory_dc, bitmap.get());

      RECT rect{0, 0, size.cx * 2, size.cy};
      SetDCBrushColor(memory_dc, background);
      FillRect(memory_dc, &rect, GetStockBrush(DC_BRUSH));
      // State image 1 is unchecked, 2 is checked.
      rect.right = size.cx;
      for (const auto state : {CBS_UNCHECKEDNORMAL, CBS_CHECKEDNORMAL}) {
        DrawThemeBackground(theme.get(), memory_dc, BP_CHECKBOX, state, &rect, nullptr);
        OffsetRect(&rect, size.cx, 0);
      }

      SelectObject(memory_dc, previous);
      DeleteDC(memory_dc);

      const auto images = ImageList_Create(size.cx, size.cy, ILC_COLOR24, 2, 0);
      const auto complete = images && ImageList_Add(images, bitmap.get(), nullptr) == 0;
      // Destroy the old image list if replaced, or the new one on failure.
      ImageList_Destroy(complete ? ListView_SetImageList(list, images, LVSIL_STATE) : images);
    }
    ReleaseDC(list, dc);
  }

  void ThemeListView(HWND list, const DarkMode::Palette& palette) {
    ListView_SetBkColor(list, palette.list.background);
    ListView_SetTextBkColor(list, CLR_NONE);
    ListView_SetTextColor(list, palette.list.text);

    if (ListView_GetHeader(list))
      SetWindowSubclass(list, &HeaderTextSubclassProc, 0, palette.header_text);
    if (const auto tooltips = ListView_GetToolTips(list))
      SetWindowTheme(tooltips, k_theme, nullptr);
    if (ListView_GetExtendedListViewStyle(list) & LVS_EX_CHECKBOXES)
      SetCheckboxImages(list, palette.list.background);
  }

  void ThemeComboBox(HWND combo) {
    COMBOBOXINFO info{};
    info.cbSize = sizeof(info);
    if (GetComboBoxInfo(combo, &info))
      SetWindowTheme(info.hwndList, k_theme, nullptr);
  }

  BOOL CALLBACK ThemeControl(HWND control, LPARAM lparam) {
    wchar_t name[32]{};
    GetClassNameW(control, name, static_cast<int>(std::size(name)));
    const auto is_class = [&](const wchar_t* other) { return CompareStringOrdinal(name, -1, other, -1, TRUE) == CSTR_EQUAL; };

    auto theme = k_theme;
    for (const auto& [window_class, control_theme] : k_control_themes)
      if (is_class(window_class))
        theme = control_theme;
    // DarkMode_Explorer uses light-theme text color for group box captions.
    if (is_class(WC_BUTTONW) && (GetWindowStyle(control) & BS_TYPEMASK) == BS_GROUPBOX)
      theme = k_theme;
    SetWindowTheme(control, theme, nullptr);

    if (is_class(WC_LISTVIEWW))
      ThemeListView(control, *reinterpret_cast<const DarkMode::Palette*>(lparam));
    else if (is_class(WC_COMBOBOXW))
      ThemeComboBox(control);
    return TRUE;
  }
} // namespace

DarkMode::DarkMode(bool allowed) {
  if (!allowed || !AppsUseDarkTheme())
    return;

  auto window = LoadSurface(L"DarkMode_DarkTheme::Static", 0, 0, 0, 0);
  auto edit = LoadSurface(L"DarkMode_CFD::Edit", EP_BACKGROUND, EBS_NORMAL, EP_EDITTEXT, ETS_NORMAL);
  // DarkMode_Explorer::ListView doesn't define colors; Explorer stores them in ItemsView.
  auto list = LoadSurface(L"DarkMode::ItemsView", 0, 0, 0, 0);
  auto dropdown = LoadSurface(L"DarkMode_CFD::Combobox", CP_DROPDOWNITEM, CBDI_NORMAL, CP_DROPDOWNITEM, CBDI_NORMAL);
  const UniqueTheme header{OpenThemeData(nullptr, L"DarkMode_ItemsView::Header")};
  const auto header_text = ThemeColor(header.get(), HP_HEADERITEM, HIS_NORMAL, TMT_TEXTCOLOR);

  if (window && edit && list && dropdown && header_text)
    _palette.emplace(std::move(*window), std::move(*edit), std::move(*list), std::move(*dropdown), *header_text);
}

void DarkMode::Apply(HWND dialog) const {
  if (!_palette)
    return;

  const BOOL dark = TRUE;
  DwmSetWindowAttribute(dialog, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
  EnumChildWindows(dialog, &ThemeControl, reinterpret_cast<LPARAM>(&*_palette));
}

void DarkMode::ApplyToPopup(HWND popup) const {
  if (_palette)
    SetWindowTheme(popup, k_theme, nullptr);
}

INT_PTR DarkMode::OnControlColor(UINT msg, HDC dc) const {
  if (!_palette)
    return FALSE;

  const auto& surface = msg == WM_CTLCOLOREDIT      ? _palette->edit
                        : msg == WM_CTLCOLORLISTBOX ? _palette->dropdown
                                                    : _palette->window;
  SetTextColor(dc, surface.text);
  SetBkColor(dc, surface.background);
  return reinterpret_cast<INT_PTR>(surface.brush.get());
}
