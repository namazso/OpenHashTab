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

using namespace std::string_view_literals;
using namespace test;

namespace {
  nt::Path Make(std::wstring_view win32) {
    nt::Path path;
    EXPECT_TRUE(NT_SUCCESS(nt::Path::FromWin32(win32, path))) << "a path to test with";
    return path;
  }

  void Win32(const char* what, std::wstring_view win32, std::wstring_view wanted) {
    nt::Path path;
    EXPECT_STATUS_EQ(nt::Path::FromWin32(win32, path), STATUS_SUCCESS) << what;
    EXPECT_EQ(path.String(), wanted) << what;
  }

  void NotWin32(const char* what, std::wstring_view win32) {
    nt::Path path;
    EXPECT_FALSE(NT_SUCCESS(nt::Path::FromWin32(win32, path))) << what;
    EXPECT_TRUE(path.IsEmpty()) << what;
  }

  void Resolved(const char* what, const nt::Path& directory, std::wstring_view name, std::wstring_view wanted) {
    nt::Path path;
    EXPECT_STATUS_EQ(directory.Resolve(name, path), STATUS_SUCCESS) << what;
    EXPECT_EQ(path.String(), wanted) << what;
  }

  TEST(Path, FromWin32) {
    Win32("drive", L"C:\\dir\\file.txt", L"\\??\\C:\\dir\\file.txt");
    Win32("drive in lower case", L"c:\\dir", L"\\??\\C:\\dir");
    Win32("root", L"C:\\", L"\\??\\C:\\");
    Win32("slashes", L"C:/dir//sub/", L"\\??\\C:\\dir\\sub");
    Win32("dots", L"C:\\a\\.\\b\\..\\c", L"\\??\\C:\\a\\c");
    Win32("above the root", L"C:\\..\\..\\a", L"\\??\\C:\\a");
    Win32("dot and blank at the end", L"C:\\dir\\file. ", L"\\??\\C:\\dir\\file");

    Win32("share", L"\\\\server\\share\\dir\\file", L"\\??\\UNC\\server\\share\\dir\\file");
    Win32("root of a share", L"\\\\server\\share", L"\\??\\UNC\\server\\share\\");
    Win32("above a share", L"//server/share/../../a", L"\\??\\UNC\\server\\share\\a");

    Win32("as it is", L"\\\\?\\C:\\dir\\file. ", L"\\??\\C:\\dir\\file. ");
    Win32("as it is, in lower case", L"\\\\?\\c:\\dir\\", L"\\??\\C:\\dir");
    Win32("share as it is", L"\\\\?\\unc\\server\\share\\x", L"\\??\\UNC\\server\\share\\x");
    Win32("volume", L"\\\\?\\Volume{01234567-89ab-cdef-0123-456789abcdef}\\x", L"\\??\\Volume{01234567-89ab-cdef-0123-456789abcdef}\\x");
    Win32("root of a volume", L"\\\\?\\Volume{01234567-89ab-cdef-0123-456789abcdef}", L"\\??\\Volume{01234567-89ab-cdef-0123-456789abcdef}\\");
    Win32("device", L"\\\\.\\C:\\dir\\..\\x", L"\\??\\C:\\x");
    Win32("share by its device", L"\\\\.\\UNC\\server\\share\\x\\", L"\\??\\UNC\\server\\share\\x");

    NotWin32("nothing", L"");
    NotWin32("nothing after the prefix", L"\\\\?\\");
    NotWin32("empty name", L"\\\\?\\C:\\a\\\\b");
    NotWin32("dots that Win32 was told to leave", L"\\\\?\\C:\\a\\..\\b");
    NotWin32("null character", L"C:\\a\0b"sv);
    NotWin32("null character after the prefix", L"\\\\?\\C:\\a\0b"sv);
    NotWin32("too long", L"C:\\" + std::wstring(40000, L'a'));

    // Without the current directory changing in between, as nothing here does
    wchar_t current[MAX_PATH + 1];
    if (GetCurrentDirectoryW(MAX_PATH + 1, current)) {
      Win32("relative", L"x\\..\\y\\z.txt", (Make(current) / L"y" / L"z.txt").String());
      Win32("current directory", L".", Make(current).String());
    }

    // What Win32 only opens for a process that asks for long paths
    std::wstring long_win32 = L"C:";
    std::wstring long_nt = L"\\??\\C:";
    for (auto i = 0; i < 2000; ++i) {
      long_win32 += L"/0123456789abcde";
      long_nt += L"\\0123456789abcde";
    }
    Win32("long", long_win32, long_nt);
    Win32("long, as it is", L"\\\\?\\" + long_nt.substr(4), long_nt);
  }

