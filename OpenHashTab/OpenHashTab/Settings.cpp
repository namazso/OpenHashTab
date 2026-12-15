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

#include "Settings.h"

#include <Utf8.h>

#include <cwchar>
#include <string>

static constexpr auto k_registry_path = L"Software\\OpenHashTab";

DWORD RegistrySettingStore::Read(const char* name, DWORD default_value) {
  DWORD value;
  DWORD size = sizeof(value);
  const auto status = RegGetValueW(
    HKEY_CURRENT_USER,
    k_registry_path,
    Utf8ToWide(name).c_str(),
    RRF_RT_REG_DWORD,
    nullptr,
    &value,
    &size
  );
  return status == ERROR_SUCCESS ? value : default_value;
}

void RegistrySettingStore::Write(const char* name, DWORD value) {
  RegSetKeyValueW(
    HKEY_CURRENT_USER,
    k_registry_path,
    Utf8ToWide(name).c_str(),
    REG_DWORD,
    &value,
    sizeof(value)
  );
}

std::wstring RegistrySettingStore::ReadString(const char* name) {
  const auto value_name = Utf8ToWide(name);
  std::wstring value;
  DWORD size = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, k_registry_path, value_name.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS) {
    value.resize(size / sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, k_registry_path, value_name.c_str(), RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS)
      value.clear();
    // RegGetValueW includes the null terminator in size.
    value.resize(wcslen(value.c_str()));
  }
  return value;
}

void RegistrySettingStore::WriteString(const char* name, const std::wstring& value) {
  RegSetKeyValueW(
    HKEY_CURRENT_USER,
    k_registry_path,
    Utf8ToWide(name).c_str(),
    REG_SZ,
    value.c_str(),
    static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))
  );
}

Settings::Settings() {
  HashAlgorithm::Selection defaults{};
  for (const auto id : {HashAlgorithm::Md5, HashAlgorithm::Sha1, HashAlgorithm::Sha256, HashAlgorithm::Sha512})
    defaults[id] = true;
  for (const auto& algorithm : HashAlgorithm::All())
    algorithms[algorithm.id].Init(algorithm.name, defaults[algorithm.id]);

  // clang-format off
  Color(HashColorType::Unknown) = {
    {"UnknownFgEnabled",  false}, {"UnknownFgColor",  RGB(  0,   0,   0)},
    {"UnknownBgEnabled",  false}, {"UnknownBgColor",  RGB(255, 255, 255)},
  };
  Color(HashColorType::Match) = {
    {"MatchFgEnabled",    true},  {"MatchFgColor",    RGB(255, 255, 255)},
    {"MatchBgEnabled",    true},  {"MatchBgColor",    RGB( 45, 170,  23)},
  };
  Color(HashColorType::Insecure) = {
    {"InsecureFgEnabled", true},  {"InsecureFgColor", RGB(255, 255, 255)},
    {"InsecureBgEnabled", true},  {"InsecureBgColor", RGB(170,  82,  23)},
  };
  Color(HashColorType::Mismatch) = {
    {"MismatchFgEnabled", true},  {"MismatchFgColor", RGB(255, 255, 255)},
    {"MismatchBgEnabled", true},  {"MismatchBgColor", RGB(230,  55,  23)},
  };
  Color(HashColorType::Error) = {
    {"ErrorFgEnabled",    true},  {"ErrorFgColor",    RGB(255,  55,  23)},
    {"ErrorBgEnabled",    false}, {"ErrorBgColor",    RGB(255, 255, 255)},
  };
  // clang-format on
}

std::wstring GetLanguageOverride() {
  return RegistryStringSetting{"LanguageOverride"}.Get();
}

bool IsVirusTotalDisabledByPolicy() {
  // Always read the 64-bit registry view for machine policy.
  HKEY key;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, k_registry_path, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
    return false;

  DWORD value = 0;
  DWORD size = sizeof(value);
  const auto status = RegGetValueW(key, nullptr, L"ForceDisableVT", RRF_RT_REG_DWORD, nullptr, &value, &size);
  RegCloseKey(key);
  return status == ERROR_SUCCESS && value != 0;
}
