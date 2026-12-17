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

#include "Harness.h"

#include <Export.h>
#include <FileList.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

using namespace test;

namespace {
  // Dummy 64-char hex digest that won't match real content.
  std::string Digest(char digit) {
    return std::string(64, digit);
  }

  std::string HashOf(HashAlgorithm::Id id, std::string_view content) {
    const auto& algorithm = HashAlgorithm::All()[id];
    Hasher hasher{algorithm};
    hasher.Update(content.data(), content.size());
    uint8_t digest[HashAlgorithm::k_max_digest_size];
    hasher.Finish(digest);
    std::string text;
    for (size_t i = 0; i < algorithm.digest_size; ++i) {
      char byte[3];
      std::snprintf(byte, sizeof(byte), "%02x", digest[i]);
      text += byte;
    }
    return text;
  }

  std::string Sha256Of(std::string_view content) {
    return HashOf(HashAlgorithm::Sha256, content);
  }

  // Recursively deletes a directory without following reparse points.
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

  // Temporary directory scoped to a single test.
  class Tree {
    std::wstring _root;

  public:
    Tree() {
      // Expand 8.3 short paths so test expectations match canonical names.
      wchar_t temp[MAX_PATH + 1];
      wchar_t temp_long[MAX_PATH + 1];
      if (!GetTempPathW(MAX_PATH + 1, temp) || !GetLongPathNameW(temp, temp_long, MAX_PATH + 1)) {
        ADD_FAILURE() << "No directory for temporary files";
        return;
      }
      _root = temp_long + (L"FileListTests-" + std::to_wstring(GetCurrentProcessId()));
      Remove(_root);
      EXPECT_NE(CreateDirectoryW(_root.c_str(), nullptr), 0) << "Failed to create " << _root;
    }

    ~Tree() { Remove(_root); }

    Tree(const Tree&) = delete;
    Tree& operator=(const Tree&) = delete;

    [[nodiscard]] std::wstring Win32(std::wstring_view name = {}) const {
      return name.empty() ? _root : _root + L'\\' + std::wstring{name};
    }

    [[nodiscard]] nt::Path Path(std::wstring_view name = {}) const {
      nt::Path path;
      EXPECT_TRUE(NT_SUCCESS(nt::Path::FromWin32(Win32(name), path))) << "the path of a file of the test";
      return path;
    }

    void File(std::wstring_view name, std::string_view content = "content") const {
      const auto win32 = Win32(name);
      // Create parent directories; ignore errors for ones that already exist.
      for (auto end = win32.find(L'\\', _root.size() + 1); end != win32.npos; end = win32.find(L'\\', end + 1))
        CreateDirectoryW(win32.substr(0, end).c_str(), nullptr);

      const auto file = CreateFileW(win32.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
      EXPECT_NE(file, INVALID_HANDLE_VALUE) << "Failed to create file";
      if (file == INVALID_HANDLE_VALUE)
        return;
      DWORD written = 0;
      EXPECT_NE(WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr), 0) << "Failed to write file";
      CloseHandle(file);
    }

    // Returns false if link creation fails (symlinks require elevation or Developer Mode).
    [[nodiscard]] bool Link(std::wstring_view name, std::wstring_view target, const wchar_t* kind) const {
      const auto command = std::wstring{L"mklink "} + kind + L" \"" + Win32(name) + L"\" \"" + Win32(target) + L"\" >nul 2>&1";
      return _wsystem(command.c_str()) == 0;
    }
  };

  HashAlgorithm::Selection Sha256() {
    HashAlgorithm::Selection algorithms{};
    algorithms[HashAlgorithm::Sha256] = true;
    return algorithms;
  }

  // Runs a FileList to completion; invokes at_first after the first event arrives.
  template <typename Fn = void (*)(FileList&)>
  std::unique_ptr<FileList> ListFiles(
    const std::vector<nt::Path>& paths,
    const FileListOptions& options,
    const HashAlgorithm::Selection& algorithms,
    Fn&& at_first = [](FileList&) {}
  ) {
    const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    auto list = std::make_unique<FileList>(paths, options, algorithms, engine::Session{event});
    auto first = true;
    while (!list->Process()) {
      if (WaitForSingleObject(event, 60000) != WAIT_OBJECT_0) {
        ADD_FAILURE() << "the files are finished in time";
        break;
      }
      if (std::exchange(first, false))
        at_first(*list);
    }
    EXPECT_TRUE(list->IsFinished() && list->Process()) << "finished stays finished";
    CloseHandle(event);
    return list;
  }

  using Listed = std::map<std::wstring, const FileList::File*>;

  Listed ByName(const FileList& list) {
    Listed files;
    for (const auto& file : list.GetFiles())
      EXPECT_TRUE(files.emplace(file.name, &file).second) << "a file is listed once";
    return files;
  }