  TEST(Path, ToWin32) {
    EXPECT_EQ(Make(L"c:/dir/file").ToWin32(), L"C:\\dir\\file") << "drive";
    EXPECT_EQ(Make(L"C:\\").ToWin32(), L"C:\\") << "root";
    EXPECT_EQ(Make(L"\\\\server\\share\\dir").ToWin32(), L"\\\\server\\share\\dir") << "share";
    EXPECT_EQ(Make(L"\\\\server\\share").ToWin32(), L"\\\\server\\share\\") << "root of a share";
    EXPECT_EQ(Make(L"\\\\?\\Volume{0}\\x").ToWin32(), L"\\\\?\\Volume{0}\\x") << "volume";
    EXPECT_EQ(nt::Path{}.ToWin32(), L"") << "nothing";
  }

  TEST(Path, Parts) {
    const auto file = Make(L"C:\\dir\\sub\\file.txt");
    EXPECT_FALSE(file.IsRoot()) << "not a root";
    EXPECT_EQ(file.Name(), L"file.txt") << "name";
    EXPECT_EQ(file.Parent().String(), L"\\??\\C:\\dir\\sub") << "parent";
    EXPECT_EQ(Make(L"C:\\dir").Parent().String(), L"\\??\\C:\\") << "parent of a directory of the root";
    EXPECT_EQ((file.Parent() / L"other").String(), L"\\??\\C:\\dir\\sub\\other") << "child";
    EXPECT_EQ(file.Root().String(), L"\\??\\C:\\") << "root of a file";
    EXPECT_TRUE(file.Root().IsRoot()) << "root of a file is a root";

    const auto root = Make(L"C:\\");
    EXPECT_TRUE(root.IsRoot()) << "root";
    EXPECT_EQ(root.Name(), L"") << "name of a root";
    EXPECT_EQ(root.Parent().String(), root.String()) << "parent of a root";
    EXPECT_EQ(root.Root().String(), root.String()) << "root of a root";
    EXPECT_EQ((root / L"dir").String(), L"\\??\\C:\\dir") << "child of a root";

    const auto share = Make(L"\\\\server\\share\\dir");
    EXPECT_EQ(share.Name(), L"dir") << "name on a share";
    EXPECT_TRUE(share.Parent().IsRoot()) << "root of a share";
    EXPECT_EQ(share.Parent().Parent().String(), L"\\??\\UNC\\server\\share\\") << "parent of the root of a share";
    EXPECT_EQ((share / L"sub").Root().String(), L"\\??\\UNC\\server\\share\\") << "root on a share";

    EXPECT_TRUE(nt::Path{}.IsEmpty()) << "nothing";
    EXPECT_FALSE(root.IsEmpty()) << "something";
    EXPECT_EQ(Make(L"c:/dir/"), Make(L"C:\\dir")) << "same";
    EXPECT_FALSE(Make(L"C:\\dir") == Make(L"C:\\Dir")) << "other";
  }

  TEST(Path, RelativeTo) {
    const auto file = Make(L"C:\\dir\\sub\\file.txt");
    EXPECT_EQ(file.RelativeTo(Make(L"C:\\dir\\sub")).value_or(L"?"), L"file.txt") << "to the directory";
    EXPECT_EQ(file.RelativeTo(Make(L"C:\\dir")).value_or(L"?"), L"sub\\file.txt") << "to one above";
    EXPECT_EQ(file.RelativeTo(Make(L"C:\\")).value_or(L"?"), L"dir\\sub\\file.txt") << "to the root";
    EXPECT_FALSE(file.RelativeTo(file)) << "to itself";
    EXPECT_FALSE(Make(L"C:\\dir").RelativeTo(file)) << "to what is below";
    EXPECT_FALSE(Make(L"C:\\dir\\subway").RelativeTo(Make(L"C:\\dir\\sub"))) << "to what is next to it";
    EXPECT_FALSE(file.RelativeTo(Make(L"D:\\"))) << "to another drive";
    EXPECT_FALSE(file.RelativeTo(nt::Path{})) << "to nothing";
    EXPECT_EQ(Make(L"\\\\server\\share\\a\\b").RelativeTo(Make(L"\\\\server\\share")).value_or(L"?"), L"a\\b") << "on a share";
  }

