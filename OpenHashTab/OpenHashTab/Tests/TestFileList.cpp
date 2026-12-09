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
#include "../FileList.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>

namespace {
  int s_checks;
  int s_failures;

  void Check(const char* what, bool condition) {
    ++s_checks;
    if (condition)
      return;
    ++s_failures;
    std::printf("FAILED %s\n", what);
    std::fflush(stdout);
  }

  // Digests of nothing in particular, as the files are only listed
  std::string Digest(char digit) {
    return std::string(64, digit);
  }

  // A directory for the files of a test, which is removed with all that is in it at the end
  class Tree {
    std::filesystem::path _root;

  public:
    Tree() {
      // The directory for temporary files may be given by its short names, which would not be the names that
      // the files are listed by
      wchar_t temp[MAX_PATH + 1];
      wchar_t temp_long[MAX_PATH + 1];
      if (!GetTempPathW(MAX_PATH + 1, temp) || !GetLongPathNameW(temp, temp_long, MAX_PATH + 1)) {
        std::printf("No directory for temporary files\n");
        std::exit(1);
      }
      _root = std::filesystem::path{temp_long} / (L"FileListTests-" + std::to_wstring(GetCurrentProcessId()));
      std::filesystem::remove_all(_root);
      std::filesystem::create_directories(_root);
    }

    ~Tree() {
      std::error_code error;
      std::filesystem::remove_all(_root, error);
    }

    Tree(const Tree&) = delete;
    Tree& operator=(const Tree&) = delete;

    [[nodiscard]] std::wstring Win32(std::wstring_view name = {}) const {
      return name.empty() ? _root.native() : (_root / name).native();
    }

    [[nodiscard]] nt::Path Path(std::wstring_view name = {}) const {
      nt::Path path;
      Check("the path of a file of the test", NT_SUCCESS(nt::Path::FromWin32(Win32(name), path)));
      return path;
    }

    void File(std::wstring_view name, std::string_view content = "content") const {
      const auto path = _root / name;
      std::filesystem::create_directories(path.parent_path());
      std::ofstream{path, std::ios::binary} << content;
    }

    // Whether it could be made, which takes a privilege for a symbolic link
    [[nodiscard]] bool Link(std::wstring_view name, std::wstring_view target, const wchar_t* kind) const {
      const auto command = std::wstring{L"mklink "} + kind + L" \"" + Win32(name) + L"\" \"" + Win32(target) + L"\" >nul 2>&1";
      return _wsystem(command.c_str()) == 0;
    }

    // Before the rest is removed, so that this does not get to what the junction leads to
    void RemoveJunction(std::wstring_view name) const { RemoveDirectoryW(Win32(name).c_str()); }
  };

  LegacyHashAlgorithm::Selection Sha256() {
    LegacyHashAlgorithm::Selection algorithms{};
    algorithms[static_cast<size_t>(LegacyHashAlgorithm::IdxByName("SHA-256"))] = true;
    return algorithms;
  }

  using Listed = std::map<std::wstring, const FileList::File*>;

  Listed ByName(const FileList& list) {
    Listed files;
    for (const auto& file : list.files)
      Check("a file is listed once", files.emplace(file.name, &file).second);
    return files;
  }

  bool IsOpen(const Listed& files, const wchar_t* name) {
    const auto file = files.find(name);
    return file != files.end() && NT_SUCCESS(file->second->status) && file->second->handle;
  }

  size_t Expected(const Listed& files, const std::wstring& name) {
    const auto file = files.find(name);
    return file == files.end() ? static_cast<size_t>(-1) : file->second->expected_hashes.size();
  }

  void TestDirectory() {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\Sub\\b.txt");
    tree.File(L"Dir\\Sub\\Deep\\c.txt");
    tree.File(L"Other\\d.txt");

    const auto list = ListFiles({tree.Path(L"Dir")}, {}, Sha256());
    const auto files = ByName(list);
    Check("directory: what is in it is relative to where it is", list.base == tree.Path());
    Check("directory: no sumfile", list.sumfile_type == -2);
    Check("directory: all that is in it", files.size() == 3);
    Check("directory: file", IsOpen(files, L"Dir\\a.txt"));
    Check("directory: file below", IsOpen(files, L"Dir\\Sub\\b.txt"));
    Check("directory: file further below", IsOpen(files, L"Dir\\Sub\\Deep\\c.txt"));

    Check("nothing", ListFiles({}, {}, Sha256()).files.empty());
  }

