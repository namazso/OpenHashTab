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

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

enum class HashColorType : uint8_t {
  Error,
  Match,
  Insecure,
  Mismatch,
  Unknown
};

inline constexpr size_t k_hash_color_types = std::to_underlying(HashColorType::Unknown) + 1;

// Registry helper for settings under HKCU\Software\OpenHashTab.
class RegistrySettingStore {
protected:
  static DWORD Read(const char* name, DWORD default_value);
  static void Write(const char* name, DWORD value);
  // Empty if unset.
  static std::wstring ReadString(const char* name);
  static void WriteString(const char* name, const std::wstring& value);
};

// Registry-backed integer/bool setting stored as a HKCU REG_DWORD.
template <typename T>
  requires std::integral<T> && (sizeof(T) <= sizeof(DWORD))
class RegistrySetting : RegistrySettingStore {
  const char* _name{};
  T _value{};

  // Any non-zero REG_DWORD value converts to true for bool settings.
  void Load(T default_value) { _value = static_cast<T>(Read(_name, static_cast<DWORD>(default_value))); }

  void Store() { Write(_name, static_cast<DWORD>(_value)); }

public:
  constexpr RegistrySetting() = default;

  RegistrySetting(const char* name, T default_value)
      : _name(name) {
    Load(default_value);
  }

  void Init(const char* name, T default_value) {
    _name = name;
    Load(default_value);
  }

  operator T() const { return _value; }

  [[nodiscard]] T Get() const { return _value; }

  void Set(T value) {
    _value = value;
    Store();
  }
};

// String setting stored as a HKCU REG_SZ (empty if unset).
class RegistryStringSetting : RegistrySettingStore {
  const char* _name;
  std::wstring _value;

public:
  explicit RegistryStringSetting(const char* name)
      : _name(name)
      , _value(ReadString(name)) {}

  [[nodiscard]] const std::wstring& Get() const { return _value; }

  void Set(std::wstring value) {
    _value = std::move(value);
    WriteString(_name, _value);
  }
};

struct ColorSetting {
  RegistrySetting<bool> fg_enabled;
  RegistrySetting<COLORREF> fg_color;
  RegistrySetting<bool> bg_enabled;
  RegistrySetting<COLORREF> bg_color;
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

  // Last used export format name.
  RegistryStringSetting export_format{"ExportFormat"};

  // List column widths in 96-DPI pixels.
  RegistrySetting<int> column_width_name{"ColumnWidthName", 140};
  RegistrySetting<int> column_width_algorithm{"ColumnWidthAlgorithm", 80};
  RegistrySetting<int> column_width_hash{"ColumnWidthHash", 1100};
  // Standalone window size in 96-DPI pixels (0 = default).
  RegistrySetting<int> window_width{"WindowWidth", 0};
  RegistrySetting<int> window_height{"WindowHeight", 0};

  // Indexed by HashColorType. Defaults:
  //   Unknown  - system colors (no expected hash)
  //   Match    - green bg, white text (matched secure algorithm)
  //   Insecure - orange bg, white text (matched insecure algorithm)
  //   Mismatch - red bg, white text (mismatched file)
  //   Error    - system bg, red text
  std::array<ColorSetting, k_hash_color_types> colors;

  [[nodiscard]] ColorSetting& Color(HashColorType type) { return colors[std::to_underlying(type)]; }

  [[nodiscard]] const ColorSetting& Color(HashColorType type) const { return colors[std::to_underlying(type)]; }
};

// Reads HKCU\Software\OpenHashTab\LanguageOverride, or empty if unset.
std::wstring GetLanguageOverride();

// Checks HKLM\Software\OpenHashTab\ForceDisableVT.
bool IsVirusTotalDisabledByPolicy();
