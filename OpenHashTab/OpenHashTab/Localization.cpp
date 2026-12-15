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

#include "Localization.h"

#include "Settings.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cwchar>
#include <format>
#include <iterator>
#include <string>
#include <vector>

namespace {
  struct Locale {
    // Windows BCP-47 tag (e.g. "en-US" or "en").
    const wchar_t* name;
    // Returns nullptr if the string is missing in this locale.
    const wchar_t* (*string)(StringId id);
  };

// Generated from ../Localization/strings.json; k_locales[0] is English (complete fallback).
#include <Localization.inc>

  using LocaleList = std::array<const Locale*, std::size(k_locales)>;

  // Fails compilation if any translation's format string doesn't match Args.
  template <typename... Args>
  consteval bool IsFormatStringFor(StringId id) {
    for (const auto& locale : k_locales)
      if (const auto text = locale.string(id))
        (void)std::wformat_string<Args...>{text};
    return true;
  }

  // Validate all format strings passed to FormatString across every locale.
  static_assert(IsFormatStringFor<std::wstring, unsigned>(IDS_SUMMARY_LINE));
  static_assert(IsFormatStringFor<uint16_t, uint16_t, uint16_t>(IDS_UPDATE_AVAILABLE));
} // namespace

static std::vector<std::wstring> PreferredLanguages() {
  std::vector<std::wstring> languages;

  // Walk parent locales for LanguageOverride just like MUI does, guarding against custom-locale cycles.
  auto name = GetLanguageOverride();
  while (!name.empty() && !std::ranges::contains(languages, name)) {
    languages.push_back(name);
    wchar_t parent[LOCALE_NAME_MAX_LENGTH];
    if (!GetLocaleInfoEx(name.c_str(), LOCALE_SPARENT, parent, static_cast<int>(std::size(parent))))
      break;
    name = parent;
  }

  // Match the Windows resource loader's full fallback chain, including neutral languages.
  constexpr DWORD k_flags = MUI_LANGUAGE_NAME | MUI_MERGE_USER_FALLBACK | MUI_MERGE_SYSTEM_FALLBACK;
  ULONG count = 0;
  ULONG size = 0;
  if (GetThreadPreferredUILanguages(k_flags, &count, nullptr, &size)) {
    std::wstring buffer(size, L'\0');
    if (GetThreadPreferredUILanguages(k_flags, &count, buffer.data(), &size))
      for (auto language = buffer.c_str(); *language; language += wcslen(language) + 1)
        languages.emplace_back(language);
  }

  return languages;
}

// Build the fallback locale list in preference order, ending with English.
static LocaleList PickLocales() {
  LocaleList picked{};
  auto end = picked.begin();
  const auto pick = [&](const Locale& locale) {
    if (!std::ranges::contains(picked.begin(), end, &locale))
      *end++ = &locale;
  };

  for (const auto& language : PreferredLanguages())
    for (const auto& locale : k_locales)
      if (_wcsicmp(language.c_str(), locale.name) == 0)
        pick(locale);
  pick(k_locales[0]);

  return picked;
}

const wchar_t* GetString(StringId id) {
  static const auto locales = PickLocales();
  for (const auto locale : locales)
    if (locale)
      if (const auto text = locale->string(id))
        return text;
  return L"";
}

std::wstring GetPlainString(StringId id) {
  std::wstring text{GetString(id)};
  // Strips both '&' markers and East Asian "(&X)" access-key suffixes.
  SHStripMneumonicW(text.data());
  text.resize(wcslen(text.c_str()));
  return text;
}