  void TestSeveral() {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\Sub\\b.txt");
    tree.File(L"Dir\\Sub\\Deep\\c.txt");
    tree.File(L"Other\\d.txt");

    // A file, a directory, and files of that directory once more, one of them written in another way
    auto list = ListFiles({tree.Path(L"Dir\\a.txt"), tree.Path(L"Dir\\Sub"), tree.Path(L"Dir\\Sub\\b.txt"), tree.Path(L"DIR\\.\\SUB\\DEEP\\C.TXT")}, {}, Sha256());
    auto files = ByName(list);
    Check("several: relative to the directory they are all in", list.base == tree.Path(L"Dir"));
    Check("several: each file once", files.size() == 3);
    Check("several: file", IsOpen(files, L"a.txt"));
    Check("several: file of a directory", IsOpen(files, L"Sub\\b.txt"));
    Check("several: file by the name it has on disk", IsOpen(files, L"Sub\\Deep\\c.txt"));

    list = ListFiles({tree.Path(L"Dir\\Sub\\b.txt"), tree.Path(L"Other\\d.txt")}, {}, Sha256());
    files = ByName(list);
    Check("apart: relative to the directory above both", list.base == tree.Path());
    Check("apart: one", IsOpen(files, L"Dir\\Sub\\b.txt"));
    Check("apart: other", IsOpen(files, L"Other\\d.txt"));

    list = ListFiles({tree.Path(L"Dir\\missing.txt")}, {}, Sha256());
    Check("missing: listed", list.files.size() == 1);
    Check("missing: by its name", list.files.front().name == L"missing.txt");
    Check("missing: with the reason", list.files.front().status == STATUS_OBJECT_NAME_NOT_FOUND && !list.files.front().handle);
  }

  void TestSumfile() {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\Sub\\b.txt");
    tree.File(L"Dir\\Sub\\Deep\\c.txt");
    tree.File(L"Other\\d.txt");
    const auto outside = tree.Win32(L"Other\\d.txt");
    const std::string outside_utf8{outside.begin(), outside.end()};
    tree.File(
      L"Dir\\sums.sha256",
      Digest('1') + "  a.txt\n"
        + Digest('2') + "  ./Sub/b.txt\n"
        + Digest('3') + "  SUB/DEEP/C.TXT\n"
        + Digest('4') + "  ../Other/d.txt\n"
        + Digest('5') + "  missing.txt\n"
        + Digest('6') + "  Sub/../A.TXT\n"
        + Digest('7') + "  " + outside_utf8 + "\n"
    );

    auto list = ListFiles({tree.Path(L"Dir\\sums.sha256")}, {}, Sha256());
    auto files = ByName(list);
    Check("sumfile: of the algorithm of its extension", list.sumfile_type == LegacyHashAlgorithm::IdxByName("SHA-256"));
    Check("sumfile: names are relative to where it is", list.base == tree.Path(L"Dir"));
    Check("sumfile: each file once, without the sumfile", files.size() == 5);
    Check("sumfile: file", IsOpen(files, L"a.txt"));
    Check("sumfile: file named twice has both hashes", Expected(files, L"a.txt") == 2);
    Check("sumfile: file below", IsOpen(files, L"Sub\\b.txt") && Expected(files, L"Sub\\b.txt") == 1);
    Check("sumfile: file by the name it has on disk", IsOpen(files, L"Sub\\Deep\\c.txt"));
    Check("sumfile: file that is not below it by its full path", IsOpen(files, outside.c_str()));
    Check("sumfile: file named by two paths has both hashes", Expected(files, outside) == 2);
    Check("sumfile: missing file", files.contains(L"missing.txt") && files[L"missing.txt"]->status == STATUS_OBJECT_NAME_NOT_FOUND);
    for (const auto& file : list.files)
      for (const auto& expected : file.expected_hashes)
        Check("sumfile: hashes are of no algorithm in particular", expected.algorithm == -1 && expected.hash.size() == 32);

    list = ListFiles({tree.Path(L"Dir\\sums.sha256")}, {.look_for_sumfiles = false, .hash_sumfile_too = true}, Sha256());
    files = ByName(list);
    Check("sumfile too: listed with its files", files.size() == 6 && IsOpen(files, L"sums.sha256"));

    // One of several paths is a file like any other
    list = ListFiles({tree.Path(L"Dir\\sums.sha256"), tree.Path(L"Dir\\a.txt")}, {}, Sha256());
    files = ByName(list);
    Check("sumfile among others: no sumfile", list.sumfile_type == -2);
    Check("sumfile among others: listed", files.size() == 2 && IsOpen(files, L"sums.sha256") && Expected(files, L"a.txt") == 0);

    tree.File(L"Dir\\text.txt", "This is not a list of hashes.\n");
    tree.File(L"Dir\\text.sha256", "Neither is this.\n");
    for (const auto name : {L"Dir\\text.txt", L"Dir\\text.sha256"}) {
      list = ListFiles({tree.Path(name)}, {}, Sha256());
      Check("other file: no sumfile", list.sumfile_type == -2);
      Check("other file: listed", list.files.size() == 1 && NT_SUCCESS(list.files.front().status));
    }
  }

