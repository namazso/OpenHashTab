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
#include "SettingsDialog.h"

#include "Settings.h"
#include "utl.h"
#include "Version.h"

#include <Utf8.h>

struct SettingCheckbox {
  RegistrySetting<bool> Settings::* setting;
  int control_id;
  UINT string_id;
};

#define CTLSTR(name) IDC_CHECK_##name, IDS_##name

// clang-format off
static constexpr SettingCheckbox s_boxes[] =
{
  { &Settings::display_uppercase,       CTLSTR(DISPLAY_UPPERCASE      ) },
  { &Settings::display_monospace,       CTLSTR(DISPLAY_MONOSPACE      ) },
  { &Settings::look_for_sumfiles,       CTLSTR(LOOK_FOR_SUMFILES      ) },
  { &Settings::sumfile_uppercase,       CTLSTR(SUMFILE_UPPERCASE      ) },
  { &Settings::sumfile_lf,              CTLSTR(SUMFILE_LF             ) },
  { &Settings::sumfile_double_space,    CTLSTR(SUMFILE_DOUBLE_SPACE   ) },
  { &Settings::sumfile_slashes,         CTLSTR(SUMFILE_SLASHES        ) },
  { &Settings::sumfile_dot_hash,        CTLSTR(SUMFILE_DOT_HASH       ) },
  { &Settings::sumfile_banner,          CTLSTR(SUMFILE_BANNER         ) },
  { &Settings::sumfile_banner_date,     CTLSTR(SUMFILE_BANNER_DATE    ) },
  { &Settings::autoenable,              CTLSTR(AUTOENABLE             ) },
  { &Settings::autoenable_if_none,      CTLSTR(AUTOENABLE_IF_NONE     ) },
  { &Settings::autoenable_exclusive,    CTLSTR(AUTOENABLE_EXCLUSIVE   ) },
  { &Settings::check_autoformat,        CTLSTR(CHECK_AUTOFORMAT       ) },
  { &Settings::check_strict,            CTLSTR(CHECK_STRICT           ) },
  { &Settings::hash_sumfile_too,        CTLSTR(HASH_SUMFILE_TOO       ) },
  { &Settings::sumfile_algorithm_only,  CTLSTR(SUMFILE_ALGORITHM_ONLY ) },
};
// clang-format on

#undef CTLSTR

static constexpr utl::Version k_current_version{OHT_VERSION_MAJOR, OHT_VERSION_MINOR, OHT_VERSION_PATCH};

