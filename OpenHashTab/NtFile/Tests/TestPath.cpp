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

using namespace test;

namespace {
  nt::Path Make(std::wstring_view win32) {
    nt::Path path;
    Check("a path to test with", NT_SUCCESS(nt::Path::FromWin32(win32, path)));
    return path;
  }

  void Win32(const char* what, std::wstring_view win32, std::wstring_view wanted) {
    nt::Path path;
    Equal(what, nt::Path::FromWin32(win32, path), STATUS_SUCCESS);
    Equal(what, path.String(), wanted);
  }

  void NotWin32(const char* what, std::wstring_view win32) {
    nt::Path path;
    Check(what, !NT_SUCCESS(nt::Path::FromWin32(win32, path)));
    Check(what, path.IsEmpty());
  }

  void Resolved(const char* what, const nt::Path& directory, std::wstring_view name, std::wstring_view wanted) {
    nt::Path path;
    Equal(what, directory.Resolve(name, path), STATUS_SUCCESS);
    Equal(what, path.String(), wanted);
  }

  void TestFromWin32() {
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
    NotWin32("null character", std::wstring_view{L"C:\\a\0b", 6});
    NotWin32("null character after the prefix", std::wstring_view{L"\\\\?\\C:\\a\0b", 10});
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

  void TestToWin32() {
    Equal("drive", Make(L"c:/dir/file").ToWin32(), L"C:\\dir\\file");
    Equal("root", Make(L"C:\\").ToWin32(), L"C:\\");
    Equal("share", Make(L"\\\\server\\share\\dir").ToWin32(), L"\\\\server\\share\\dir");
    Equal("root of a share", Make(L"\\\\server\\share").ToWin32(), L"\\\\server\\share\\");
    Equal("volume", Make(L"\\\\?\\Volume{0}\\x").ToWin32(), L"\\\\?\\Volume{0}\\x");
    Equal("nothing", nt::Path{}.ToWin32(), L"");
  }

  void TestParts() {
    const auto file = Make(L"C:\\dir\\sub\\file.txt");
    Check("not a root", !file.IsRoot());
    Equal("name", file.Name(), L"file.txt");
    Equal("parent", file.Parent().String(), L"\\??\\C:\\dir\\sub");
    Equal("parent of a directory of the root", Make(L"C:\\dir").Parent().String(), L"\\??\\C:\\");
    Equal("child", (file.Parent() / L"other").String(), L"\\??\\C:\\dir\\sub\\other");
    Equal("root of a file", file.Root().String(), L"\\??\\C:\\");
    Check("root of a file is a root", file.Root().IsRoot());

    const auto root = Make(L"C:\\");
    Check("root", root.IsRoot());
    Equal("name of a root", root.Name(), L"");
    Equal("parent of a root", root.Parent().String(), root.String());
    Equal("root of a root", root.Root().String(), root.String());
    Equal("child of a root", (root / L"dir").String(), L"\\??\\C:\\dir");

    const auto share = Make(L"\\\\server\\share\\dir");
    Equal("name on a share", share.Name(), L"dir");
    Check("root of a share", share.Parent().IsRoot());
    Equal("parent of the root of a share", share.Parent().Parent().String(), L"\\??\\UNC\\server\\share\\");
    Equal("root on a share", (share / L"sub").Root().String(), L"\\??\\UNC\\server\\share\\");

    Check("nothing", nt::Path{}.IsEmpty());
    Check("something", !root.IsEmpty());
    Check("same", Make(L"c:/dir/") == Make(L"C:\\dir"));
    Check("other", !(Make(L"C:\\dir") == Make(L"C:\\Dir")));
  }

  void TestRelativeTo() {
    const auto file = Make(L"C:\\dir\\sub\\file.txt");
    Equal("to the directory", file.RelativeTo(Make(L"C:\\dir\\sub")).value_or(L"?"), L"file.txt");
    Equal("to one above", file.RelativeTo(Make(L"C:\\dir")).value_or(L"?"), L"sub\\file.txt");
    Equal("to the root", file.RelativeTo(Make(L"C:\\")).value_or(L"?"), L"dir\\sub\\file.txt");
    Check("to itself", !file.RelativeTo(file));
    Check("to what is below", !Make(L"C:\\dir").RelativeTo(file));
    Check("to what is next to it", !Make(L"C:\\dir\\subway").RelativeTo(Make(L"C:\\dir\\sub")));
    Check("to another drive", !file.RelativeTo(Make(L"D:\\")));
    Check("to nothing", !file.RelativeTo(nt::Path{}));
    Equal("on a share", Make(L"\\\\server\\share\\a\\b").RelativeTo(Make(L"\\\\server\\share")).value_or(L"?"), L"a\\b");
  }

  void TestResolve() {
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
    Check("nothing", !NT_SUCCESS(directory.Resolve(L"", path)));
    Check("null character", !NT_SUCCESS(directory.Resolve(std::wstring_view{L"a\0b", 3}, path)));
    Check("full, with what is not a path", !NT_SUCCESS(directory.Resolve(L"\\\\?\\", path)));
    Check("in no directory", !NT_SUCCESS(nt::Path{}.Resolve(L"file", path)));
    Check("nothing was resolved", path.IsEmpty());
  }
} // namespace

void test::TestPath() {
  TestFromWin32();
  TestToWin32();
  TestParts();
  TestRelativeTo();
  TestResolve();
}
