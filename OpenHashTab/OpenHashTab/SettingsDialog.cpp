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

#include "SettingsDialog.h"

#include "DarkMode.h"
#include "Localization.h"
#include "Resource.h"
#include "Settings.h"
#include "Utilities.h"
#include "Version.h"

#include <Utf8.h>

#include <algorithm>
#include <format>
#include <string>

struct SettingCheckbox {
  RegistrySetting<bool> Settings::* setting;
  int control_id;
  StringId string_id;
};

#define CHECKBOX_IDS(name) IDC_CHECK_##name, IDS_##name

// clang-format off
static constexpr SettingCheckbox k_checkboxes[] =
{
  { &Settings::display_uppercase,       CHECKBOX_IDS(DISPLAY_UPPERCASE      ) },
  { &Settings::display_monospace,       CHECKBOX_IDS(DISPLAY_MONOSPACE      ) },
  { &Settings::look_for_sumfiles,       CHECKBOX_IDS(LOOK_FOR_SUMFILES      ) },
  { &Settings::sumfile_uppercase,       CHECKBOX_IDS(SUMFILE_UPPERCASE      ) },
  { &Settings::sumfile_lf,              CHECKBOX_IDS(SUMFILE_LF             ) },
  { &Settings::sumfile_double_space,    CHECKBOX_IDS(SUMFILE_DOUBLE_SPACE   ) },
  { &Settings::sumfile_slashes,         CHECKBOX_IDS(SUMFILE_SLASHES        ) },
  { &Settings::sumfile_dot_hash,        CHECKBOX_IDS(SUMFILE_DOT_HASH       ) },
  { &Settings::sumfile_banner,          CHECKBOX_IDS(SUMFILE_BANNER         ) },
  { &Settings::sumfile_banner_date,     CHECKBOX_IDS(SUMFILE_BANNER_DATE    ) },
  { &Settings::autoenable,              CHECKBOX_IDS(AUTOENABLE             ) },
  { &Settings::autoenable_if_none,      CHECKBOX_IDS(AUTOENABLE_IF_NONE     ) },
  { &Settings::autoenable_exclusive,    CHECKBOX_IDS(AUTOENABLE_EXCLUSIVE   ) },
  { &Settings::check_autoformat,        CHECKBOX_IDS(CHECK_AUTOFORMAT       ) },
  { &Settings::check_strict,            CHECKBOX_IDS(CHECK_STRICT           ) },
  { &Settings::hash_sumfile_too,        CHECKBOX_IDS(HASH_SUMFILE_TOO       ) },
  { &Settings::sumfile_algorithm_only,  CHECKBOX_IDS(SUMFILE_ALGORITHM_ONLY ) },
};
// clang-format on

#undef CHECKBOX_IDS

struct ColorControls {
  HashColorType type;
  int group;
  int fg_check;
  int fg_button;
  int bg_check;
  int bg_button;
  int sample;
  StringId group_name;
};