  bool IsHashed(const Listed& files, const std::wstring& name, std::string_view content = "content") {
    const auto file = files.find(name);
    if (file == files.end() || file->second->error != ERROR_SUCCESS)
      return false;
    const auto hash = file->second->digests[HashAlgorithm::Sha256];
    std::string text;
    for (const auto byte : hash) {
      char hex[3];
      std::snprintf(hex, sizeof(hex), "%02x", byte);
      text += hex;
    }
    return text == Sha256Of(content) && file->second->size == content.size();
  }

  DWORD Error(const Listed& files, const std::wstring& name) {
    const auto file = files.find(name);
    return file == files.end() ? static_cast<DWORD>(-1) : file->second->error;
  }

  size_t Expected(const Listed& files, const std::wstring& name) {
    const auto file = files.find(name);
    return file == files.end() ? static_cast<size_t>(-1) : file->second->expected.size();
  }

  std::optional<Verification> Verified(const Listed& files, const std::wstring& name) {
    const auto file = files.find(name);
    return file == files.end() ? std::nullopt : std::optional{file->second->verification};
  }

  const auto k_matched_sha256 = Matched({HashAlgorithm::Sha256});
  const auto k_mismatched = Matched({}, true);

  TEST(FileList, Directory) {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\Sub\\b.txt");
    tree.File(L"Dir\\Sub\\Deep\\c.txt", "deep");
    tree.File(L"Other\\d.txt");

    const auto list = ListFiles({tree.Path(L"Dir")}, {}, Sha256());
    const auto files = ByName(*list);
    EXPECT_EQ(list->GetBase().String(), tree.Path().String()) << "directory: what is in it is relative to where it is";
    EXPECT_FALSE(list->GetSumfile()) << "directory: no sumfile";
    EXPECT_EQ(files.size(), 3) << "directory: all that is in it";
    EXPECT_TRUE(IsHashed(files, L"Dir\\a.txt")) << "directory: file";
    EXPECT_TRUE(IsHashed(files, L"Dir\\Sub\\b.txt")) << "directory: file below";
    EXPECT_TRUE(IsHashed(files, L"Dir\\Sub\\Deep\\c.txt", "deep")) << "directory: file further below";
    EXPECT_EQ(Verified(files, L"Dir\\a.txt"), Verification{}) << "directory: nothing to match";
    EXPECT_EQ(list->GetProgress(256), 256) << "directory: all of it is hashed";
    EXPECT_EQ(list->GetAlgorithms(), Sha256()) << "directory: hashed with what was asked for";

    const auto nothing = ListFiles({}, {}, Sha256());
    EXPECT_TRUE(nothing->GetFiles().empty() && nothing->GetBase().IsEmpty() && nothing->GetProgress(256) == 0) << "nothing";
  }

  TEST(FileList, Several) {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\Sub\\b.txt");
    tree.File(L"Dir\\Sub\\Deep\\c.txt");
    tree.File(L"Other\\d.txt");

    // Overlapping inputs, including a case/dot-segment alias of a nested file.
    auto list = ListFiles({tree.Path(L"Dir\\a.txt"), tree.Path(L"Dir\\Sub"), tree.Path(L"Dir\\Sub\\b.txt"), tree.Path(L"DIR\\.\\SUB\\DEEP\\C.TXT")}, {}, Sha256());
    auto files = ByName(*list);
    EXPECT_EQ(list->GetBase().String(), tree.Path(L"Dir").String()) << "several: relative to the directory they are all in";
    EXPECT_EQ(files.size(), 3) << "several: each file once";
    EXPECT_TRUE(IsHashed(files, L"a.txt")) << "several: file";
    EXPECT_TRUE(IsHashed(files, L"Sub\\b.txt")) << "several: file of a directory";
    EXPECT_TRUE(IsHashed(files, L"Sub\\Deep\\c.txt")) << "several: file by the name it has on disk";

    list = ListFiles({tree.Path(L"Dir\\Sub\\b.txt"), tree.Path(L"Other\\d.txt")}, {}, Sha256());
    files = ByName(*list);
    EXPECT_EQ(list->GetBase().String(), tree.Path().String()) << "apart: relative to the directory above both";
    EXPECT_TRUE(IsHashed(files, L"Dir\\Sub\\b.txt")) << "apart: one";
    EXPECT_TRUE(IsHashed(files, L"Other\\d.txt")) << "apart: other";

    list = ListFiles({tree.Path(L"Dir\\missing.txt")}, {}, Sha256());
    files = ByName(*list);
    EXPECT_TRUE(files.size() == 1 && files.contains(L"missing.txt")) << "missing: listed by its name";
    EXPECT_EQ(Error(files, L"missing.txt"), ERROR_FILE_NOT_FOUND) << "missing: with the reason";
    EXPECT_EQ(list->GetBase().String(), tree.Path(L"Dir").String()) << "missing: where it was asked for";

    list = ListFiles({tree.Path(L"Dir\\missing.txt"), tree.Path(L"Dir\\a.txt")}, {}, Sha256());
    files = ByName(*list);
    EXPECT_TRUE(files.size() == 2 && Error(files, L"missing.txt") == ERROR_FILE_NOT_FOUND && IsHashed(files, L"a.txt")) << "missing among others: both listed";
  }

