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
#include "Settings.h"

#include "utl.h"

static constexpr auto k_reg_path = L"Software\\OpenHashTab";

// Reads a machine-wide policy DWORD from the 64-bit HKLM registry view.
DWORD detail::GetMachineSettingDWORD(const char* name, DWORD default_value) {
  HKEY key;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, k_reg_path, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
    return default_value;

  DWORD value;
  DWORD size = sizeof(value);
  const auto status = RegGetValueW(
    key,
    nullptr,
    utl::UTF8ToWide(name).c_str(),
    RRF_RT_REG_DWORD,
    nullptr,
    &value,
    &size
  );
  RegCloseKey(key);
  return status == ERROR_SUCCESS ? value : default_value;
}

DWORD detail::GetSettingDWORD(const char* name, DWORD default_value) {
  DWORD value;
  DWORD size = sizeof(value);
  const auto status = RegGetValueW(
    HKEY_CURRENT_USER,
    k_reg_path,
    utl::UTF8ToWide(name).c_str(),
    RRF_RT_REG_DWORD,
    nullptr,
    &value,
    &size
  );
  return status == ERROR_SUCCESS ? value : default_value;
}

void detail::SetSettingDWORD(const char* name, DWORD new_value) {
  RegSetKeyValueW(
    HKEY_CURRENT_USER,
    k_reg_path,
    utl::UTF8ToWide(name).c_str(),
    REG_DWORD,
    &new_value,
    sizeof(new_value)
  );
}

std::wstring detail::GetSettingString(const char* name) {
  const auto value_name = utl::UTF8ToWide(name);
  std::wstring value;
  DWORD size = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, k_reg_path, value_name.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS) {
    value.resize(size / sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, k_reg_path, value_name.c_str(), RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS)
      value.clear();
    // RegGetValueW's byte count includes the null terminator.
    value.resize(wcslen(value.c_str()));
  }
  return value;
}

Settings::Settings() {
  HashAlgorithm::Selection defaults{};
  for (const auto id : {HashAlgorithm::Md5, HashAlgorithm::Sha1, HashAlgorithm::Sha256, HashAlgorithm::Sha512})
    defaults[id] = true;
  for (const auto& algorithm : HashAlgorithm::All())
    algorithms[algorithm.id].Init(algorithm.name, defaults[algorithm.id]);
}
