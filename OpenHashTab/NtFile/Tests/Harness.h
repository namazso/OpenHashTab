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
#include <phnt_windows.h>

#include <phnt.h>

#include <NtFile.h>

#include <string>
#include <string_view>

namespace test {
  void Check(const char* what, bool condition);

  void Equal(const char* what, std::wstring_view got, std::wstring_view wanted);

  void Equal(const char* what, NTSTATUS got, NTSTATUS wanted);

  // A directory for the files of a test, which is removed with all that is in it at the end
  class Scratch {
    std::wstring _win32;

  public:
    Scratch();
    ~Scratch();

    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    // The Win32 path of what the name is in the directory, or of the directory if there is no name. It has the
    // prefix that lets Win32 take a path of any length.
    [[nodiscard]] std::wstring Win32(std::wstring_view name = {}) const;

    [[nodiscard]] nt::Path Path(std::wstring_view name = {}) const;

    void MakeDirectory(std::wstring_view name) const;

    void MakeFile(std::wstring_view name, std::string_view content = {}) const;

    // Whether it could be made, which takes a privilege for a symbolic link
    [[nodiscard]] bool MakeLink(std::wstring_view name, std::wstring_view target, const wchar_t* kind) const;
  };

  void TestPath();
  void TestFile();
} // namespace test
