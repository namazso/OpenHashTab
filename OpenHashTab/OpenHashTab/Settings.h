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
#include <HashAlgorithm.h>

namespace detail {
  DWORD GetMachineSettingDWORD(const char* name, DWORD default_value);
  DWORD GetSettingDWORD(const char* name, DWORD default_value);
  void SetSettingDWORD(const char* name, DWORD new_value);
  // Empty if the value does not exist or is not a string.
  std::wstring GetSettingString(const char* name);
}

// Registry-backed integer/bool setting stored as a HKCU REG_DWORD.
template <typename T>
  requires std::integral<T> && (sizeof(T) <= sizeof(DWORD))
class RegistrySetting {
  const char* _key{};
  T _value{};

  // Any non-zero REG_DWORD value converts to true for bool settings.
  void Load(T default_value) { _value = static_cast<T>(detail::GetSettingDWORD(_key, static_cast<DWORD>(default_value))); }

  void Store() { detail::SetSettingDWORD(_key, static_cast<DWORD>(_value)); }

public:
  constexpr RegistrySetting() = default;

  RegistrySetting(const char* key, T default_value)
      : _key(key) {
    Load(default_value);
  }

  void Init(const char* key, T default_value) {
    _key = key;
    Load(default_value);
  }

  operator T() const { return _value; }

  [[nodiscard]] T Get() const { return _value; }

  void Set(T v) {
    _value = v;
    Store();
  }
};

struct Settings {
  Settings();

  RegistrySetting<bool> algorithms[HashAlgorithm::k_count]{};

  RegistrySetting<bool> display_uppercase{"DisplayUppercase", true};
  RegistrySetting<bool> display_monospace{"DisplayMonospace", true};
  RegistrySetting<bool> look_for_sumfiles{"LookForSumfiles", false};
  RegistrySetting<bool> sumfile_uppercase{"SumfileUppercase", true};
  RegistrySetting<bool> sumfile_lf{"SumfileLF", true};
  RegistrySetting<bool> sumfile_double_space{"SumfileDoubleSpace", false};
  RegistrySetting<bool> sumfile_slashes{"SumfileForwardSlash", true};
  RegistrySetting<bool> sumfile_dot_hash{"SumfileDotHashCompat", true};
  RegistrySetting<bool> sumfile_banner{"SumfileBanner", true};
  RegistrySetting<bool> sumfile_banner_date{"SumfileBannerDate", false};
  RegistrySetting<bool> virustotal_tos{"VTToS", false};
  RegistrySetting<bool> autoenable{"ClipboardAutoenable", true};
  RegistrySetting<bool> autoenable_if_none{"ClipboardAutoenableIfNone", true};
  RegistrySetting<bool> autoenable_exclusive{"ClipboardAutoenableExclusive", false};
  RegistrySetting<bool> check_autoformat{"CheckAgainstAutoformat", false};
  RegistrySetting<bool> check_strict{"CheckAgainstStruct", false};
  RegistrySetting<bool> hash_sumfile_too{"HashSumfileToo", false};
  RegistrySetting<bool> sumfile_algorithm_only{"SumfileAlgorithmOnly", true};

  // Row color settings. Defaults:
  //   Unknown  - system colors
  //   Match    - green bg, white text (matching secure algorithm)
  //   Mismatch - red bg, white text (all algorithms)
  //   Insecure - orange bg, white text (matching insecure algorithm)
  //   Error    - system bg, red text

  RegistrySetting<bool> unknown_fg_enabled{"UnknownFgEnabled", false};
  RegistrySetting<COLORREF> unknown_fg_color{"UnknownFgColor", RGB(0, 0, 0)};
  RegistrySetting<bool> unknown_bg_enabled{"UnknownBgEnabled", false};
  RegistrySetting<COLORREF> unknown_bg_color{"UnknownBgColor", RGB(255, 255, 255)};

  RegistrySetting<bool> match_fg_enabled{"MatchFgEnabled", true};
  RegistrySetting<COLORREF> match_fg_color{"MatchFgColor", RGB(255, 255, 255)};
  RegistrySetting<bool> match_bg_enabled{"MatchBgEnabled", true};
  RegistrySetting<COLORREF> match_bg_color{"MatchBgColor", RGB(45, 170, 23)};

  RegistrySetting<bool> mismatch_fg_enabled{"MismatchFgEnabled", true};
  RegistrySetting<COLORREF> mismatch_fg_color{"MismatchFgColor", RGB(255, 255, 255)};
  RegistrySetting<bool> mismatch_bg_enabled{"MismatchBgEnabled", true};
  RegistrySetting<COLORREF> mismatch_bg_color{"MismatchBgColor", RGB(230, 55, 23)};

  RegistrySetting<bool> insecure_fg_enabled{"InsecureFgEnabled", true};
  RegistrySetting<COLORREF> insecure_fg_color{"InsecureFgColor", RGB(255, 255, 255)};
  RegistrySetting<bool> insecure_bg_enabled{"InsecureBgEnabled", true};
  RegistrySetting<COLORREF> insecure_bg_color{"InsecureBgColor", RGB(170, 82, 23)};

  RegistrySetting<bool> error_fg_enabled{"ErrorFgEnabled", true};
  RegistrySetting<COLORREF> error_fg_color{"ErrorFgColor", RGB(255, 55, 23)};
  RegistrySetting<bool> error_bg_enabled{"ErrorBgEnabled", false};
  RegistrySetting<COLORREF> error_bg_color{"ErrorBgColor", RGB(255, 255, 255)};
};