  TEST(FileList, Sumfile) {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\Sub\\b.txt", "below");
    tree.File(L"Dir\\Sub\\Deep\\c.txt");
    tree.File(L"Other\\d.txt");
    const auto outside = tree.Win32(L"Other\\d.txt");
    const std::string outside_utf8{outside.begin(), outside.end()};
    tree.File(
      L"Dir\\sums.sha256",
      Digest('1') + "  a.txt\n"
        + Sha256Of("below") + "  ./Sub/b.txt\n"
        + Digest('3') + "  SUB/DEEP/C.TXT\n"
        + Digest('4') + "  ../Other/d.txt\n"
        + Digest('5') + "  missing.txt\n"
        + Sha256Of("content") + "  Sub/../A.TXT\n"
        + Digest('7') + "  " + outside_utf8 + "\n"
        + Digest('8') + "  Sub\n"
    );

    auto list = ListFiles({tree.Path(L"Dir\\sums.sha256")}, {}, Sha256());
    auto files = ByName(*list);
    EXPECT_TRUE(list->GetSumfile() && list->GetSumfile()->algorithm == HashAlgorithm::Sha256) << "sumfile: of the algorithm of its extension";
    EXPECT_EQ(list->GetBase().String(), tree.Path(L"Dir").String()) << "sumfile: names are relative to where it is";
    EXPECT_EQ(files.size(), 6) << "sumfile: each file once, without the sumfile";
    EXPECT_TRUE(IsHashed(files, L"a.txt")) << "sumfile: file";
    EXPECT_EQ(Expected(files, L"a.txt"), 2) << "sumfile: file named twice has both hashes";
    EXPECT_EQ(Verified(files, L"a.txt"), k_matched_sha256) << "sumfile: one of which it matches";
    EXPECT_TRUE(IsHashed(files, L"Sub\\b.txt", "below") && Expected(files, L"Sub\\b.txt") == 1) << "sumfile: file below";
    EXPECT_EQ(Verified(files, L"Sub\\b.txt"), k_matched_sha256) << "sumfile: which matches";
    EXPECT_TRUE(IsHashed(files, L"Sub\\Deep\\c.txt")) << "sumfile: file by the name it has on disk";
    EXPECT_EQ(Verified(files, L"Sub\\Deep\\c.txt"), k_mismatched) << "sumfile: which does not match";
    EXPECT_TRUE(IsHashed(files, outside)) << "sumfile: file that is not below it by its full path";
    EXPECT_EQ(Expected(files, outside), 2) << "sumfile: file named by two paths has both hashes";
    EXPECT_TRUE(Error(files, L"missing.txt") == ERROR_FILE_NOT_FOUND && Expected(files, L"missing.txt") == 1) << "sumfile: missing file";
    EXPECT_TRUE(Error(files, L"Sub") == ERROR_ACCESS_DENIED && Expected(files, L"Sub") == 1) << "sumfile: directory is no file";
    for (const auto& file : list->GetFiles())
      for (const auto& expected : file.expected)
        EXPECT_TRUE(expected.algorithm == HashAlgorithm::Sha256 && expected.hash.size() == 32) << "sumfile: hashes use extension algorithm";

    list = ListFiles({tree.Path(L"Dir\\sums.sha256")}, {.look_for_sumfiles = false, .hash_sumfile_too = true, .sumfile_algorithm_only = false}, Sha256());
    files = ByName(*list);
    EXPECT_TRUE(files.size() == 7 && files.contains(L"sums.sha256") && Error(files, L"sums.sha256") == ERROR_SUCCESS) << "sumfile too: listed with its files";
    EXPECT_EQ(Expected(files, L"sums.sha256"), 0) << "sumfile too: with nothing to match";

    // A sumfile passed alongside other inputs is hashed as a normal file.
    list = ListFiles({tree.Path(L"Dir\\sums.sha256"), tree.Path(L"Dir\\a.txt")}, {}, Sha256());
    files = ByName(*list);
    EXPECT_FALSE(list->GetSumfile()) << "sumfile among others: no sumfile";
    EXPECT_TRUE(files.size() == 2 && files.contains(L"sums.sha256") && IsHashed(files, L"a.txt") && Expected(files, L"a.txt") == 0) << "sumfile among others: listed";

    tree.File(L"Dir\\text.txt", "This is not a list of hashes.\n");
    tree.File(L"Dir\\text.sha256", "Neither is this.\n");
    list = ListFiles({tree.Path(L"Dir\\text.txt")}, {}, Sha256());
    files = ByName(*list);
    EXPECT_FALSE(list->GetSumfile()) << "other file: no sumfile";
    EXPECT_TRUE(files.size() == 1 && IsHashed(files, L"text.txt", "This is not a list of hashes.\n")) << "other file: listed";
    list = ListFiles({tree.Path(L"Dir\\text.sha256")}, {}, Sha256());
    files = ByName(*list);
    EXPECT_FALSE(list->GetSumfile()) << "other file with the name of a sumfile: no sumfile";
    EXPECT_TRUE(files.size() == 1 && IsHashed(files, L"text.sha256", "Neither is this.\n")) << "other file with the name of a sumfile: listed";
  }