static bool DoColorButton(HWND owner, RegistrySetting<COLORREF>& setting) {
  static COLORREF defcolors[16] = {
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

  CHOOSECOLORW ccw{};
  ccw.lStructSize = sizeof(ccw);
  ccw.hwndOwner = owner;
  ccw.rgbResult = setting.Get();
  ccw.lpCustColors = defcolors;
  ccw.Flags = CC_ANYCOLOR | CC_FULLOPEN | CC_RGBINIT;
  if (ChooseColorW(&ccw)) {
    setting.Set(ccw.rgbResult);
    return true;
  }
  return false;
}

static std::wstring FormatColor(COLORREF clr) {
  return std::format(L"#{:02X}{:02X}{:02X}", GetRValue(clr), GetGValue(clr), GetBValue(clr));
}

void SettingsDialog::UpdateCheckboxAvailability() {
  const auto banner = BST_CHECKED == Button_GetCheck(_hwnd_CHECK_SUMFILE_BANNER);
  Button_Enable(_hwnd_CHECK_SUMFILE_BANNER_DATE, banner);

  const auto autoenable = BST_CHECKED == Button_GetCheck(_hwnd_CHECK_AUTOENABLE);
  Button_Enable(_hwnd_CHECK_AUTOENABLE_IF_NONE, autoenable);
  Button_Enable(_hwnd_CHECK_AUTOENABLE_EXCLUSIVE, autoenable);
}

void SettingsDialog::UpdateColorItems() {
  for (const auto& e : HASH_COLOR_SETTING_MAP) {
    Button_SetCheck(GetDlgItem(_hwnd, e.settings_dlg_fg_check), _settings->*e.fg_enabled ? BST_CHECKED : 0);
    Button_SetCheck(GetDlgItem(_hwnd, e.settings_dlg_bg_check), _settings->*e.bg_enabled ? BST_CHECKED : 0);
    SetWindowTextW(GetDlgItem(_hwnd, e.settings_dlg_fg_btn), FormatColor((_settings->*e.fg_color).Get()).c_str());
    SetWindowTextW(GetDlgItem(_hwnd, e.settings_dlg_bg_btn), FormatColor((_settings->*e.bg_color).Get()).c_str());
    RedrawWindow(GetDlgItem(_hwnd, e.settings_dlg_sample), nullptr, nullptr, RDW_INVALIDATE);
  }
}

INT_PTR SettingsDialog::DlgProc(UINT uMsg, WPARAM wParam, LPARAM lParam) {
  const auto pnmhdr = (LPNMHDR)lParam;
  switch (uMsg) {
  case WM_INITDIALOG: {
    const auto icon = LoadIconW(utl::GetInstance(), MAKEINTRESOURCEW(IDI_ICON_COG));
    SendMessageW(_hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);

    SetWindowTextW(_hwnd_PROJECT_NAME, L"OpenHashTab " OHT_VERSION);

    utl::SetWindowTextStringFromTable(_hwnd, IDS_SETTINGS_TITLE);
    utl::SetWindowTextStringFromTable(_hwnd_BUTTON_CHECK_FOR_UPDATES, IDS_UPDATE_CHECK);

    const auto fg_text = utl::GetString(IDS_FOREGROUND);
    const auto bg_text = utl::GetString(IDS_BACKGROUND);

    for (const auto& e : HASH_COLOR_SETTING_MAP) {
      const auto wnd = GetDlgItem(_hwnd, e.settings_dlg_group);
      const auto str = utl::GetString(e.settings_dlg_group_str);
      SetWindowTextW(wnd, str.c_str());
      SetWindowTextW(GetDlgItem(_hwnd, e.settings_dlg_fg_check), fg_text.c_str());
      SetWindowTextW(GetDlgItem(_hwnd, e.settings_dlg_bg_check), bg_text.c_str());
    }

    UpdateColorItems();

    utl::SetFontForChildren(_hwnd, _font.get());

    const auto list = _hwnd_ALGORITHM_LIST;
    ListView_SetExtendedListViewStyleEx(list, LVS_EX_CHECKBOXES, LVS_EX_CHECKBOXES);
    auto width = 0;
    for (const auto& algorithm : HashAlgorithm::All()) {
      auto name = UTF8ToWide(algorithm.name);
      width = std::max(width, ListView_GetStringWidth(list, name.c_str()));
      LVITEMW lvitem{};
      lvitem.mask = LVIF_PARAM;
      lvitem.iItem = INT_MAX;
      lvitem.lParam = reinterpret_cast<LPARAM>(&algorithm);
      const auto item = ListView_InsertItem(list, &lvitem);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wextra-semi-stmt"
      ListView_SetItemText(list, item, 0, name.data());
      ListView_SetCheckState(list, item, _settings->algorithms[algorithm.id]);
#pragma clang diagnostic pop
    }

    // Leave room for the checkbox and padding.
    ListView_SetColumnWidth(list, 0, (intptr_t)width + utl::GetDPIScaledPixels(list, 40));

    for (const auto& ctl : s_boxes) {
      const auto ctl_hwnd = GetDlgItem(_hwnd, ctl.control_id);
      Button_SetCheck(ctl_hwnd, _settings->*ctl.setting);
      SetWindowTextW(ctl_hwnd, utl::GetString(ctl.string_id).c_str());
    }

    UpdateCheckboxAvailability();

    _done_setup = true;
    return FALSE; // Prevent the dialog manager from focusing a default control
  }

  case WM_COMMAND: {
    const auto id = LOWORD(wParam);
    const auto code = HIWORD(wParam);
    if (code == BN_CLICKED && (id == IDOK || id == IDCANCEL)) {
      EndDialog(_hwnd, LOWORD(wParam));
      return TRUE;
    }
    if (code == BN_CLICKED && id == IDC_BUTTON_CHECK_FOR_UPDATES) {
      // Unversioned dev builds have version 0.0.0.
      if constexpr (k_current_version == utl::Version{}) {
        MessageBoxW(
          _hwnd,
          utl::GetString(IDS_UPDATE_DEV_BUILD).c_str(),
          utl::GetString(IDS_ERROR).c_str(),
          MB_OK | MB_ICONERROR
        );
      } else {
        Button_Enable(_hwnd_BUTTON_CHECK_FOR_UPDATES, false);
        _latest_version = wnd::RunInBackground(_hwnd, wnd::WM_APP_UPDATE_CHECK_FINISHED, &utl::GetLatestVersion);
      }
      break;
    }
    if (code == BN_CLICKED) {
      for (const auto& ctl : s_boxes)
        if (id == ctl.control_id)
          (_settings->*ctl.setting).Set(BST_CHECKED == Button_GetCheck(GetDlgItem(_hwnd, ctl.control_id)));

      UpdateCheckboxAvailability();

      for (const auto& e : HASH_COLOR_SETTING_MAP) {
        bool changed = true;
        if (id == e.settings_dlg_fg_check)
          (_settings->*e.fg_enabled).Set(BST_CHECKED == Button_GetCheck(GetDlgItem(_hwnd, e.settings_dlg_fg_check)));
        else if (id == e.settings_dlg_bg_check)
          (_settings->*e.bg_enabled).Set(BST_CHECKED == Button_GetCheck(GetDlgItem(_hwnd, e.settings_dlg_bg_check)));
        else if (id == e.settings_dlg_fg_btn)
          changed = DoColorButton(_hwnd, _settings->*e.fg_color);
        else if (id == e.settings_dlg_bg_btn)
          changed = DoColorButton(_hwnd, _settings->*e.bg_color);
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
    if (pnmhdr->idFrom == IDC_ALGORITHM_LIST && pnmhdr->code == LVN_ITEMCHANGED && _done_setup) {
      const auto pnmlv = reinterpret_cast<LPNMLISTVIEW>(lParam);
      if (!(pnmlv->uChanged & LVIF_STATE) || !((pnmlv->uOldState ^ pnmlv->uNewState) & LVIS_STATEIMAGEMASK))
        return TRUE;
      const auto idx = pnmlv->iItem;
      const auto list = pnmhdr->hwndFrom;
      const auto check = static_cast<bool>(ListView_GetCheckState(list, idx));
      LVITEMW lvitem{};
      lvitem.mask = LVIF_PARAM;
      lvitem.iItem = idx;
      ListView_GetItem(list, &lvitem);
      const auto algorithm = reinterpret_cast<const HashAlgorithm*>(lvitem.lParam);
      _settings->algorithms[algorithm->id].Set(check);
      return TRUE;
    } else if (pnmhdr->idFrom == IDC_PROJECT_LINK && (pnmhdr->code == NM_CLICK || pnmhdr->code == NM_RETURN)) {
      const auto pnmlink = (PNMLINK)pnmhdr;
      ShellExecuteW(
        nullptr,
        L"open",
        pnmlink->item.szUrl,
        nullptr,
        nullptr,
        SW_SHOW
      );
      return TRUE;
    }
    break;

  case wnd::WM_APP_UPDATE_CHECK_FINISHED:
    if (wParam == wnd::k_user_magic_wparam && _latest_version.valid()) {
      Button_Enable(_hwnd_BUTTON_CHECK_FOR_UPDATES, true);
      try {
        if (const auto v = _latest_version.get(); v > k_current_version)
          MessageBoxW(
            _hwnd,
            utl::FormatString(IDS_UPDATE_AVAILABLE, v.major, v.minor, v.patch).c_str(),
            L"OpenHashTab",
            MB_OK | MB_ICONINFORMATION
          );
        else
          MessageBoxW(
            _hwnd,
            utl::GetString(IDS_UPDATE_NEWEST).c_str(),
            L"OpenHashTab",
            MB_OK
          );
      } catch (const std::runtime_error& e) {
        MessageBoxW(
          _hwnd,
          UTF8ToWide(e.what()).c_str(),
          utl::GetString(IDS_ERROR).c_str(),
          MB_ICONERROR | MB_OK
        );
      }
    }
    break;

  case WM_CTLCOLORSTATIC:
    for (const auto [e, sample] : std::views::zip(HASH_COLOR_SETTING_MAP, _samples)) {
      if ((HWND)lParam == sample) {
        auto hdc = (HDC)wParam;

        if (_settings->*e.fg_enabled)
          SetTextColor(hdc, _settings->*e.fg_color);
        else
          SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));

        if (_settings->*e.bg_enabled)
          SetBkColor(hdc, _settings->*e.bg_color);
        else
          SetBkColor(hdc, GetSysColor(COLOR_WINDOW));

        return (INT_PTR)GetSysColorBrush(COLOR_WINDOW);
      }
    }
    break;
  default:
    break;
  }
  return FALSE;
}