  TEST(Path, Resolve) {
    const auto directory = Make(L"C:\\base\\dir");
    Resolved("name", directory, L"file.txt", L"\\??\\C:\\base\\dir\\file.txt");
    Resolved("backslash", directory, L"sub\\file.txt", L"\\??\\C:\\base\\dir\\sub\\file.txt");
    Resolved("slash", directory, L"sub/file.txt", L"\\??\\C:\\base\\dir\\sub\\file.txt");
    Resolved("dots and slashes to drop", directory, L"./sub//.\\file.txt/", L"\\??\\C:\\base\\dir\\sub\\file.txt");
    Resolved("the directory", directory, L".", L"\\??\\C:\\base\\dir");
    Resolved("up", directory, L"..\\file", L"\\??\\C:\\base\\file");
    Resolved("up and down", directory, L"sub/../other/file", L"\\??\\C:\\base\\dir\\other\\file");
    Resolved("up past the root", directory, L"../../../../file", L"\\??\\C:\\file");
    Resolved("from the root", directory, L"\\top\\file", L"\\??\\C:\\top\\file");
    Resolved("from the root with a slash", directory, L"/top/file", L"\\??\\C:\\top\\file");

    // What Win32 does to the names
    Resolved("dots and blanks at the end", directory, L"file. . ", L"\\??\\C:\\base\\dir\\file");
    Resolved("dot at the end of a directory", directory, L"sub./file", L"\\??\\C:\\base\\dir\\sub\\file");
    Resolved("blank at the end of a directory", directory, L"sub /file", L"\\??\\C:\\base\\dir\\sub \\file");
    Resolved("three dots", directory, L".../file", L"\\??\\C:\\base\\dir\\...\\file");
    // Not the directory above, which only two dots by themselves are
    Resolved("dots and blanks alone at the end", directory, L"sub/.. . ", L"\\??\\C:\\base\\dir\\sub");
    Resolved("dots and blanks alone at the end of the root", Make(L"C:\\"), L"..  ", L"\\??\\C:\\");

    // And what it is not to do to them
    Resolved("name of a device", directory, L"nul", L"\\??\\C:\\base\\dir\\nul");
    Resolved("name of a device in a directory", directory, L"sub/aux.c", L"\\??\\C:\\base\\dir\\sub\\aux.c");
    Resolved("name of a device in a full path", directory, L"C:\\other\\NUL", L"\\??\\C:\\other\\NUL");

    Resolved("on the drive", directory, L"C:file", L"\\??\\C:\\base\\dir\\file");
    Resolved("on the drive in lower case", directory, L"c:sub\\..\\file", L"\\??\\C:\\base\\dir\\file");
    Resolved("on another drive", directory, L"d:sub\\file", L"\\??\\D:\\sub\\file");

    Resolved("full", directory, L"D:\\other\\file", L"\\??\\D:\\other\\file");
    Resolved("full with slashes", directory, L"d:/other/./file. ", L"\\??\\D:\\other\\file");
    Resolved("full, up past the root", directory, L"C:\\..\\other\\..\\..\\file", L"\\??\\C:\\file");
    Resolved("share", directory, L"\\\\server\\share\\file", L"\\??\\UNC\\server\\share\\file");
    Resolved("share with slashes", directory, L"//server/share/file", L"\\??\\UNC\\server\\share\\file");
    Resolved("as it is", directory, L"\\\\?\\D:\\other\\file.", L"\\??\\D:\\other\\file.");

    const auto share = Make(L"\\\\server\\share\\dir");
    Resolved("on a share", share, L"sub/file", L"\\??\\UNC\\server\\share\\dir\\sub\\file");
    Resolved("from the root of a share", share, L"/file", L"\\??\\UNC\\server\\share\\file");
    Resolved("up past the root of a share", share, L"../../../file", L"\\??\\UNC\\server\\share\\file");
    Resolved("on a drive, from a share", share, L"C:file", L"\\??\\C:\\file");

    nt::Path path;
    EXPECT_FALSE(NT_SUCCESS(directory.Resolve(L"", path))) << "nothing";
    EXPECT_FALSE(NT_SUCCESS(directory.Resolve(L"a\0b"sv, path))) << "null character";
    EXPECT_FALSE(NT_SUCCESS(directory.Resolve(L"\\\\?\\", path))) << "full, with what is not a path";
    EXPECT_FALSE(NT_SUCCESS(nt::Path{}.Resolve(L"file", path))) << "in no directory";
    EXPECT_TRUE(path.IsEmpty()) << "nothing was resolved";
  }
} // namespace