  TEST(FileList, SumfileAlgorithms) {
    const Tree tree;
    tree.File(L"a.txt");
    tree.File(L"sums.sha256", Sha256Of("content") + "  a.txt\n");
    tree.File(L"sums.sums", Sha256Of("content") + "  a.txt\n");
    tree.File(L"tagged.sums", "SHA256 (a.txt) = " + Sha256Of("content") + "\n");
    tree.File(L"both.sums", HashOf(HashAlgorithm::Md5, "content") + "  a.txt\n" + Sha256Of("content") + "  a.txt\n");
    tree.File(L"partly.sums", HashOf(HashAlgorithm::Md5, "content") + "  a.txt\n" + Digest('1') + "  a.txt\n");
    HashAlgorithm::Selection md5{};
    md5[HashAlgorithm::Md5] = true;
    const FileListOptions only{.look_for_sumfiles = false, .hash_sumfile_too = false, .sumfile_algorithm_only = true};

    auto list = ListFiles({tree.Path(L"sums.sha256")}, {}, md5);
    auto files = ByName(*list);
    EXPECT_TRUE(list->GetAlgorithms()[HashAlgorithm::Md5] && list->GetAlgorithms()[HashAlgorithm::Sha256]) << "algorithm of the sumfile: with what was asked for";
    EXPECT_TRUE(files.size() == 1 && !files.begin()->second->digests[HashAlgorithm::Md5].empty()) << "algorithm of the sumfile: hashed with both";
    EXPECT_EQ(Verified(files, L"a.txt"), k_matched_sha256) << "algorithm of the sumfile: matches";

    list = ListFiles({tree.Path(L"sums.sha256")}, only, md5);
    files = ByName(*list);
    HashAlgorithm::Selection expected{};
    expected[HashAlgorithm::Sha256] = true;
    EXPECT_EQ(list->GetAlgorithms(), expected) << "algorithm of the sumfile only";
    EXPECT_TRUE(files.size() == 1 && files.begin()->second->digests[HashAlgorithm::Md5].empty()) << "algorithm of the sumfile only: hashed with it alone";
    EXPECT_EQ(Verified(files, L"a.txt"), k_matched_sha256) << "algorithm of the sumfile only: matches";

    // Generic sumfile: enable all algorithms matching the digest length.
    list = ListFiles({tree.Path(L"sums.sums")}, only, md5);
    EXPECT_TRUE(list->GetSumfile() && !list->GetSumfile()->algorithm) << "sumfile of no algorithm";
    auto all_of_size = true;
    for (const auto& algorithm : HashAlgorithm::All())
      all_of_size = all_of_size && list->GetAlgorithms()[algorithm.id] == (algorithm.digest_size == 32 || algorithm.id == HashAlgorithm::Md5);
    EXPECT_TRUE(all_of_size) << "sumfile of no algorithm: hashed with all of the size";
    // BitTorrent v2 matches SHA-256 for single-block files.
    EXPECT_EQ(Verified(ByName(*list), L"a.txt"), Matched({HashAlgorithm::Sha256, HashAlgorithm::Btv2})) << "sumfile of no algorithm: matches algorithms that produce the hash";

    // Tagged sumfile: enable only the named algorithm.
    list = ListFiles({tree.Path(L"tagged.sums")}, {}, md5);
    expected[HashAlgorithm::Md5] = true;
    EXPECT_TRUE(list->GetAlgorithms() == expected && Verified(ByName(*list), L"a.txt") == k_matched_sha256) << "sumfile that names the algorithm";

    list = ListFiles({tree.Path(L"both.sums")}, {}, {});
    EXPECT_EQ(Verified(ByName(*list), L"a.txt"), Matched({HashAlgorithm::Md5, HashAlgorithm::Sha256, HashAlgorithm::Btv2})) << "hashes of two algorithms: matches both";

    list = ListFiles({tree.Path(L"partly.sums")}, {}, {});
    EXPECT_EQ(Verified(ByName(*list), L"a.txt"), Matched({HashAlgorithm::Md5}, true)) << "hashes of two algorithms: matches one and not the other";

    // Extension pins untagged hashes of matching length to its algorithm.
    const auto blake3 = HashOf(HashAlgorithm::Blake3, "content");
    const auto same_size = Selection({HashAlgorithm::Sha256, HashAlgorithm::Blake3});
    tree.File(L"other.sha256", blake3 + "  a.txt\n");
    tree.File(L"other.sums", blake3 + "  a.txt\n");
    tree.File(L"shorter.sha256", HashOf(HashAlgorithm::Md5, "content") + "  a.txt\n");
    tree.File(L"tagged.sha256", "BLAKE3 (a.txt) = " + blake3 + "\n");

    list = ListFiles({tree.Path(L"other.sha256")}, {}, same_size);
    EXPECT_EQ(Verified(ByName(*list), L"a.txt"), k_mismatched) << "same-size hash from another algorithm does not match .sha256";
    list = ListFiles({tree.Path(L"other.sums")}, {}, same_size);
    EXPECT_EQ(Verified(ByName(*list), L"a.txt"), Matched({HashAlgorithm::Blake3})) << "same-size hash matches in generic .sums";
    list = ListFiles({tree.Path(L"shorter.sha256")}, {}, {});
    EXPECT_EQ(Verified(ByName(*list), L"a.txt"), Matched({HashAlgorithm::Md5})) << "different-size hash matches its own algorithm";
    list = ListFiles({tree.Path(L"tagged.sha256")}, {}, {});
    EXPECT_EQ(Verified(ByName(*list), L"a.txt"), Matched({HashAlgorithm::Blake3})) << "tagged hash overrides extension algorithm";
  }