  void TestSumfileNextToFile() {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\a.txt.sha256", Digest('1') + "  a.txt\n");
    tree.File(L"Dir\\b.txt");
    const FileListOptions look{.look_for_sumfiles = true, .hash_sumfile_too = false};

    auto list = ListFiles({tree.Path(L"Dir\\a.txt")}, look, Sha256());
    Check("next to a file: its hash", list.files.size() == 1 && list.files.front().expected_hashes.size() == 1);
    Check("next to a file: no sumfile", list.sumfile_type == -2);

    list = ListFiles({tree.Path(L"Dir\\a.txt")}, {}, Sha256());
    Check("next to a file: not looked for unless asked to", list.files.size() == 1 && list.files.front().expected_hashes.empty());

    list = ListFiles({tree.Path(L"Dir\\a.txt")}, look, {});
    Check("next to a file: not looked for without its algorithm", list.files.size() == 1 && list.files.front().expected_hashes.empty());

    list = ListFiles({tree.Path(L"Dir")}, look, Sha256());
    const auto files = ByName(list);
    Check("next to files of a directory: all are listed", files.size() == 3);
    Check("next to files of a directory: hash of the one that has a sumfile", Expected(files, L"Dir\\a.txt") == 1);
    Check("next to files of a directory: none of the one that has no sumfile", Expected(files, L"Dir\\b.txt") == 0);
  }

  void TestLinks() {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Other\\d.txt");
    const auto junction = tree.Link(L"Dir\\Junction", L"Other", L"/J");
    const auto file_link = tree.Link(L"Dir\\Link.txt", L"Other\\d.txt", L"");
    if (!junction || !file_link)
      std::printf("Not tested: %s%s\n", junction ? "" : "junctions ", file_link ? "" : "links to files");

    auto list = ListFiles({tree.Path(L"Dir")}, {}, Sha256());
    auto files = ByName(list);
    Check("links in a directory: not followed", files.size() == 1 && IsOpen(files, L"Dir\\a.txt"));

    if (junction) {
      list = ListFiles({tree.Path(L"Dir\\Junction")}, {}, Sha256());
      files = ByName(list);
      Check("junction that was asked for: gone into", files.size() == 1 && IsOpen(files, L"Junction\\d.txt"));
      tree.RemoveJunction(L"Dir\\Junction");
    }

    if (file_link) {
      list = ListFiles({tree.Path(L"Dir\\Link.txt")}, {}, Sha256());
      files = ByName(list);
      Check("link to a file that was asked for: followed", files.size() == 1 && IsOpen(files, L"Link.txt"));
    }
  }

  // One directory asked for in many ways, which is to be one directory to the file system too
  void TestSpellings() {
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

    const auto files = ByName(list);
    Check("spellings: two files", files.size() == 2 && IsOpen(files, L"Some Directory\\a.txt") && IsOpen(files, L"Some Directory\\b.txt"));
    Check("spellings: every line counts", Expected(files, L"Some Directory\\a.txt") == 2048 && Expected(files, L"Some Directory\\b.txt") == 2048);
    // The two files are open, and nothing is for each way of writing where they are
    Check("spellings: no directory is left open", after < before + 16);
  }
} // namespace

int main() {
  TestDirectory();
  TestSeveral();
  TestSumfile();
  TestSumfileNextToFile();
  TestLinks();
  TestSpellings();
  std::printf("%d checks, %d failed\n", s_checks, s_failures);
  return s_failures ? 1 : 0;
}
