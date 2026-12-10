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
    HANDLE opened = nullptr;
    constexpr ULONG share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    constexpr ULONG options = FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT;
    Equal("opening to list", NtOpenFile(&opened, FILE_LIST_DIRECTORY | SYNCHRONIZE, &attributes, &io_status, share, options), STATUS_SUCCESS);
    const nt::Handle directory{opened};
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
      Equal("querying", status, STATUS_SUCCESS);
      if (!NT_SUCCESS(status))
        break;
      const auto read = nt::ReadEntries({buffer.get(), io_status.Information}, true, [&](const nt::Entry& entry) {
        const Listed listed{entry.IsDirectory(), entry.IsLink(), entry.size, entry.file_id};
        Check("an entry is listed once", entries.try_emplace(std::wstring{entry.name}, listed).second);
      });
      Equal("reading the entries", read, STATUS_SUCCESS);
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

  void TestEntries() {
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
      Equal("entries", status, STATUS_SUCCESS);
      Check("entries: all but the dots", entries.size() == 5 && !entries.contains(L".") && !entries.contains(L".."));

      const auto& read = entries[L"File.txt"];
      Check("file: what it is", !read.IsDirectory() && !read.IsLink() && read.attributes == FILE_ATTRIBUTE_ARCHIVE);
      Check("file: no tag", read.reparse_tag == 0);
      Check("file: size", read.size == 1234);
      Check("file: id", read.file_id == 0x1000000000042);
      Check("file: time", read.creation_time == 0x1d0000000000000);
      Check("junction", entries[L"Junction"].IsDirectory() && entries[L"Junction"].IsLink());
      Check("placeholder of a cloud file is no link", !entries[L"Cloud"].IsLink() && entries[L"Cloud"].reparse_tag == IO_REPARSE_TAG_CLOUD_1);
      Check("reparse point of no kind is taken for a link", entries[L"Untold"].IsLink());
      Check("size below nothing is nothing", entries[L"Negative"].size == 0);
    }

    Returned good;
    good.Add(L"One");
    good.Add(L"Two");
    good.Add(L"Three");
    Equal("as it is to be", good.Read(), L"One Two Three 00000000");

    Equal("nothing", good.Read(0, 0), L"C0000004");
    Equal("less than an entry", good.Read(0, Returned::k_header_size - 1), L"C0000004");
    Equal("name is cut off", good.Read(0, Returned::k_header_size + 4), L"C0000004");
    Equal("second entry is cut off", good.Read(0, good.At(0).NextEntryOffset + Returned::k_header_size - 1), L"One C0000004");
    Equal("last entry is cut off", good.Read(0, good.Size() - 2), L"One Two C0000004");
    Equal("not where an entry can be", good.Read(4), L"C0000004");

    {
      auto bad = good;
      bad.At(0).NextEntryOffset += 4;
      Equal("next entry is not where one can be", bad.Read(), L"One C0000004");
    }
    {
      auto bad = good;
      bad.Last().NextEntryOffset = 64 * 1024;
      Equal("next entry is beyond the end", bad.Read(), L"One Two Three C0000004");
    }
    {
      auto bad = good;
      bad.At(0).NextEntryOffset = 8;
      Equal("next entry is in this one", bad.Read(), L"One C0000004");
    }
    {
      auto bad = good;
      bad.Last().FileNameLength = 64 * 1024;
      Equal("name is longer than there is", bad.Read(), L"One Two C0000004");
    }
    {
      Returned bad;
      bad.Add(L"One");
      bad.Add(L"");
      bad.Add(L"Three");
      Equal("no name", bad.Read(), L"One C0000033");
    }
    {
      Returned bad;
      bad.Add(L"One");
      bad.Add(L"Sub\\Two");
      bad.Add(L"Three");
      Equal("path for a name", bad.Read(), L"One C0000033");
    }
    {
      Returned bad;
      bad.Add(L"..\\Two");
      Equal("path that leads out", bad.Read(), L"C0000033");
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
    Equal("without ids", nt::ReadEntries(all, false, [&](const nt::Entry& entry) { entries.push_back(entry); }), STATUS_SUCCESS);
    Check("without ids: both", entries.size() == 2 && entries[0].name == L"One" && entries[1].name == L"Two");
    if (entries.size() == 2) {
      Check("without ids: link", entries[0].IsDirectory() && entries[0].IsLink());
      Check("without ids: file", entries[1].size == 77 && !entries[1].IsLink());
      Check("without ids: no id", entries[0].file_id == 0 && entries[1].file_id == 0);
    }
    entries.clear();
    Equal("without ids: cut off", nt::ReadEntries(all.first(all.size() - 2), false, [&](const nt::Entry& entry) { entries.push_back(entry); }), STATUS_INFO_LENGTH_MISMATCH);
    Check("without ids: up to there", entries.size() == 1);
    // Read as what it is not, the name is where the id would be
    Check("without ids: not as with", !NT_SUCCESS(nt::ReadEntries(all, true, [](const nt::Entry&) {})));
  }

  void TestOpen() {
    const Scratch scratch;
    scratch.MakeFile(L"Alpha.txt", "alpha");
    scratch.MakeDirectory(L"Sub");
    scratch.MakeFile(L"Sub\\Beta.txt", "beta");

    const nt::Directory directory{scratch.Path()};
    Check("directory is open", directory.IsOpen());

    const nt::Directory sub{directory, L"sub"};
    Check("directory below is open", sub.IsOpen());
    Equal("path of a directory below", sub.GetPath().String(), (scratch.Path() / L"sub").String());
    Equal("name in a directory below", sub.RealName(L"BETA.TXT"), L"Beta.txt");

    // What is not open stands for its path
    const nt::Directory missing{scratch.Path(L"Missing")};
    Check("missing directory is not open", !missing.IsOpen());
    Equal("name in a missing directory", missing.RealName(L"x"), L"x");
    const nt::Directory below_missing{missing, L"y"};
    Check("directory below a missing one is not open", !below_missing.IsOpen());
    Equal("path below a missing directory", below_missing.GetPath().String(), (scratch.Path(L"Missing") / L"y").String());

    Check("file is not opened as a directory", !nt::Directory{scratch.Path(L"Alpha.txt")}.IsOpen());
    Check("nor by its name", !nt::Directory{directory, L"Alpha.txt"}.IsOpen());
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
      Check("not open", !directory.IsOpen());
      Equal("name is as it was asked for", directory.RealName(L"FILE.TXT"), L"FILE.TXT");

      const nt::Directory sub{directory, L"Sub"};
      Check("directory below is open", sub.IsOpen());
      Equal("name in the directory below", sub.RealName(L"FILE.TXT"), L"File.txt");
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
    Check("nothing in an empty directory", List(scratch.Path()).empty());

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
    Check("count", entries.size() == 2u + junction + directory_link + file_link + hard_link);
    Check("file", entries.contains(L"File.txt") && !entries[L"File.txt"].directory && !entries[L"File.txt"].link);
    Check("size of a file", entries[L"File.txt"].size == 4);
    Check("directory", entries.contains(L"Sub") && entries[L"Sub"].directory && !entries[L"Sub"].link);
    if (junction)
      Check("junction", entries.contains(L"Junction") && entries[L"Junction"].directory && entries[L"Junction"].link);
    if (directory_link)
      Check("link to a directory", entries.contains(L"Directory link") && entries[L"Directory link"].directory && entries[L"Directory link"].link);
    if (file_link)
      Check("link to a file", entries.contains(L"File link.txt") && !entries[L"File link.txt"].directory && entries[L"File link.txt"].link);
    if (hard_link) {
      Check("another name of a file is no link", entries.contains(L"Hard link.txt") && !entries[L"Hard link.txt"].link);
      // Where the file system tells files by more than their names
      if (entries[L"File.txt"].file_id != 0) {
        Check("names of one file have one id", entries[L"Hard link.txt"].file_id == entries[L"File.txt"].file_id);
        Check("files have ids of their own", entries[L"Sub"].file_id != entries[L"File.txt"].file_id);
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

    const nt::Directory by_path{scratch.Path(deep)};
    Check("directory opened by a long path", by_path.IsOpen());
    Equal("name in a directory opened by a long path", by_path.RealName(L"FILE.TXT"), L"File.txt");

    // Down from the top by the names in another case, which gets to the path as it is on disk
    auto walked = std::make_unique<nt::Directory>(scratch.Path());
    for (const auto& name : names)
      walked = std::make_unique<nt::Directory>(*walked, walked->RealName(Upper(name)));
    Equal("path walked down", walked->GetPath().String(), scratch.Path(deep).String());
    Check("directory walked down to is listed", List(walked->GetPath()).contains(L"File.txt"));
    Equal("name in a directory walked down to", walked->RealName(L"file.txt"), L"File.txt");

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
    Check("root is open", walked->IsOpen());
    Check("root is listed", !List(path).empty());
    for (auto name = names.rbegin(); name != names.rend(); ++name)
      walked = std::make_unique<nt::Directory>(*walked, walked->RealName(Upper(*name)));
    Equal("path walked down from the root", walked->GetPath().String(), scratch.Path().String());
    Equal("name at the end of it", walked->RealName(L"FILE.TXT"), L"File.txt");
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
  TestEntries();
  TestOpen();
  TestNotListable();
  TestRealName();
  TestList();
  TestLongPath();
  TestRoot();
  TestWrite();
}