  TEST(FileList, SumfileOfTheCodePage) {
    // Invalid UTF-8, so names fall back to the system code page.
    const std::string name = "caf\xE9.txt";
    std::wstring wide(name.size(), L'\0');
    wide.resize(static_cast<size_t>(MultiByteToWideChar(CP_ACP, 0, name.data(), static_cast<int>(name.size()), wide.data(), static_cast<int>(wide.size()))));

    const Tree tree;
    tree.File(wide, "a");
    tree.File(L"b.txt", "b");
    tree.File(L"c.txt", "c");
    tree.File(L"first.sha256", Sha256Of("a") + "  " + name + "\n" + Sha256Of("b") + "  b.txt\n" + Digest('1') + "  c.txt\n");
    tree.File(L"middle.sha256", Sha256Of("b") + "  b.txt\n" + Sha256Of("a") + "  " + name + "\n" + Digest('1') + "  c.txt\n");

    for (const auto sumfile : {L"first.sha256", L"middle.sha256"}) {
      const auto list = ListFiles({tree.Path(sumfile)}, {}, Sha256());
      const auto files = ByName(*list);
      EXPECT_EQ(files.size(), 3) << "code page: all files listed";
      EXPECT_TRUE(IsHashed(files, wide, "a") && Verified(files, wide) == k_matched_sha256) << "code page: non-UTF-8 filename";
      EXPECT_TRUE(IsHashed(files, L"b.txt", "b") && Verified(files, L"b.txt") == k_matched_sha256) << "code page: matching file";
      EXPECT_TRUE(IsHashed(files, L"c.txt", "c") && Verified(files, L"c.txt") == k_mismatched) << "code page: mismatched file";
    }
  }

