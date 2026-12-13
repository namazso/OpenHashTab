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

#include <gtest/gtest.h>

#include <string>
#include <string_view>

// Like EXPECT_EQ, but prints NTSTATUS values in hex.
#define EXPECT_STATUS_EQ(got, wanted) EXPECT_PRED_FORMAT2(::test::StatusEq, got, wanted)

namespace test {
  testing::AssertionResult StatusEq(const char* got_text, const char* wanted_text, NTSTATUS got, NTSTATUS wanted);

  // Temporary test directory cleaned up on destruction.
  class Scratch {
    std::wstring _win32;

  public:
    Scratch();
    ~Scratch();

    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    // Returns a \\?\-prefixed Win32 path inside the scratch directory (or the directory itself).
    [[nodiscard]] std::wstring Win32(std::wstring_view name = {}) const;

    [[nodiscard]] nt::Path Path(std::wstring_view name = {}) const;

    void MakeDirectory(std::wstring_view name) const;

    void MakeFile(std::wstring_view name, std::string_view content = {}) const;

    // Returns false if link creation fails (symlinks require privilege or Developer Mode).
    [[nodiscard]] bool MakeLink(std::wstring_view name, std::wstring_view target, const wchar_t* kind) const;
  };
} // namespace test
