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

  // Digests of nothing in particular, which no file hashes to
  std::string Digest(char digit) {
    return std::string(64, digit);
  }

  // What a file hashes to, as a sumfile has it
  std::string Sha256Of(std::string_view content) {
    const auto& algorithm = HashAlgorithm::All()[HashAlgorithm::Sha256];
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

  HashAlgorithm::Selection Sha256() {
    HashAlgorithm::Selection algorithms{};
    algorithms[HashAlgorithm::Sha256] = true;
    return algorithms;
  }

  // The files for the paths, once all of them are found and hashed. With something to do when the first of that
  // comes about, if there is.
  template <typename Fn = void (*)(FileList&)>
  std::unique_ptr<FileList> ListFiles(
    const std::list<nt::Path>& paths,
    const FileListOptions& options,
    const HashAlgorithm::Selection& algorithms,
    Fn&& at_first = [](FileList&) {}
  ) {
    const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    auto list = std::make_unique<FileList>(paths, options, algorithms, engine::Session{event});
    auto first = true;
    while (!list->Process()) {
      if (WaitForSingleObject(event, 60000) != WAIT_OBJECT_0) {
        Check("the files are finished in time", false);
        break;
      }
      if (std::exchange(first, false))
        at_first(*list);
    }
    Check("finished stays finished", list->IsFinished() && list->Process());
    CloseHandle(event);
    return list;
  }

  using Listed = std::map<std::wstring, const FileList::File*>;

  Listed ByName(const FileList& list) {
    Listed files;
    for (const auto& file : list.GetFiles())
      Check("a file is listed once", files.emplace(file.GetDisplayName(), &file).second);
    return files;
  }

  // Whether the file is listed, and hashed to what a file with this in it hashes to
  bool IsHashed(const Listed& files, const std::wstring& name, std::string_view content = "content") {
    const auto file = files.find(name);
    if (file == files.end() || file->second->GetError() != ERROR_SUCCESS)
      return false;
    const auto hash = file->second->GetHash(HashAlgorithm::Sha256);
    std::string text;
    for (const auto byte : hash) {
      char hex[3];
      std::snprintf(hex, sizeof(hex), "%02x", byte);
      text += hex;
    }
    return text == Sha256Of(content) && file->second->GetSize() == content.size();
  }

  DWORD Error(const Listed& files, const std::wstring& name) {
    const auto file = files.find(name);
    return file == files.end() ? static_cast<DWORD>(-1) : file->second->GetError();
  }

  size_t Expected(const Listed& files, const std::wstring& name) {
    const auto file = files.find(name);
    return file == files.end() ? static_cast<size_t>(-1) : file->second->GetExpectedHashes().size();
  }

  int Match(const Listed& files, const std::wstring& name) {
    const auto file = files.find(name);
    return file == files.end() ? -3 : file->second->GetMatchState();
  }

  void TestDirectory() {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\Sub\\b.txt");
    tree.File(L"Dir\\Sub\\Deep\\c.txt", "deep");
    tree.File(L"Other\\d.txt");

    const auto list = ListFiles({tree.Path(L"Dir")}, {}, Sha256());
    const auto files = ByName(*list);
    Check("directory: what is in it is relative to where it is", list->GetBase() == tree.Path());
    Check("directory: no sumfile", list->GetSumfileType() == -2);
    Check("directory: all that is in it", files.size() == 3);
    Check("directory: file", IsHashed(files, L"Dir\\a.txt"));
    Check("directory: file below", IsHashed(files, L"Dir\\Sub\\b.txt"));
    Check("directory: file further below", IsHashed(files, L"Dir\\Sub\\Deep\\c.txt", "deep"));
    Check("directory: nothing to match", Match(files, L"Dir\\a.txt") == FileList::File::MatchState_None);
    Check("directory: all of it is hashed", list->GetProgress(256) == 256);
    Check("directory: hashed with what was asked for", list->GetAlgorithms() == Sha256());

    const auto nothing = ListFiles({}, {}, Sha256());
    Check("nothing", nothing->GetFiles().empty() && nothing->GetBase().IsEmpty() && nothing->GetProgress(256) == 0);
  }

  void TestSeveral() {
    const Tree tree;
    tree.File(L"Dir\\a.txt");
    tree.File(L"Dir\\Sub\\b.txt");
    tree.File(L"Dir\\Sub\\Deep\\c.txt");
    tree.File(L"Other\\d.txt");

    // A file, a directory, and files of that directory once more, one of them written in another way
    auto list = ListFiles({tree.Path(L"Dir\\a.txt"), tree.Path(L"Dir\\Sub"), tree.Path(L"Dir\\Sub\\b.txt"), tree.Path(L"DIR\\.\\SUB\\DEEP\\C.TXT")}, {}, Sha256());
    auto files = ByName(*list);
    Check("several: relative to the directory they are all in", list->GetBase() == tree.Path(L"Dir"));
    Check("several: each file once", files.size() == 3);
    Check("several: file", IsHashed(files, L"a.txt"));
    Check("several: file of a directory", IsHashed(files, L"Sub\\b.txt"));
    Check("several: file by the name it has on disk", IsHashed(files, L"Sub\\Deep\\c.txt"));

    list = ListFiles({tree.Path(L"Dir\\Sub\\b.txt"), tree.Path(L"Other\\d.txt")}, {}, Sha256());
    files = ByName(*list);
    Check("apart: relative to the directory above both", list->GetBase() == tree.Path());
    Check("apart: one", IsHashed(files, L"Dir\\Sub\\b.txt"));
    Check("apart: other", IsHashed(files, L"Other\\d.txt"));

    list = ListFiles({tree.Path(L"Dir\\missing.txt")}, {}, Sha256());
    files = ByName(*list);
    Check("missing: listed by its name", files.size() == 1 && files.contains(L"missing.txt"));
    Check("missing: with the reason", Error(files, L"missing.txt") == ERROR_FILE_NOT_FOUND);
    Check("missing: where it was asked for", list->GetBase() == tree.Path(L"Dir"));

    list = ListFiles({tree.Path(L"Dir\\missing.txt"), tree.Path(L"Dir\\a.txt")}, {}, Sha256());
    files = ByName(*list);
    Check("missing among others: both listed", files.size() == 2 && Error(files, L"missing.txt") == ERROR_FILE_NOT_FOUND && IsHashed(files, L"a.txt"));
  }

  void TestSumfile() {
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
    Check("sumfile: of the algorithm of its extension", list->GetSumfileType() == HashAlgorithm::Sha256);
    Check("sumfile: names are relative to where it is", list->GetBase() == tree.Path(L"Dir"));
    Check("sumfile: each file once, without the sumfile", files.size() == 6);
    Check("sumfile: file", IsHashed(files, L"a.txt"));
    Check("sumfile: file named twice has both hashes", Expected(files, L"a.txt") == 2);
    Check("sumfile: one of which it matches", Match(files, L"a.txt") == HashAlgorithm::Sha256);
    Check("sumfile: file below", IsHashed(files, L"Sub\\b.txt", "below") && Expected(files, L"Sub\\b.txt") == 1);
    Check("sumfile: which matches", Match(files, L"Sub\\b.txt") == HashAlgorithm::Sha256);
    Check("sumfile: file by the name it has on disk", IsHashed(files, L"Sub\\Deep\\c.txt"));
    Check("sumfile: which does not match", Match(files, L"Sub\\Deep\\c.txt") == FileList::File::MatchState_Mismatch);
    Check("sumfile: file that is not below it by its full path", IsHashed(files, outside));
    Check("sumfile: file named by two paths has both hashes", Expected(files, outside) == 2);
    Check("sumfile: missing file", Error(files, L"missing.txt") == ERROR_FILE_NOT_FOUND && Expected(files, L"missing.txt") == 1);
    Check("sumfile: directory is no file", Error(files, L"Sub") == ERROR_ACCESS_DENIED && Expected(files, L"Sub") == 1);
    for (const auto& file : list->GetFiles())
      for (const auto& expected : file.GetExpectedHashes())
        Check("sumfile: hashes are of no algorithm in particular", expected.algorithm == -1 && expected.hash.size() == 32);

    list = ListFiles({tree.Path(L"Dir\\sums.sha256")}, {.look_for_sumfiles = false, .hash_sumfile_too = true, .sumfile_algorithm_only = false}, Sha256());
    files = ByName(*list);
    Check("sumfile too: listed with its files", files.size() == 7 && files.contains(L"sums.sha256") && Error(files, L"sums.sha256") == ERROR_SUCCESS);
    Check("sumfile too: with nothing to match", Expected(files, L"sums.sha256") == 0);

    // One of several paths is a file like any other
    list = ListFiles({tree.Path(L"Dir\\sums.sha256"), tree.Path(L"Dir\\a.txt")}, {}, Sha256());
    files = ByName(*list);
    Check("sumfile among others: no sumfile", list->GetSumfileType() == -2);
    Check("sumfile among others: listed", files.size() == 2 && files.contains(L"sums.sha256") && IsHashed(files, L"a.txt") && Expected(files, L"a.txt") == 0);

    tree.File(L"Dir\\text.txt", "This is not a list of hashes.\n");
    tree.File(L"Dir\\text.sha256", "Neither is this.\n");
    list = ListFiles({tree.Path(L"Dir\\text.txt")}, {}, Sha256());
    files = ByName(*list);
    Check("other file: no sumfile", list->GetSumfileType() == -2);
    Check("other file: listed", files.size() == 1 && IsHashed(files, L"text.txt", "This is not a list of hashes.\n"));
    list = ListFiles({tree.Path(L"Dir\\text.sha256")}, {}, Sha256());
    files = ByName(*list);
    Check("other file with the name of a sumfile: no sumfile", list->GetSumfileType() == -2);
    Check("other file with the name of a sumfile: listed", files.size() == 1 && IsHashed(files, L"text.sha256", "Neither is this.\n"));
  }

  // A sumfile says what its files are to be hashed with
  void TestSumfileAlgorithms() {
    const Tree tree;
    tree.File(L"a.txt");
    tree.File(L"sums.sha256", Sha256Of("content") + "  a.txt\n");
    tree.File(L"sums.sums", Sha256Of("content") + "  a.txt\n");
    tree.File(L"tagged.sums", "SHA256 (a.txt) = " + Sha256Of("content") + "\n");
    HashAlgorithm::Selection md5{};
    md5[HashAlgorithm::Md5] = true;
    const FileListOptions only{.look_for_sumfiles = false, .hash_sumfile_too = false, .sumfile_algorithm_only = true};

    auto list = ListFiles({tree.Path(L"sums.sha256")}, {}, md5);
    auto files = ByName(*list);
    Check("algorithm of the sumfile: with what was asked for", list->GetAlgorithms()[HashAlgorithm::Md5] && list->GetAlgorithms()[HashAlgorithm::Sha256]);
    Check("algorithm of the sumfile: hashed with both", files.size() == 1 && !files.begin()->second->GetHash(HashAlgorithm::Md5).empty());
    Check("algorithm of the sumfile: matches", Match(files, L"a.txt") == HashAlgorithm::Sha256);

    list = ListFiles({tree.Path(L"sums.sha256")}, only, md5);
    files = ByName(*list);
    HashAlgorithm::Selection expected{};
    expected[HashAlgorithm::Sha256] = true;
    Check("algorithm of the sumfile only", list->GetAlgorithms() == expected);
    Check("algorithm of the sumfile only: hashed with it alone", files.size() == 1 && files.begin()->second->GetHash(HashAlgorithm::Md5).empty());
    Check("algorithm of the sumfile only: matches", Match(files, L"a.txt") == HashAlgorithm::Sha256);

    // A sumfile of no algorithm in particular: all that have hashes of the size
    list = ListFiles({tree.Path(L"sums.sums")}, only, md5);
    Check("sumfile of no algorithm", list->GetSumfileType() == -1);
    auto all_of_size = true;
    for (const auto& algorithm : HashAlgorithm::All())
      all_of_size = all_of_size && list->GetAlgorithms()[algorithm.id] == (algorithm.digest_size == 32 || algorithm.id == HashAlgorithm::Md5);
    Check("sumfile of no algorithm: hashed with all of the size", all_of_size);
    Check("sumfile of no algorithm: matches the best of them", HashAlgorithm::All()[static_cast<size_t>(Match(ByName(*list), L"a.txt"))].is_secure);

    // Unless it says what each hash is of
    list = ListFiles({tree.Path(L"tagged.sums")}, {}, md5);
    expected[HashAlgorithm::Md5] = true;
    Check("sumfile that names the algorithm", list->GetAlgorithms() == expected && Match(ByName(*list), L"a.txt") == HashAlgorithm::Sha256);
  }

  void TestSumfileNextToFile() {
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
    Check("next to a file: its hash", files.size() == 1 && Expected(files, L"a.txt") == 1);
    Check("next to a file: which it matches", Match(files, L"a.txt") == HashAlgorithm::Sha256);
    Check("next to a file: no sumfile", list->GetSumfileType() == -2);

    list = ListFiles({tree.Path(L"Dir\\a.txt")}, {}, Sha256());
    files = ByName(*list);
    Check("next to a file: not looked for unless asked to", files.size() == 1 && Expected(files, L"a.txt") == 0);

    list = ListFiles({tree.Path(L"Dir\\a.txt")}, look, {});
    files = ByName(*list);
    Check("next to a file: not looked for without its algorithm", files.size() == 1 && Expected(files, L"a.txt") == 0);

    list = ListFiles({tree.Path(L"Dir\\a.txt"), tree.Path(L"Dir\\c.txt")}, look, Sha256());
    files = ByName(*list);
    Check("next to several files: each has its own", Expected(files, L"a.txt") == 1 && Expected(files, L"c.txt") == 1);
    Check("next to several files: which one matches and one does not", Match(files, L"a.txt") == HashAlgorithm::Sha256 && Match(files, L"c.txt") == FileList::File::MatchState_Mismatch);

    list = ListFiles({tree.Path(L"Dir")}, look, Sha256());
    files = ByName(*list);
    Check("next to files of a directory: all are listed", files.size() == 6);
    Check("next to files of a directory: hash of the one that has a sumfile", Expected(files, L"Dir\\a.txt") == 1 && Match(files, L"Dir\\a.txt") == HashAlgorithm::Sha256);
    Check("next to files of a directory: none of the one that has no sumfile", Expected(files, L"Dir\\b.txt") == 0);
    Check("next to files of a directory: whatever the case of its name", Expected(files, L"Dir\\c.txt") == 1);
    Check("next to files of a directory: not of one in another directory", Expected(files, L"Dir\\Sub\\a.txt") == 0);
    Check("next to files of a directory: sumfiles are files too", IsHashed(files, L"Dir\\a.txt.sha256", Sha256Of("content") + "  a.txt\n"));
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
    auto files = ByName(*list);
    Check("links in a directory: not followed", files.size() == 1 && IsHashed(files, L"Dir\\a.txt"));

    if (junction) {
      list = ListFiles({tree.Path(L"Dir\\Junction")}, {}, Sha256());
      files = ByName(*list);
      Check("junction that was asked for: gone into", files.size() == 1 && IsHashed(files, L"Junction\\d.txt"));
      tree.RemoveJunction(L"Dir\\Junction");
    }

    if (file_link) {
      list = ListFiles({tree.Path(L"Dir\\Link.txt")}, {}, Sha256());
      files = ByName(*list);
      Check("link to a file that was asked for: followed", files.size() == 1 && IsHashed(files, L"Link.txt"));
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

    const auto files = ByName(*list);
    Check("spellings: two files", files.size() == 2 && IsHashed(files, L"Some Directory\\a.txt") && IsHashed(files, L"Some Directory\\b.txt"));
    Check("spellings: every line counts", Expected(files, L"Some Directory\\a.txt") == 2048 && Expected(files, L"Some Directory\\b.txt") == 2048);
    // Nothing is, neither for each way of writing where the files are nor for the files, which are through
    Check("spellings: no file or directory is left open", after < before + 16);
  }

  // Giving up, and going away, while files are found and hashed
  void TestCancel() {
    const Tree tree;
    const std::string content(4 << 20, 'x');
    for (auto i = 0; i < 40; ++i)
      tree.File(L"Dir\\File " + std::to_wstring(i) + L".bin", content);

    {
      const auto list = ListFiles({tree.Path(L"Dir")}, {}, Sha256(), [](FileList& files) { files.Cancel(); });
      size_t hashed = 0;
      size_t cancelled = 0;
      for (const auto& file : list->GetFiles()) {
        hashed += file.GetError() == ERROR_SUCCESS && file.GetHash(HashAlgorithm::Sha256).size() == 32;
        cancelled += file.GetError() == ERROR_CANCELLED && file.GetHash(HashAlgorithm::Sha256).empty();
      }
      // Besides the files there is the directory, of which not all was found
      Check("cancelled: finished", list->IsFinished() && hashed + cancelled >= list->GetFiles().size() - 1);
      Check("cancelled: before all were hashed", cancelled != 0 && hashed < 40);
    }
    {
      const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
      FileList list{{tree.Path(L"Dir")}, {}, Sha256(), engine::Session{event}};
      WaitForSingleObject(event, 60000);
      list.Process();
      list.Close();
      Check("closed: finished with what there is", list.IsFinished() && list.Process());
      for (const auto& file : list.GetFiles())
        Check("closed: each file is hashed or was given up on", file.GetError() == ERROR_SUCCESS || file.GetError() == ERROR_CANCELLED);
      CloseHandle(event);
    }
  }
} // namespace

int main() {
  TestDirectory();
  TestSeveral();
  TestSumfile();
  TestSumfileAlgorithms();
  TestSumfileNextToFile();
  TestLinks();
  TestSpellings();
  TestCancel();
  std::printf("%d checks, %d failed\n", s_checks, s_failures);
  return s_failures ? 1 : 0;
}