  TEST(FileList, SumfileNextToFile) {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\a.txt.sha256", Sha256Of("content") + "  a.txt\n");
    tree.File(L"Dir\\b.txt");
    tree.File(L"Dir\\c.txt");
    tree.File(L"Dir\\C.TXT.SHA256", Digest('1') + "\n");
    tree.File(L"Dir\\Sub\\a.txt");
    const FileListOptions look{.look_for_sumfiles = true, .hash_sumfile_too = false, .sumfile_algorithm_only = false};

    auto list = ListFiles({tree.Path(L"Dir\\a.txt")}, look, Sha256());
    auto files = ByName(*list);
    EXPECT_TRUE(files.size() == 1 && Expected(files, L"a.txt") == 1) << "next to a file: its hash";
    EXPECT_EQ(Verified(files, L"a.txt"), k_matched_sha256) << "next to a file: which it matches";
    EXPECT_FALSE(list->GetSumfile()) << "next to a file: no sumfile";

    list = ListFiles({tree.Path(L"Dir\\a.txt")}, {}, Sha256());
    files = ByName(*list);
    EXPECT_TRUE(files.size() == 1 && Expected(files, L"a.txt") == 0) << "next to a file: not looked for unless asked to";

    list = ListFiles({tree.Path(L"Dir\\a.txt")}, look, {});
    files = ByName(*list);
    EXPECT_TRUE(files.size() == 1 && Expected(files, L"a.txt") == 0) << "next to a file: not looked for without its algorithm";

    list = ListFiles({tree.Path(L"Dir\\a.txt"), tree.Path(L"Dir\\c.txt")}, look, Sha256());
    files = ByName(*list);
    EXPECT_TRUE(Expected(files, L"a.txt") == 1 && Expected(files, L"c.txt") == 1) << "next to several files: each has its own";
    EXPECT_TRUE(Verified(files, L"a.txt") == k_matched_sha256 && Verified(files, L"c.txt") == k_mismatched) << "next to several files: which one matches and one does not";

    list = ListFiles({tree.Path(L"Dir")}, look, Sha256());
    files = ByName(*list);
    EXPECT_EQ(files.size(), 6) << "next to files of a directory: all are listed";
    EXPECT_TRUE(Expected(files, L"Dir\\a.txt") == 1 && Verified(files, L"Dir\\a.txt") == k_matched_sha256) << "next to files of a directory: hash of the one that has a sumfile";
    EXPECT_EQ(Expected(files, L"Dir\\b.txt"), 0) << "next to files of a directory: none of the one that has no sumfile";
    EXPECT_EQ(Expected(files, L"Dir\\c.txt"), 1) << "next to files of a directory: whatever the case of its name";
    EXPECT_EQ(Expected(files, L"Dir\\Sub\\a.txt"), 0) << "next to files of a directory: not of one in another directory";
    EXPECT_TRUE(IsHashed(files, L"Dir\\a.txt.sha256", Sha256Of("content") + "  a.txt\n")) << "next to files of a directory: sumfiles are files too";
  }

  TEST(FileList, SumfileNextToFileNames) {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\b.txt", "other");
    const FileListOptions look{.look_for_sumfiles = true, .hash_sumfile_too = false, .sumfile_algorithm_only = false};
    const auto right = Sha256Of("content");

    const auto check = [&](const char* what, const std::string& sums, size_t expected, const Verification& verification) {
      tree.File(L"Dir\\a.txt.sha256", sums);
      auto list = ListFiles({tree.Path(L"Dir\\a.txt")}, look, Sha256());
      auto files = ByName(*list);
      EXPECT_TRUE(Expected(files, L"a.txt") == expected && Verified(files, L"a.txt") == verification) << "single file: " << what;
      list = ListFiles({tree.Path(L"Dir")}, look, Sha256());
      files = ByName(*list);
      EXPECT_TRUE(Expected(files, L"Dir\\a.txt") == expected && Verified(files, L"Dir\\a.txt") == verification) << "directory: " << what;
      EXPECT_EQ(Expected(files, L"Dir\\b.txt"), 0) << "directory (other file): " << what;
    };

    check("ignores other files", Digest('1') + "  a.txt\n" + right + "  b.txt\n", 1, k_mismatched);
    check("matches filename case-insensitively", Digest('1') + "  a.txt\n" + right + "  A.TXT\n" + Digest('2') + "  b.txt\n", 2, k_matched_sha256);
    check("keeps unnamed hashes", Digest('1') + "  a.txt\n" + right + "  -\n" + Digest('2') + "  b.txt\n", 2, k_matched_sha256);
    check("matches basename only", right + "  /home/build/out/a.txt\n" + Digest('1') + "  /home/build/out/b.txt\n", 1, k_matched_sha256);
    check("falls back to all hashes when none match", right + "  renamed.txt\n" + Digest('1') + "  b.txt\n", 2, k_matched_sha256);
  }

  TEST(FileList, SumfileNextToFileAlgorithms) {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    const FileListOptions look{.look_for_sumfiles = true, .hash_sumfile_too = false, .sumfile_algorithm_only = false};
    const auto same_size = Selection({HashAlgorithm::Sha256, HashAlgorithm::Blake3});
    const auto sha256 = Sha256Of("content");
    const auto blake3 = HashOf(HashAlgorithm::Blake3, "content");

    const auto check = [&](const char* what, const std::string& in_sha256, const std::string& in_blake3, const Verification& verification) {
      tree.File(L"Dir\\a.txt.sha256", in_sha256 + "\n");
      tree.File(L"Dir\\a.txt.blake3", in_blake3 + "\n");
      auto list = ListFiles({tree.Path(L"Dir\\a.txt")}, look, same_size);
      EXPECT_EQ(Verified(ByName(*list), L"a.txt"), verification) << "single file: " << what;
      list = ListFiles({tree.Path(L"Dir")}, look, same_size);
      EXPECT_EQ(Verified(ByName(*list), L"Dir\\a.txt"), verification) << "directory: " << what;
    };

    check("both match", sha256, blake3, Matched({HashAlgorithm::Sha256, HashAlgorithm::Blake3}));
    check("sha256 mismatch", Digest('1'), blake3, Matched({HashAlgorithm::Blake3}, true));
    check("blake3 mismatch", sha256, Digest('1'), Matched({HashAlgorithm::Sha256}, true));
    check("swapped hashes", blake3, sha256, k_mismatched);
    check("one of multiple matches", Digest('1') + "\n" + sha256, blake3, Matched({HashAlgorithm::Sha256, HashAlgorithm::Blake3}));
  }

