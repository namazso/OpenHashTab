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
#include "DarkMode.h"
#include "Resource.h"
#include "UpdateCheck.h"
#include "Window.h"

#include <future>

struct Settings;

// Modal settings dialog; writes changes directly to Settings as controls are toggled.
class SettingsDialog {
  HWND _hwnd;

  MAKE_IDC_MEMBER(_hwnd, BUTTON_CHECK_FOR_UPDATES);
  MAKE_IDC_MEMBER(_hwnd, LIST_ALGORITHM);

  MAKE_IDC_MEMBER(_hwnd, CHECK_SUMFILE_BANNER);
  MAKE_IDC_MEMBER(_hwnd, CHECK_SUMFILE_BANNER_DATE);

  MAKE_IDC_MEMBER(_hwnd, CHECK_AUTOENABLE);
  MAKE_IDC_MEMBER(_hwnd, CHECK_AUTOENABLE_IF_NONE);
  MAKE_IDC_MEMBER(_hwnd, CHECK_AUTOENABLE_EXCLUSIVE);

  MAKE_IDC_MEMBER(_hwnd, STATIC_PROJECT_NAME);

  Settings* _settings;
  const DarkMode _dark;
  utl::UniqueFont _font{utl::GetDpiScaledFont()};
  bool _done_setup = false;
  std::future<NetworkResult<Version>> _latest_version{};

  void UpdateCheckboxAvailability();
  void UpdateColorItems();

public:
  SettingsDialog(HWND hwnd, Settings& settings)
      : _hwnd(hwnd)
      , _settings(&settings) {}

  INT_PTR DialogProc(UINT msg, WPARAM wparam, LPARAM lparam);
};
