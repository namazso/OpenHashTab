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
#include "Harness.h"

#include <cstdlib>
#include <format>

using namespace test;

namespace {
  constexpr std::wstring_view k_verbatim = L"\\\\?\\";

  // Links are removed instead of what they lead to
  void Remove(const std::wstring& win32) {
    WIN32_FIND_DATAW data;
    const auto find = FindFirstFileW((win32 + L"\\*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
      do {
        const std::wstring_view name = data.cFileName;
        if (name == L"." || name == L"..")
          continue;
        const auto child = win32 + L"\\" + data.cFileName;
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
          DeleteFileW(child.c_str());
        else if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
          RemoveDirectoryW(child.c_str());
        else
          Remove(child);
      } while (FindNextFileW(find, &data));
      FindClose(find);
    }
    RemoveDirectoryW(win32.c_str());
  }
} // namespace

testing::AssertionResult test::StatusEq(const char* got_text, const char* wanted_text, NTSTATUS got, NTSTATUS wanted) {
  if (got == wanted)
    return testing::AssertionSuccess();
  return testing::AssertionFailure() << std::format(
           "Expected equality of these values:\n  {}\n    Which is: {:08X}\n  {}\n    Which is: {:08X}",
           got_text,
           static_cast<ULONG>(got),
           wanted_text,
           static_cast<ULONG>(wanted)
         );
}

Scratch::Scratch() {
  // The directory for temporary files may be given by its short names, which would not be the names that the
  // file system has for what is made in it
  wchar_t temp[MAX_PATH + 1];
  wchar_t temp_long[MAX_PATH + 1];
  if (!GetTempPathW(MAX_PATH + 1, temp) || !GetLongPathNameW(temp, temp_long, MAX_PATH + 1)) {
    ADD_FAILURE() << "No directory for temporary files";
    return;
  }
  _win32 = temp_long + (L"NtFileTests-" + std::to_wstring(GetCurrentProcessId()));
  Remove(Win32());
  EXPECT_NE(CreateDirectoryW(Win32().c_str(), nullptr), 0) << "Can not make " << _win32;
}

Scratch::~Scratch() {
  Remove(Win32());
}

std::wstring Scratch::Win32(std::wstring_view name) const {
  auto win32 = std::wstring{k_verbatim} + _win32;
  if (!name.empty()) {
    win32 += L'\\';
    win32 += name;
  }
  return win32;
}

nt::Path Scratch::Path(std::wstring_view name) const {
  nt::Path path;
  EXPECT_TRUE(NT_SUCCESS(nt::Path::FromWin32(Win32(name), path))) << "the path of a scratch file";
  return path;
}

void Scratch::MakeDirectory(std::wstring_view name) const {
  EXPECT_NE(CreateDirectoryW(Win32(name).c_str(), nullptr), 0) << "making a directory";
}

void Scratch::MakeFile(std::wstring_view name, std::string_view content) const {
  const auto file = CreateFileW(Win32(name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  EXPECT_NE(file, INVALID_HANDLE_VALUE) << "making a file";
  if (file == INVALID_HANDLE_VALUE)
    return;
  DWORD written = 0;
  EXPECT_NE(::WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr), 0) << "writing a file";
  CloseHandle(file);
}

bool Scratch::MakeLink(std::wstring_view name, std::wstring_view target, const wchar_t* kind) const {
  // mklink is a part of cmd, which takes no \\?\ paths
  const auto command = std::wstring{L"mklink "} + kind + L" \"" + _win32 + L'\\' + std::wstring{name}
                       + L"\" \"" + _win32 + L'\\' + std::wstring{target} + L"\" >nul 2>&1";
  return _wsystem(command.c_str()) == 0;
}