  TEST(FileList, SumfileOfExport) {
    const Tree tree;
    const std::pair<std::wstring, std::string> named[] = {
      {   L"hello.txt",     "plain"},
      {  L" hello.txt",     "blank"},
      {           L"-",      "dash"},
      {L";archive.bin", "semicolon"},
      {  L"#1 hit.mp3",    "number"},
      {   L"# hit.mp3",   "comment"},
    };
    std::vector<nt::Path> paths;
    for (const auto& [name, content] : named) {
      tree.File(L"Dir\\" + name, content);
      paths.push_back(tree.Path(L"Dir\\" + name));
    }
    const auto algorithms = Selection({HashAlgorithm::Crc32, HashAlgorithm::Sha256});
    const auto hashed = ListFiles(paths, {}, algorithms);

    const ExportFormat sums{.kind = ExportFormat::Kind::Sums, .algorithm = HashAlgorithm::Sha256};
    const ExportFormat dot_hash{.kind = ExportFormat::Kind::DotHash, .algorithm = {}};
    const ExportFormat sfv{.kind = ExportFormat::Kind::Sfv, .algorithm = {}};
    ExportOptions of_coreutils;
    of_coreutils.double_space = of_coreutils.forward_slashes = true;
    ExportOptions with_comments;
    with_comments.dot_hash = true;
    const std::pair<ExportFormat, ExportOptions> exports[] = {
      {    sums,            {}},
      {    sums,  of_coreutils},
      {    sums, with_comments},
      {dot_hash,            {}},
      {     sfv,            {}},
      {     sfv,  of_coreutils},
    };
    for (const auto& [format, options] : exports) {
      const auto sumfile = L"Dir\\sums." + std::wstring{format.GetExtension(), format.GetExtension() + std::strlen(format.GetExtension())};
      tree.File(sumfile, Export(format, options, hashed->GetFiles()));
      const auto list = ListFiles({tree.Path(sumfile)}, {}, algorithms);
      const auto files = ByName(*list);
      EXPECT_EQ(files.size(), std::size(named)) << format.GetName() << ": file count";
      for (const auto& [name, content] : named)
        EXPECT_TRUE(IsHashed(files, name, content) && Verified(files, name)->GetVerdict() == Verification::Verdict::Match) << format.GetName() << ": match";
    }
  }

  TEST(FileList, SumfileOfExportElsewhere) {
    const Tree tree;
    tree.File(L"Data\\Dir\\a.txt");
    // Decoy file with the same name in another directory.
    tree.File(L"Other\\a.txt", "other");
    const auto hashed = ListFiles({tree.Path(L"Data\\Dir\\a.txt")}, {}, Sha256());

    for (const auto directory : {L"Data\\Dir", L"Data", L"Other", L"Data\\Dir\\Sub"}) {
      ExportOptions options;
      options.directory = tree.Path(directory);
      const auto sumfile = std::wstring{directory} + L"\\sums.sha256";
      tree.File(sumfile, Export({.kind = ExportFormat::Kind::Sums, .algorithm = HashAlgorithm::Sha256}, options, hashed->GetFiles()));

      const auto list = ListFiles({tree.Path(sumfile)}, {}, Sha256());
      const auto& files = list->GetFiles();
      EXPECT_EQ(files.size(), 1) << "file count";
      if (files.size() == 1)
        EXPECT_TRUE(files.front().path == tree.Path(L"Data\\Dir\\a.txt") && files.front().verification == k_matched_sha256) << "matches original file";
    }
  }

  TEST(FileList, Links) {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Other\\d.txt");
    const auto junction = tree.Link(L"Dir\\Junction", L"Other", L"/J");
    const auto file_link = tree.Link(L"Dir\\Link.txt", L"Other\\d.txt", L"");
    if (!junction || !file_link)
      std::printf("Not tested: %s%s\n", junction ? "" : "junctions ", file_link ? "" : "links to files");

    auto list = ListFiles({tree.Path(L"Dir")}, {}, Sha256());
    auto files = ByName(*list);
    EXPECT_TRUE(files.size() == 1 && IsHashed(files, L"Dir\\a.txt")) << "links in a directory: not followed";

    if (junction) {
      list = ListFiles({tree.Path(L"Dir\\Junction")}, {}, Sha256());
      files = ByName(*list);
      EXPECT_TRUE(files.size() == 1 && IsHashed(files, L"Junction\\d.txt")) << "junction that was asked for: gone into";
    }

    if (file_link) {
      list = ListFiles({tree.Path(L"Dir\\Link.txt")}, {}, Sha256());
      files = ByName(*list);
      EXPECT_TRUE(files.size() == 1 && IsHashed(files, L"Link.txt")) << "link to a file that was asked for: followed";
    }
  }

