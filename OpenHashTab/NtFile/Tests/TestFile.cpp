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
    uint64_t size;
    uint64_t file_id;
  };

  // All that a directory has, by queries of the kind that the entries are read of
  std::map<std::wstring, Listed> List(const nt::Path& path) {
    std::map<std::wstring, Listed> entries;

    UNICODE_STRING name;
    RtlInitUnicodeString(&name, path.String().c_str());
    OBJECT_ATTRIBUTES attributes{sizeof(attributes), nullptr, &name, OBJ_CASE_INSENSITIVE, nullptr, nullptr};
    IO_STATUS_BLOCK io_status;
    nt::Handle directory;
    constexpr ULONG share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    constexpr ULONG options = FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT;
    EXPECT_STATUS_EQ(NtOpenFile(std::out_ptr(directory), FILE_LIST_DIRECTORY | SYNCHRONIZE, &attributes, &io_status, share, options), STATUS_SUCCESS) << "opening to list";
    if (!directory)
      return entries;

    // The kernel hands out as many entries at once as fit
    constexpr ULONG k_size = 64 * 1024;
    const auto buffer = std::make_unique_for_overwrite<std::byte[]>(k_size);
    for (BOOLEAN restart = TRUE;; restart = FALSE) {
      const auto status = NtQueryDirectoryFile(
        directory.get(),
        nullptr,
        nullptr,
        nullptr,
        &io_status,
        buffer.get(),
        k_size,
        FileIdFullDirectoryInformation,
        FALSE,
        nullptr,
        restart
      );
      if (status == STATUS_NO_MORE_FILES)
        break;
      EXPECT_STATUS_EQ(status, STATUS_SUCCESS) << "querying";
      if (!NT_SUCCESS(status))
        break;
      const auto read = nt::ReadEntries({buffer.get(), io_status.Information}, true, [&](const nt::Entry& entry) {
        const Listed listed{entry.IsDirectory(), entry.IsLink(), entry.size, entry.file_id};
        EXPECT_TRUE(entries.try_emplace(std::wstring{entry.name}, listed).second) << "an entry is listed once";
      });
      EXPECT_STATUS_EQ(read, STATUS_SUCCESS) << "reading the entries";
    }
    return entries;
  }

  // What a file system could return for a query, true or not
  class Returned {
    // Of the alignment that the entries have
    std::vector<uint64_t> _buffer;
    size_t _size{};
    size_t _last{};

  public:
    static constexpr auto k_header_size = offsetof(FILE_ID_FULL_DIR_INFORMATION, FileName);

    // The entry goes behind the one before it, which then leads to it
    FILE_ID_FULL_DIR_INFORMATION& Add(std::wstring_view name, ULONG attributes = FILE_ATTRIBUTE_NORMAL) {
      const auto offset = (_size + 7) / 8 * 8;
      const auto size = k_header_size + name.size() * sizeof(wchar_t);
      _buffer.resize((offset + size + 7) / 8);
      if (_size != 0)
        At(_last).NextEntryOffset = static_cast<ULONG>(offset - _last);
      auto& info = At(offset);
      info.FileAttributes = attributes;
      info.FileNameLength = static_cast<ULONG>(name.size() * sizeof(wchar_t));
      memcpy(info.FileName, name.data(), name.size() * sizeof(wchar_t));
      _last = offset;
      _size = offset + size;
      return info;
    }

    [[nodiscard]] FILE_ID_FULL_DIR_INFORMATION& At(size_t offset) {
      return *reinterpret_cast<FILE_ID_FULL_DIR_INFORMATION*>(reinterpret_cast<std::byte*>(_buffer.data()) + offset);
    }

    [[nodiscard]] FILE_ID_FULL_DIR_INFORMATION& Last() { return At(_last); }

    [[nodiscard]] size_t Size() const { return _size; }

    [[nodiscard]] std::span<const std::byte> View(size_t from = 0, size_t size = SIZE_MAX) const {
      return std::as_bytes(std::span{_buffer}).subspan(from, std::min(size, _size - from));
    }

    // What comes of reading it: the names that were called back for with a blank after each, and the status
    [[nodiscard]] std::wstring Read(size_t from = 0, size_t size = SIZE_MAX) const {
      std::wstring names;
      const auto status = nt::ReadEntries(View(from, size), true, [&](const nt::Entry& entry) {
        names += entry.name;
        names += L' ';
      });
      wchar_t text[16];
      swprintf_s(text, L"%08lX", static_cast<ULONG>(status));
      return names + text;
    }
  };

  TEST(File, Entries) {
    {
      Returned returned;
      returned.Add(L".", FILE_ATTRIBUTE_DIRECTORY);
      returned.Add(L"..", FILE_ATTRIBUTE_DIRECTORY);
      auto& file = returned.Add(L"File.txt", FILE_ATTRIBUTE_ARCHIVE);
      file.EndOfFile.QuadPart = 1234;
      file.FileId.QuadPart = 0x1000000000042;
      file.CreationTime.QuadPart = 0x1d0000000000000;
      // Only of a reparse point is this the tag
      file.EaSize = IO_REPARSE_TAG_SYMLINK;
      returned.Add(L"Junction", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT).EaSize = IO_REPARSE_TAG_MOUNT_POINT;
      returned.Add(L"Cloud", FILE_ATTRIBUTE_REPARSE_POINT).EaSize = IO_REPARSE_TAG_CLOUD_1;
      returned.Add(L"Untold", FILE_ATTRIBUTE_REPARSE_POINT);
      returned.Add(L"Negative").EndOfFile.QuadPart = -1;

      // The names are of the buffer, which outlives this
      std::map<std::wstring_view, nt::Entry> entries;
      const auto status = nt::ReadEntries(returned.View(), true, [&](const nt::Entry& entry) { entries.emplace(entry.name, entry); });
      EXPECT_STATUS_EQ(status, STATUS_SUCCESS) << "entries";
      EXPECT_TRUE(entries.size() == 5 && !entries.contains(L".") && !entries.contains(L"..")) << "entries: all but the dots";

      const auto& read = entries[L"File.txt"];
      EXPECT_TRUE(!read.IsDirectory() && !read.IsLink() && read.attributes == FILE_ATTRIBUTE_ARCHIVE) << "file: what it is";
      EXPECT_EQ(read.reparse_tag, 0) << "file: no tag";
      EXPECT_EQ(read.size, 1234) << "file: size";
      EXPECT_EQ(read.file_id, 0x1000000000042) << "file: id";
      EXPECT_EQ(read.creation_time, 0x1d0000000000000) << "file: time";
      EXPECT_TRUE(entries[L"Junction"].IsDirectory() && entries[L"Junction"].IsLink()) << "junction";
      EXPECT_TRUE(!entries[L"Cloud"].IsLink() && entries[L"Cloud"].reparse_tag == IO_REPARSE_TAG_CLOUD_1) << "placeholder of a cloud file is no link";
      EXPECT_TRUE(entries[L"Untold"].IsLink()) << "reparse point of no kind is taken for a link";
      EXPECT_EQ(entries[L"Negative"].size, 0) << "size below nothing is nothing";
    }

    Returned good;
    good.Add(L"One");
    good.Add(L"Two");
    good.Add(L"Three");
    EXPECT_EQ(good.Read(), L"One Two Three 00000000") << "as it is to be";

    EXPECT_EQ(good.Read(0, 0), L"C0000004") << "nothing";
    EXPECT_EQ(good.Read(0, Returned::k_header_size - 1), L"C0000004") << "less than an entry";
    EXPECT_EQ(good.Read(0, Returned::k_header_size + 4), L"C0000004") << "name is cut off";
    EXPECT_EQ(good.Read(0, good.At(0).NextEntryOffset + Returned::k_header_size - 1), L"One C0000004") << "second entry is cut off";
    EXPECT_EQ(good.Read(0, good.Size() - 2), L"One Two C0000004") << "last entry is cut off";
    EXPECT_EQ(good.Read(4), L"C0000004") << "not where an entry can be";

    {
      auto bad = good;
      bad.At(0).NextEntryOffset += 4;
      EXPECT_EQ(bad.Read(), L"One C0000004") << "next entry is not where one can be";
    }
    {
      auto bad = good;
      bad.Last().NextEntryOffset = 64 * 1024;
      EXPECT_EQ(bad.Read(), L"One Two Three C0000004") << "next entry is beyond the end";
    }
    {
      auto bad = good;
      bad.At(0).NextEntryOffset = 8;
      EXPECT_EQ(bad.Read(), L"One C0000004") << "next entry is in this one";
    }
    {
      auto bad = good;
      bad.Last().FileNameLength = 64 * 1024;
      EXPECT_EQ(bad.Read(), L"One Two C0000004") << "name is longer than there is";
    }
    {
      Returned bad;
      bad.Add(L"One");
      bad.Add(L"");
      bad.Add(L"Three");
      EXPECT_EQ(bad.Read(), L"One C0000033") << "no name";
    }
    {
      Returned bad;
      bad.Add(L"One");
      bad.Add(L"Sub\\Two");
      bad.Add(L"Three");
      EXPECT_EQ(bad.Read(), L"One C0000033") << "path for a name";
    }
    {
      Returned bad;
      bad.Add(L"..\\Two");
      EXPECT_EQ(bad.Read(), L"C0000033") << "path that leads out";
    }

    // The entries of a file system that has no ids are the same but for that
    alignas(FILE_FULL_DIR_INFORMATION) std::byte plain[256]{};
    constexpr auto header_size = offsetof(FILE_FULL_DIR_INFORMATION, FileName);
    const auto first = reinterpret_cast<FILE_FULL_DIR_INFORMATION*>(plain);
    first->NextEntryOffset = 96;
    first->FileAttributes = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT;
    first->EaSize = IO_REPARSE_TAG_MOUNT_POINT;
    first->FileNameLength = 6;
    memcpy(first->FileName, L"One", 6);
    const auto second = reinterpret_cast<FILE_FULL_DIR_INFORMATION*>(plain + 96);
    second->EndOfFile.QuadPart = 77;
    second->FileNameLength = 6;
    memcpy(second->FileName, L"Two", 6);

    std::vector<nt::Entry> entries;
    const std::span<const std::byte> all{plain, 96 + header_size + 6};
    EXPECT_STATUS_EQ(nt::ReadEntries(all, false, [&](const nt::Entry& entry) { entries.push_back(entry); }), STATUS_SUCCESS) << "without ids";
    EXPECT_TRUE(entries.size() == 2 && entries[0].name == L"One" && entries[1].name == L"Two") << "without ids: both";
    if (entries.size() == 2) {
      EXPECT_TRUE(entries[0].IsDirectory() && entries[0].IsLink()) << "without ids: link";
      EXPECT_TRUE(entries[1].size == 77 && !entries[1].IsLink()) << "without ids: file";
      EXPECT_TRUE(entries[0].file_id == 0 && entries[1].file_id == 0) << "without ids: no id";
    }
    entries.clear();
    EXPECT_STATUS_EQ(nt::ReadEntries(all.first(all.size() - 2), false, [&](const nt::Entry& entry) { entries.push_back(entry); }), STATUS_INFO_LENGTH_MISMATCH) << "without ids: cut off";
    EXPECT_EQ(entries.size(), 1) << "without ids: up to there";
    // Read as what it is not, the name is where the id would be
    EXPECT_FALSE(NT_SUCCESS(nt::ReadEntries(all, true, [](const nt::Entry&) {}))) << "without ids: not as with";
  }

  TEST(File, Open) {
    const Scratch scratch;
    scratch.MakeFile(L"Alpha.txt", "alpha");
    scratch.MakeDirectory(L"Sub");
    scratch.MakeFile(L"Sub\\Beta.txt", "beta");

    const nt::Directory directory{scratch.Path()};
    EXPECT_TRUE(directory.IsOpen()) << "directory is open";

    const nt::Directory sub{directory, L"sub"};
    EXPECT_TRUE(sub.IsOpen()) << "directory below is open";
    EXPECT_EQ(sub.GetPath().String(), (scratch.Path() / L"sub").String()) << "path of a directory below";
    EXPECT_EQ(sub.RealName(L"BETA.TXT"), L"Beta.txt") << "name in a directory below";

    // What is not open stands for its path
    const nt::Directory missing{scratch.Path(L"Missing")};
    EXPECT_FALSE(missing.IsOpen()) << "missing directory is not open";
    EXPECT_EQ(missing.RealName(L"x"), L"x") << "name in a missing directory";
    const nt::Directory below_missing{missing, L"y"};
    EXPECT_FALSE(below_missing.IsOpen()) << "directory below a missing one is not open";
    EXPECT_EQ(below_missing.GetPath().String(), (scratch.Path(L"Missing") / L"y").String()) << "path below a missing directory";

    EXPECT_FALSE(nt::Directory{scratch.Path(L"Alpha.txt")}.IsOpen()) << "file is not opened as a directory";
    EXPECT_FALSE((nt::Directory{directory, L"Alpha.txt"}.IsOpen())) << "nor by its name";
  }

  // A directory that may not be listed is not opened, but what is in it still can be
  TEST(File, NotListable) {
    const Scratch scratch;
    scratch.MakeDirectory(L"Locked");
    scratch.MakeFile(L"Locked\\File.txt", "locked");
    scratch.MakeDirectory(L"Locked\\Sub");
    scratch.MakeFile(L"Locked\\Sub\\File.txt", "below");

    const auto locked = scratch.Win32(L"Locked").substr(4);
    if (_wsystem((L"icacls \"" + locked + L"\" /deny *S-1-1-0:(RD) >nul 2>&1").c_str()) != 0)
      GTEST_SKIP() << "a directory that may not be listed";

    {
      const nt::Directory directory{scratch.Path(L"Locked")};
      EXPECT_FALSE(directory.IsOpen()) << "not open";
      EXPECT_EQ(directory.RealName(L"FILE.TXT"), L"FILE.TXT") << "name is as it was asked for";

      const nt::Directory sub{directory, L"Sub"};
      EXPECT_TRUE(sub.IsOpen()) << "directory below is open";
      EXPECT_EQ(sub.RealName(L"FILE.TXT"), L"File.txt") << "name in the directory below";
    }

    _wsystem((L"icacls \"" + locked + L"\" /remove:d *S-1-1-0 >nul 2>&1").c_str());
  }

  TEST(File, RealName) {
    const Scratch scratch;
    scratch.MakeFile(L"Alpha.txt");
    scratch.MakeFile(L"beta.TXT");
    scratch.MakeFile(L"A file with a long name.text");
    scratch.MakeDirectory(L"Sub");

    const nt::Directory directory{scratch.Path()};
    EXPECT_EQ(directory.RealName(L"Alpha.txt"), L"Alpha.txt") << "as it is";
    EXPECT_EQ(directory.RealName(L"ALPHA.TXT"), L"Alpha.txt") << "other case";
    // Each name is looked for by itself, whatever was looked for before
    EXPECT_EQ(directory.RealName(L"BETA.txt"), L"beta.TXT") << "another file";
    EXPECT_EQ(directory.RealName(L"sub"), L"Sub") << "directory";
    EXPECT_EQ(directory.RealName(L"alpha.txt"), L"Alpha.txt") << "first file again";

    EXPECT_EQ(directory.RealName(L"Missing.txt"), L"Missing.txt") << "missing";
    EXPECT_EQ(directory.RealName(L""), L"") << "nothing";
    EXPECT_EQ(directory.RealName(L"*"), L"*") << "pattern for all";
    EXPECT_EQ(directory.RealName(L"?lpha.txt"), L"?lpha.txt") << "pattern for one";
    EXPECT_EQ(directory.RealName(L"Alpha<txt"), L"Alpha<txt") << "pattern of DOS";
    EXPECT_EQ(directory.RealName(L"Sub\\x"), L"Sub\\x") << "path";
    EXPECT_EQ(directory.RealName(L"Alpha.txt."), L"Alpha.txt.") << "dot at the end";

    // Only where the volume makes short names
    wchar_t short_path[MAX_PATH + 1];
    const auto size = GetShortPathNameW(scratch.Win32(L"A file with a long name.text").c_str(), short_path, MAX_PATH + 1);
    const std::wstring_view short_view{short_path, size <= MAX_PATH ? size : 0};
    const auto short_name = short_view.substr(short_view.rfind(L'\\') + 1);
    if (!short_name.empty() && short_name != L"A file with a long name.text")
      EXPECT_EQ(directory.RealName(short_name), L"A file with a long name.text") << "short name";
    else
      std::printf("Not tested: short names\n");
  }

  TEST(File, List) {
    const Scratch scratch;
    EXPECT_TRUE(List(scratch.Path()).empty()) << "nothing in an empty directory";

    scratch.MakeFile(L"File.txt", "file");
    scratch.MakeDirectory(L"Sub");
    scratch.MakeFile(L"Sub\\Below.txt");
    const auto junction = scratch.MakeLink(L"Junction", L"Sub", L"/J");
    const auto directory_link = scratch.MakeLink(L"Directory link", L"Sub", L"/D");
    const auto file_link = scratch.MakeLink(L"File link.txt", L"File.txt", L"");
    const auto hard_link = scratch.MakeLink(L"Hard link.txt", L"File.txt", L"/H");
    if (!junction || !directory_link || !file_link || !hard_link)
      std::printf(
        "Not tested: %s%s%s%s\n",
        junction ? "" : "junctions ",
        directory_link ? "" : "links to directories ",
        file_link ? "" : "links to files ",
        hard_link ? "" : "hard links"
      );

    auto entries = List(scratch.Path());
    EXPECT_EQ(entries.size(), 2u + junction + directory_link + file_link + hard_link) << "count";
    EXPECT_TRUE(entries.contains(L"File.txt") && !entries[L"File.txt"].directory && !entries[L"File.txt"].link) << "file";
    EXPECT_EQ(entries[L"File.txt"].size, 4) << "size of a file";
    EXPECT_TRUE(entries.contains(L"Sub") && entries[L"Sub"].directory && !entries[L"Sub"].link) << "directory";
    if (junction)
      EXPECT_TRUE(entries.contains(L"Junction") && entries[L"Junction"].directory && entries[L"Junction"].link) << "junction";
    if (directory_link)
      EXPECT_TRUE(entries.contains(L"Directory link") && entries[L"Directory link"].directory && entries[L"Directory link"].link) << "link to a directory";
    if (file_link)
      EXPECT_TRUE(entries.contains(L"File link.txt") && !entries[L"File link.txt"].directory && entries[L"File link.txt"].link) << "link to a file";
    if (hard_link) {
      EXPECT_TRUE(entries.contains(L"Hard link.txt") && !entries[L"Hard link.txt"].link) << "another name of a file is no link";
      // Where the file system tells files by more than their names
      if (entries[L"File.txt"].file_id != 0) {
        EXPECT_EQ(entries[L"Hard link.txt"].file_id, entries[L"File.txt"].file_id) << "names of one file have one id";
        EXPECT_NE(entries[L"Sub"].file_id, entries[L"File.txt"].file_id) << "files have ids of their own";
      } else {
        std::printf("Not tested: the ids of files\n");
      }
    }

    // More than the kernel hands out at once
    scratch.MakeDirectory(L"Many");
    constexpr auto k_count = 3000;
    for (auto i = 0; i < k_count; ++i)
      scratch.MakeFile(L"Many\\A file with a name that takes some room " + std::to_wstring(i) + L".txt");
    entries = List(scratch.Path(L"Many"));
    EXPECT_EQ(entries.size(), k_count) << "many";
    EXPECT_TRUE(entries.contains(L"A file with a name that takes some room 0.txt")) << "first of many";
    EXPECT_TRUE(entries.contains(L"A file with a name that takes some room 2999.txt")) << "last of many";
  }

  TEST(File, LongPath) {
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
    EXPECT_GT(scratch.Path(deep).String().size(), 800) << "the path is long";

    const nt::Directory by_path{scratch.Path(deep)};
    EXPECT_TRUE(by_path.IsOpen()) << "directory opened by a long path";
    EXPECT_EQ(by_path.RealName(L"FILE.TXT"), L"File.txt") << "name in a directory opened by a long path";

    // Down from the top by the names in another case, which gets to the path as it is on disk
    auto walked = std::make_unique<nt::Directory>(scratch.Path());
    for (const auto& name : names)
      walked = std::make_unique<nt::Directory>(*walked, walked->RealName(Upper(name)));
    EXPECT_EQ(walked->GetPath().String(), scratch.Path(deep).String()) << "path walked down";
    EXPECT_TRUE(List(walked->GetPath()).contains(L"File.txt")) << "directory walked down to is listed";
    EXPECT_EQ(walked->RealName(L"file.txt"), L"File.txt") << "name in a directory walked down to";

    const auto written = scratch.Path(deep) / L"Written.txt";
    EXPECT_STATUS_EQ(nt::WriteFile(written, Bytes("written")), STATUS_SUCCESS) << "writing by a long path";
    EXPECT_EQ(ReadWin32(scratch.Win32(deep + L"\\Written.txt")), "written") << "written by a long path";
  }

  // From the root of the volume, where a directory has no name to look for
  TEST(File, Root) {
    const Scratch scratch;
    scratch.MakeFile(L"File.txt", "root");

    std::vector<std::wstring> names;
    auto path = scratch.Path();
    for (; !path.IsRoot(); path = path.Parent())
      names.emplace_back(path.Name());
    EXPECT_FALSE(names.empty()) << "the scratch directory is not a root";

    auto walked = std::make_unique<nt::Directory>(path);
    EXPECT_TRUE(walked->IsOpen()) << "root is open";
    EXPECT_FALSE(List(path).empty()) << "root is listed";
    for (auto name = names.rbegin(); name != names.rend(); ++name)
      walked = std::make_unique<nt::Directory>(*walked, walked->RealName(Upper(*name)));
    EXPECT_EQ(walked->GetPath().String(), scratch.Path().String()) << "path walked down from the root";
    EXPECT_EQ(walked->RealName(L"FILE.TXT"), L"File.txt") << "name at the end of it";
  }

  TEST(File, Write) {
    const Scratch scratch;
    scratch.MakeDirectory(L"Sub");

    const auto path = scratch.Path(L"Written.txt");
    EXPECT_STATUS_EQ(nt::WriteFile(path, Bytes("the first content")), STATUS_SUCCESS) << "new file";
    EXPECT_EQ(ReadWin32(scratch.Win32(L"Written.txt")), "the first content") << "new file is written";
    EXPECT_STATUS_EQ(nt::WriteFile(path, Bytes("less")), STATUS_SUCCESS) << "file that is there";
    EXPECT_EQ(ReadWin32(scratch.Win32(L"Written.txt")), "less") << "file that is there is replaced";
    EXPECT_STATUS_EQ(nt::WriteFile(path, {}), STATUS_SUCCESS) << "nothing";
    EXPECT_TRUE(ReadWin32(scratch.Win32(L"Written.txt")).empty()) << "nothing is written";

    EXPECT_STATUS_EQ(nt::WriteFile(scratch.Path(L"Missing\\x"), Bytes("x")), STATUS_OBJECT_PATH_NOT_FOUND) << "in a missing directory";
    EXPECT_STATUS_EQ(nt::WriteFile(scratch.Path(L"Sub"), Bytes("x")), STATUS_FILE_IS_A_DIRECTORY) << "over a directory";
    EXPECT_NE(GetFileAttributesW(scratch.Win32(L"Sub").c_str()), INVALID_FILE_ATTRIBUTES) << "the directory is still there";
  }
} // namespace
