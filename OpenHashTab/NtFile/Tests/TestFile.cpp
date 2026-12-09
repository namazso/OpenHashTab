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

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <map>
#include <vector>

using namespace test;

namespace {
  // Of a file that was opened to not wait for its data
  std::string Read(const nt::Handle& file) {
    char buffer[256];
    OVERLAPPED overlapped{};
    DWORD size = 0;
    if (!ReadFile(file.get(), buffer, sizeof(buffer), &size, &overlapped) && GetLastError() == ERROR_IO_PENDING)
      GetOverlappedResult(file.get(), &overlapped, &size, TRUE);
    return {buffer, size};
  }

  std::string ReadWin32(const std::wstring& win32) {
    const auto file = CreateFileW(win32.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
      return "?";
    char buffer[256];
    DWORD size = 0;
    ReadFile(file, buffer, sizeof(buffer), &size, nullptr);
    CloseHandle(file);
    return {buffer, size};
  }

  std::span<const std::byte> Bytes(std::string_view text) {
    return std::as_bytes(std::span{text});
  }

  std::wstring Upper(std::wstring_view text) {
    std::wstring upper{text};
    std::ranges::transform(upper, upper.begin(), std::towupper);
    return upper;
  }

  struct Listed {
    bool directory;
    bool link;
  };

  std::map<std::wstring, Listed> List(const nt::Directory& directory, NTSTATUS wanted = STATUS_SUCCESS) {
    std::map<std::wstring, Listed> entries;
    const auto status = directory.List([&](const nt::Entry& entry) {
      Check("an entry is listed once", entries.try_emplace(std::wstring{entry.name}, Listed{entry.IsDirectory(), entry.IsLink()}).second);
    });
    Equal("listing", status, wanted);
    return entries;
  }

  void TestOpen() {
    const Scratch scratch;
    scratch.MakeFile(L"Alpha.txt", "alpha");
    scratch.MakeDirectory(L"Sub");
    scratch.MakeFile(L"Sub\\Beta.txt", "beta");

    const nt::Directory directory{scratch.Path()};
    Check("directory is open", directory.IsOpen());
    nt::Handle file;
    Equal("file", directory.OpenFile(L"Alpha.txt", file), STATUS_SUCCESS);
    Check("file is open", file != nullptr);
    Check("file is read", Read(file) == "alpha");
    Equal("file in another case", directory.OpenFile(L"ALPHA.txt", file), STATUS_SUCCESS);
    Equal("file in a directory below", directory.OpenFile(L"Sub\\Beta.txt", file), STATUS_SUCCESS);
    Check("file in a directory below is read", Read(file) == "beta");

    Equal("missing file", directory.OpenFile(L"Missing.txt", file), STATUS_OBJECT_NAME_NOT_FOUND);
    Check("missing file is not open", !file);
    Equal("file in a missing directory", directory.OpenFile(L"Missing\\x", file), STATUS_OBJECT_PATH_NOT_FOUND);
    Equal("directory as a file", directory.OpenFile(L"Sub", file), STATUS_FILE_IS_A_DIRECTORY);
    Check("names with dots are no paths to the kernel", !NT_SUCCESS(directory.OpenFile(L"Sub\\..\\Alpha.txt", file)));

    const nt::Directory sub{directory, L"sub"};
    Equal("path of a directory below", sub.GetPath().String(), (scratch.Path() / L"sub").String());
    Equal("file of a directory below", sub.OpenFile(L"Beta.txt", file), STATUS_SUCCESS);
    Check("file of a directory below is read", Read(file) == "beta");

    // What is not open stands for its path
    const nt::Directory missing{scratch.Path(L"Missing")};
    Check("missing directory is not open", !missing.IsOpen());
    Equal("file of a missing directory", missing.OpenFile(L"x", file), STATUS_OBJECT_PATH_NOT_FOUND);
    Equal("name in a missing directory", missing.RealName(L"x"), L"x");
    Check("nothing in a missing directory", List(missing, STATUS_OBJECT_NAME_NOT_FOUND).empty());
    const nt::Directory below_missing{missing, L"y"};
    Equal("path below a missing directory", below_missing.GetPath().String(), (scratch.Path(L"Missing") / L"y").String());
    Check("nothing below a missing directory", List(below_missing, STATUS_OBJECT_PATH_NOT_FOUND).empty());

    const nt::Directory not_a_directory{scratch.Path(L"Alpha.txt")};
    Check("nothing in a file", List(not_a_directory, STATUS_NOT_A_DIRECTORY).empty());
  }

  // A directory that may not be listed is not opened, but what is in it still can be
  void TestNotListable() {
    const Scratch scratch;
    scratch.MakeDirectory(L"Locked");
    scratch.MakeFile(L"Locked\\File.txt", "locked");
    scratch.MakeDirectory(L"Locked\\Sub");
    scratch.MakeFile(L"Locked\\Sub\\File.txt", "below");

    const auto locked = scratch.Win32(L"Locked").substr(4);
    if (_wsystem((L"icacls \"" + locked + L"\" /deny *S-1-1-0:(RD) >nul 2>&1").c_str()) != 0) {
      std::printf("Not tested: a directory that may not be listed\n");
      return;
    }

    {
      const nt::Directory directory{scratch.Path(L"Locked")};
      Check("nothing is listed", List(directory, STATUS_ACCESS_DENIED).empty());
      nt::Handle file;
      Equal("file", directory.OpenFile(L"file.txt", file), STATUS_SUCCESS);
      Check("file is read", Read(file) == "locked");
      Equal("name is as it was asked for", directory.RealName(L"FILE.TXT"), L"FILE.TXT");

      const nt::Directory sub{directory, L"Sub"};
      Check("directory below is listed", List(sub).contains(L"File.txt"));
      Equal("file of the directory below", sub.OpenFile(L"File.txt", file), STATUS_SUCCESS);
      Check("file of the directory below is read", Read(file) == "below");
    }

    _wsystem((L"icacls \"" + locked + L"\" /remove:d *S-1-1-0 >nul 2>&1").c_str());
  }

  void TestRealName() {
    const Scratch scratch;
    scratch.MakeFile(L"Alpha.txt");
    scratch.MakeFile(L"beta.TXT");
    scratch.MakeFile(L"A file with a long name.text");
    scratch.MakeDirectory(L"Sub");

    const nt::Directory directory{scratch.Path()};
    Equal("as it is", directory.RealName(L"Alpha.txt"), L"Alpha.txt");
    Equal("other case", directory.RealName(L"ALPHA.TXT"), L"Alpha.txt");
    // Each name is looked for by itself, whatever was looked for before
    Equal("another file", directory.RealName(L"BETA.txt"), L"beta.TXT");
    Equal("directory", directory.RealName(L"sub"), L"Sub");
    Equal("first file again", directory.RealName(L"alpha.txt"), L"Alpha.txt");

    Equal("missing", directory.RealName(L"Missing.txt"), L"Missing.txt");
    Equal("nothing", directory.RealName(L""), L"");
    Equal("pattern for all", directory.RealName(L"*"), L"*");
    Equal("pattern for one", directory.RealName(L"?lpha.txt"), L"?lpha.txt");
    Equal("pattern of DOS", directory.RealName(L"Alpha<txt"), L"Alpha<txt");
    Equal("path", directory.RealName(L"Sub\\x"), L"Sub\\x");
    Equal("dot at the end", directory.RealName(L"Alpha.txt."), L"Alpha.txt.");

    // Listing is not in the way of looking for names, nor the other way around
    Check("all are listed", List(directory).size() == 4);
    Equal("after listing", directory.RealName(L"SUB"), L"Sub");
    Check("all are listed again", List(directory).size() == 4);

    // Only where the volume makes short names
    wchar_t short_path[MAX_PATH + 1];
    const auto size = GetShortPathNameW(scratch.Win32(L"A file with a long name.text").c_str(), short_path, MAX_PATH + 1);
    const std::wstring_view short_view{short_path, size <= MAX_PATH ? size : 0};
    const auto short_name = short_view.substr(short_view.rfind(L'\\') + 1);
    if (!short_name.empty() && short_name != L"A file with a long name.text")
      Equal("short name", directory.RealName(short_name), L"A file with a long name.text");
    else
      std::printf("Not tested: short names\n");
  }

  void TestList() {
    const Scratch scratch;
    Check("nothing in an empty directory", List(nt::Directory{scratch.Path()}).empty());

    scratch.MakeFile(L"File.txt", "file");
    scratch.MakeDirectory(L"Sub");
    scratch.MakeFile(L"Sub\\Below.txt");
    const auto junction = scratch.MakeLink(L"Junction", L"Sub", L"/J");
    const auto directory_link = scratch.MakeLink(L"Directory link", L"Sub", L"/D");
    const auto file_link = scratch.MakeLink(L"File link.txt", L"File.txt", L"");
    if (!junction || !directory_link || !file_link)
      std::printf("Not tested: %s%s%s\n", junction ? "" : "junctions ", directory_link ? "" : "links to directories ", file_link ? "" : "links to files");

    const nt::Directory directory{scratch.Path()};
    auto entries = List(directory);
    Check("count", entries.size() == 2u + junction + directory_link + file_link);
    Check("file", entries.contains(L"File.txt") && !entries[L"File.txt"].directory && !entries[L"File.txt"].link);
    Check("directory", entries.contains(L"Sub") && entries[L"Sub"].directory && !entries[L"Sub"].link);
    if (junction)
      Check("junction", entries.contains(L"Junction") && entries[L"Junction"].directory && entries[L"Junction"].link);
    if (directory_link)
      Check("link to a directory", entries.contains(L"Directory link") && entries[L"Directory link"].directory && entries[L"Directory link"].link);
    if (file_link) {
      Check("link to a file", entries.contains(L"File link.txt") && !entries[L"File link.txt"].directory && entries[L"File link.txt"].link);
      nt::Handle file;
      Equal("file behind a link", directory.OpenFile(L"File link.txt", file), STATUS_SUCCESS);
      Check("file behind a link is read", Read(file) == "file");
    }
    if (junction) {
      nt::Handle file;
      Equal("junction as a file", directory.OpenFile(L"Junction", file), STATUS_FILE_IS_A_DIRECTORY);
      Check("what a junction leads to is listed", List(nt::Directory{directory, L"Junction"}).contains(L"Below.txt"));
    }

    // More than the kernel hands out at once
    scratch.MakeDirectory(L"Many");
    constexpr auto k_count = 3000;
    for (auto i = 0; i < k_count; ++i)
      scratch.MakeFile(L"Many\\A file with a name that takes some room " + std::to_wstring(i) + L".txt");
    entries = List(nt::Directory{directory, L"Many"});
    Check("many", entries.size() == k_count);
    Check("first of many", entries.contains(L"A file with a name that takes some room 0.txt"));
    Check("last of many", entries.contains(L"A file with a name that takes some room 2999.txt"));
  }

  void TestLongPath() {
    const Scratch scratch;

    // Far more than MAX_PATH, which is where Win32 stops for a process that did not ask for more
    std::vector<std::wstring> names;
    std::wstring deep;
    for (auto i = 0; i < 20; ++i) {
      names.push_back(L"A directory with quite a long name, number " + std::to_wstring(i));
      deep += (i ? L"\\" : L"") + names.back();
      scratch.MakeDirectory(deep);
    }
    scratch.MakeFile(deep + L"\\File.txt", "deep");
    Check("the path is long", scratch.Path(deep).String().size() > 800);

    nt::Handle file;
    const nt::Directory by_path{scratch.Path(deep)};
    Equal("file of a directory opened by a long path", by_path.OpenFile(L"File.txt", file), STATUS_SUCCESS);
    Check("file of a directory opened by a long path is read", Read(file) == "deep");
    Equal("name in a directory opened by a long path", by_path.RealName(L"FILE.TXT"), L"File.txt");

    // Down from the top by the names in another case, which gets to the path as it is on disk
    auto walked = std::make_unique<nt::Directory>(scratch.Path());
    for (const auto& name : names)
      walked = std::make_unique<nt::Directory>(*walked, walked->RealName(Upper(name)));
    Equal("path walked down", walked->GetPath().String(), scratch.Path(deep).String());
    Check("directory walked down to is listed", List(*walked).contains(L"File.txt"));
    Equal("file of a directory walked down to", walked->OpenFile(L"file.txt", file), STATUS_SUCCESS);
    Check("file of a directory walked down to is read", Read(file) == "deep");

    const auto written = scratch.Path(deep) / L"Written.txt";
    Equal("writing by a long path", nt::WriteFile(written, Bytes("written")), STATUS_SUCCESS);
    Check("written by a long path", ReadWin32(scratch.Win32(deep + L"\\Written.txt")) == "written");
  }

  // From the root of the volume, where a directory has no name to look for
  void TestRoot() {
    const Scratch scratch;
    scratch.MakeFile(L"File.txt", "root");

    std::vector<std::wstring> names;
    auto path = scratch.Path();
    for (; !path.IsRoot(); path = path.Parent())
      names.emplace_back(path.Name());
    Check("the scratch directory is not a root", !names.empty());

    auto walked = std::make_unique<nt::Directory>(path);
    Check("root is listed", !List(*walked).empty());
    for (auto name = names.rbegin(); name != names.rend(); ++name)
      walked = std::make_unique<nt::Directory>(*walked, walked->RealName(Upper(*name)));
    Equal("path walked down from the root", walked->GetPath().String(), scratch.Path().String());

    nt::Handle file;
    Equal("file", walked->OpenFile(L"File.txt", file), STATUS_SUCCESS);
    Check("file is read", Read(file) == "root");
  }

  void TestWrite() {
    const Scratch scratch;
    scratch.MakeDirectory(L"Sub");

    const auto path = scratch.Path(L"Written.txt");
    Equal("new file", nt::WriteFile(path, Bytes("the first content")), STATUS_SUCCESS);
    Check("new file is written", ReadWin32(scratch.Win32(L"Written.txt")) == "the first content");
    Equal("file that is there", nt::WriteFile(path, Bytes("less")), STATUS_SUCCESS);
    Check("file that is there is replaced", ReadWin32(scratch.Win32(L"Written.txt")) == "less");
    Equal("nothing", nt::WriteFile(path, {}), STATUS_SUCCESS);
    Check("nothing is written", ReadWin32(scratch.Win32(L"Written.txt")).empty());

    Equal("in a missing directory", nt::WriteFile(scratch.Path(L"Missing\\x"), Bytes("x")), STATUS_OBJECT_PATH_NOT_FOUND);
    Equal("over a directory", nt::WriteFile(scratch.Path(L"Sub"), Bytes("x")), STATUS_FILE_IS_A_DIRECTORY);
    Check("the directory is still there", GetFileAttributesW(scratch.Win32(L"Sub").c_str()) != INVALID_FILE_ATTRIBUTES);
  }
} // namespace

void test::TestFile() {
  TestOpen();
  TestNotListable();
  TestRealName();
  TestList();
  TestLongPath();
  TestRoot();
  TestWrite();
}