  // Many case variations of the same directory should deduplicate and not leak handles.
  TEST(FileList, Spellings) {
    const Tree tree;
    tree.File(L"Dir\\Some Directory\\a.txt");
    tree.File(L"Dir\\Some Directory\\b.txt");

    std::string lines;
    for (auto i = 0; i < 4096; ++i) {
      std::string directory = "some directory";
      for (size_t bit = 0; bit < directory.size(); ++bit)
        if (i >> bit & 1)
          directory[bit] = static_cast<char>(std::toupper(directory[bit]));
      lines += Digest('1') + "  " + directory + (i % 2 ? "/a.txt\n" : "/B.TXT\n");
    }
    tree.File(L"Dir\\sums.sha256", lines);

    DWORD before = 0;
    GetProcessHandleCount(GetCurrentProcess(), &before);
    const auto list = ListFiles({tree.Path(L"Dir\\sums.sha256")}, {}, Sha256());
    DWORD after = 0;
    GetProcessHandleCount(GetCurrentProcess(), &after);

    const auto files = ByName(*list);
    EXPECT_TRUE(files.size() == 2 && IsHashed(files, L"Some Directory\\a.txt") && IsHashed(files, L"Some Directory\\b.txt")) << "spellings: two files";
    EXPECT_TRUE(Expected(files, L"Some Directory\\a.txt") == 2048 && Expected(files, L"Some Directory\\b.txt") == 2048) << "spellings: every line counts";
    // Verify no directory or file handles were leaked.
    EXPECT_LT(after, before + 16) << "spellings: no file or directory is left open";
  }

  TEST(FileList, Cancel) {
    const Tree tree;
    const std::string content(4 << 20, 'x');
    for (auto i = 0; i < 40; ++i)
      tree.File(L"Dir\\File " + std::to_wstring(i) + L".bin", content);

    {
      const auto list = ListFiles({tree.Path(L"Dir")}, {}, Sha256(), [](FileList& files) { files.Cancel(); });
      size_t hashed = 0;
      size_t cancelled = 0;
      for (const auto& file : list->GetFiles()) {
        hashed += file.error == ERROR_SUCCESS && file.digests[HashAlgorithm::Sha256].size() == 32;
        cancelled += file.error == ERROR_CANCELLED && file.digests[HashAlgorithm::Sha256].empty();
      }
      // Allow one extra entry for the directory itself if enumeration was interrupted.
      EXPECT_TRUE(list->IsFinished() && hashed + cancelled >= list->GetFiles().size() - 1) << "cancelled: finished";
      EXPECT_TRUE(cancelled != 0 && hashed < 40) << "cancelled: before all were hashed";
    }
    {
      tree.File(L"Dir\\a.txt");
      tree.File(L"Dir\\a.txt.sha256", Sha256Of("content") + "\n");
      tree.File(L"Dir\\b.txt");
      tree.File(L"Dir\\b.txt.sha256", Sha256Of("content") + "\n");

      // Cancel after events arrive, before Process() handles them.
      const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
      const std::vector paths{tree.Path(L"Dir\\a.txt"), tree.Path(L"Dir\\b.txt")};
      FileList list{
        paths,
        {.look_for_sumfiles = true, .hash_sumfile_too = false, .sumfile_algorithm_only = false},
        Sha256(),
        engine::Session{event}
      };
      WaitForSingleObject(event, 60000);
      list.Cancel();
      while (!list.Process())
        if (WaitForSingleObject(event, 60000) != WAIT_OBJECT_0)
          break;
      EXPECT_TRUE(list.IsFinished() && list.GetFiles().size() == 2) << "cancelled before sumfiles: finished";
      for (const auto& file : list.GetFiles())
        EXPECT_TRUE(file.expected.empty()) << "cancelled before sumfiles: no sumfiles loaded";
      CloseHandle(event);
    }
    {
      const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
      const std::vector paths{tree.Path(L"Dir")};
      FileList list{paths, {}, Sha256(), engine::Session{event}};
      WaitForSingleObject(event, 60000);
      list.Process();
      list.Close();
      EXPECT_TRUE(list.IsFinished() && list.Process()) << "closed: finished with what there is";
      for (const auto& file : list.GetFiles())
        EXPECT_TRUE(file.error == ERROR_SUCCESS || file.error == ERROR_CANCELLED) << "closed: each file is hashed or was given up on";
      CloseHandle(event);
    }
  }
} // namespace