#define COLOR_CONTROLS(type, name) \
  {type, IDC_GROUP_##name, IDC_CHECK_##name##_FG, IDC_BUTTON_##name##_FG, IDC_CHECK_##name##_BG, IDC_BUTTON_##name##_BG, IDC_STATIC_##name##_SAMPLE, IDS_##name##_GROUP}

static constexpr ColorControls k_color_controls[] = {
  COLOR_CONTROLS(HashColorType::Unknown, UNKNOWN),
  COLOR_CONTROLS(HashColorType::Match, MATCH),
  COLOR_CONTROLS(HashColorType::Mismatch, MISMATCH),
  COLOR_CONTROLS(HashColorType::Insecure, INSECURE),
  COLOR_CONTROLS(HashColorType::Error, ERROR),
};

#undef COLOR_CONTROLS

static constexpr Version k_current_version{OHT_VERSION_MAJOR, OHT_VERSION_MINOR, OHT_VERSION_PATCH};

static bool DoColorButton(HWND owner, RegistrySetting<COLORREF>& setting) {
  static COLORREF s_custom_colors[16] = {
    RGB(45, 170, 23),
    RGB(170, 82, 23),
    RGB(230, 55, 23),
    RGB(255, 55, 23),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
    RGB(255, 255, 255),
  };

  CHOOSECOLORW chooser{};
  chooser.lStructSize = sizeof(chooser);
  chooser.hwndOwner = owner;
  chooser.rgbResult = setting.Get();
  chooser.lpCustColors = s_custom_colors;
  chooser.Flags = CC_ANYCOLOR | CC_FULLOPEN | CC_RGBINIT;
  if (ChooseColorW(&chooser)) {
    setting.Set(chooser.rgbResult);
    return true;
  }
  return false;
}

static std::wstring FormatColor(COLORREF color) {
  return std::format(L"#{:02X}{:02X}{:02X}", GetRValue(color), GetGValue(color), GetBValue(color));
}

void SettingsDialog::UpdateCheckboxAvailability() {
  const auto banner = BST_CHECKED == Button_GetCheck(_hwnd_CHECK_SUMFILE_BANNER);
  Button_Enable(_hwnd_CHECK_SUMFILE_BANNER_DATE, banner);

  const auto autoenable = BST_CHECKED == Button_GetCheck(_hwnd_CHECK_AUTOENABLE);
  Button_Enable(_hwnd_CHECK_AUTOENABLE_IF_NONE, autoenable);
  Button_Enable(_hwnd_CHECK_AUTOENABLE_EXCLUSIVE, autoenable);
}

void SettingsDialog::UpdateColorItems() {
  for (const auto& controls : k_color_controls) {
    const auto& color = _settings->Color(controls.type);
    Button_SetCheck(GetDlgItem(_hwnd, controls.fg_check), color.fg_enabled ? BST_CHECKED : 0);
    Button_SetCheck(GetDlgItem(_hwnd, controls.bg_check), color.bg_enabled ? BST_CHECKED : 0);
    SetWindowTextW(GetDlgItem(_hwnd, controls.fg_button), FormatColor(color.fg_color).c_str());
    SetWindowTextW(GetDlgItem(_hwnd, controls.bg_button), FormatColor(color.bg_color).c_str());
    RedrawWindow(GetDlgItem(_hwnd, controls.sample), nullptr, nullptr, RDW_INVALIDATE);
  }
}

INT_PTR SettingsDialog::DialogProc(UINT msg, WPARAM wparam, LPARAM lparam) {
  const auto header = (LPNMHDR)lparam;
  switch (msg) {
  case WM_INITDIALOG: {
    const auto icon = LoadIconW(utl::GetInstance(), MAKEINTRESOURCEW(IDI_ICON_COG));
    SendMessageW(_hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);

    SetWindowTextW(_hwnd_STATIC_PROJECT_NAME, L"OpenHashTab " OHT_VERSION);

    SetWindowTextW(_hwnd, GetString(IDS_SETTINGS_TITLE));
    SetWindowTextW(_hwnd_BUTTON_CHECK_FOR_UPDATES, GetString(IDS_UPDATE_CHECK));

    for (const auto& controls : k_color_controls) {
      SetWindowTextW(GetDlgItem(_hwnd, controls.group), GetString(controls.group_name));
      SetWindowTextW(GetDlgItem(_hwnd, controls.fg_check), GetString(IDS_FOREGROUND));
      SetWindowTextW(GetDlgItem(_hwnd, controls.bg_check), GetString(IDS_BACKGROUND));
    }

    UpdateColorItems();

    utl::SetFontForChildren(_hwnd, _font.get());

    const auto list = _hwnd_LIST_ALGORITHM;
    ListView_SetExtendedListViewStyleEx(list, LVS_EX_CHECKBOXES, LVS_EX_CHECKBOXES);
    auto width = 0;
    for (const auto& algorithm : HashAlgorithm::All()) {
      auto name = Utf8ToWide(algorithm.name);
      width = std::max(width, ListView_GetStringWidth(list, name.c_str()));
      LVITEMW item{};
      item.mask = LVIF_PARAM;
      item.iItem = INT_MAX;
      item.lParam = reinterpret_cast<LPARAM>(&algorithm);
      const auto index = ListView_InsertItem(list, &item);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wextra-semi-stmt"
      ListView_SetItemText(list, index, 0, name.data());
      ListView_SetCheckState(list, index, _settings->algorithms[algorithm.id]);
#pragma clang diagnostic pop
    }

    // Leave room for the checkbox and padding.
    ListView_SetColumnWidth(list, 0, (intptr_t)width + utl::GetDpiScaledPixels(list, 40));

    for (const auto& checkbox : k_checkboxes) {
      const auto control = GetDlgItem(_hwnd, checkbox.control_id);
      Button_SetCheck(control, _settings->*checkbox.setting);
      SetWindowTextW(control, GetString(checkbox.string_id));
    }

    UpdateCheckboxAvailability();

    _dark.Apply(_hwnd);

    _done_setup = true;
    return FALSE; // Prevent the dialog manager from focusing a default control
  }

  case WM_COMMAND: {
    const auto id = LOWORD(wparam);
    const auto code = HIWORD(wparam);
    if (code == BN_CLICKED && (id == IDOK || id == IDCANCEL)) {
      EndDialog(_hwnd, LOWORD(wparam));
      return TRUE;
    }
    if (code == BN_CLICKED && id == IDC_BUTTON_CHECK_FOR_UPDATES) {
      // Unversioned dev builds have version 0.0.0.
      if constexpr (k_current_version == Version{}) {
        MessageBoxW(
          _hwnd,
          GetString(IDS_UPDATE_DEV_BUILD),
          GetString(IDS_ERROR),
          MB_OK | MB_ICONERROR
        );
      } else {
        Button_Enable(_hwnd_BUTTON_CHECK_FOR_UPDATES, false);
        _latest_version = wnd::RunInBackground(_hwnd, wnd::WM_APP_UPDATE_CHECK_FINISHED, &GetLatestVersion);
      }
      break;
    }
    if (code == BN_CLICKED) {
      for (const auto& checkbox : k_checkboxes)
        if (id == checkbox.control_id)
          (_settings->*checkbox.setting).Set(BST_CHECKED == Button_GetCheck(GetDlgItem(_hwnd, checkbox.control_id)));

      UpdateCheckboxAvailability();

      for (const auto& controls : k_color_controls) {
        auto& color = _settings->Color(controls.type);
        bool changed = true;
        if (id == controls.fg_check)
          color.fg_enabled.Set(BST_CHECKED == Button_GetCheck(GetDlgItem(_hwnd, controls.fg_check)));
        else if (id == controls.bg_check)
          color.bg_enabled.Set(BST_CHECKED == Button_GetCheck(GetDlgItem(_hwnd, controls.bg_check)));
        else if (id == controls.fg_button)
          changed = DoColorButton(_hwnd, color.fg_color);
        else if (id == controls.bg_button)
          changed = DoColorButton(_hwnd, color.bg_color);
        else
          changed = false;

        if (changed)
          UpdateColorItems();
      }
    }
    break;
  }

  case WM_NOTIFY:
    // Ignore LVN_ITEMCHANGED notifications fired while populating the list in WM_INITDIALOG.
    if (header->idFrom == IDC_LIST_ALGORITHM && header->code == LVN_ITEMCHANGED && _done_setup) {
      const auto change = reinterpret_cast<LPNMLISTVIEW>(lparam);
      if (!(change->uChanged & LVIF_STATE) || !((change->uOldState ^ change->uNewState) & LVIS_STATEIMAGEMASK))
        return TRUE;
      const auto index = change->iItem;
      const auto list = header->hwndFrom;
      const auto checked = static_cast<bool>(ListView_GetCheckState(list, index));
      LVITEMW item{};
      item.mask = LVIF_PARAM;
      item.iItem = index;
      ListView_GetItem(list, &item);
      const auto algorithm = reinterpret_cast<const HashAlgorithm*>(item.lParam);
      _settings->algorithms[algorithm->id].Set(checked);
      return TRUE;
    } else if (header->idFrom == IDC_LINK_PROJECT && (header->code == NM_CLICK || header->code == NM_RETURN)) {
      const auto link = (PNMLINK)header;
      utl::OpenLink(_hwnd, link->item.szUrl);
      return TRUE;
    }
    break;

  case wnd::WM_APP_UPDATE_CHECK_FINISHED:
    if (wparam == wnd::k_user_magic_wparam && _latest_version.valid()) {
      Button_Enable(_hwnd_BUTTON_CHECK_FOR_UPDATES, true);
      if (const auto latest = _latest_version.get(); !latest)
        MessageBoxW(
          _hwnd,
          latest.error().c_str(),
          GetString(IDS_ERROR),
          MB_ICONERROR | MB_OK
        );
      else if (*latest > k_current_version)
        MessageBoxW(
          _hwnd,
          FormatString(IDS_UPDATE_AVAILABLE, latest->major, latest->minor, latest->patch).c_str(),
          L"OpenHashTab",
          MB_OK | MB_ICONINFORMATION
        );
      else
        MessageBoxW(
          _hwnd,
          GetString(IDS_UPDATE_NEWEST),
          L"OpenHashTab",
          MB_OK
        );
    }
    break;

  case WM_CTLCOLORSTATIC:
    for (const auto& controls : k_color_controls) {
      if (GetDlgCtrlID((HWND)lparam) == controls.sample) {
        const auto& color = _settings->Color(controls.type);
        // Use list colors so the samples match the hash list.
        const auto list = _dark.List();
        const auto text = list ? list->text : GetSysColor(COLOR_WINDOWTEXT);
        const auto background = list ? list->background : GetSysColor(COLOR_WINDOW);
        auto dc = (HDC)wparam;
        SetTextColor(dc, color.fg_enabled ? color.fg_color : text);
        SetBkColor(dc, color.bg_enabled ? color.bg_color : background);
        return (INT_PTR)(list ? list->brush.get() : GetSysColorBrush(COLOR_WINDOW));
      }
    }
    [[fallthrough]];
  case WM_CTLCOLORDLG:
  case WM_CTLCOLORBTN:
    return _dark.OnControlColor(msg, (HDC)wparam);
  default:
    break;
  }
  return FALSE;
}
