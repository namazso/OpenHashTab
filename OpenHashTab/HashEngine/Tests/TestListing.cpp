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
#include <cstdio>
#include <set>

using namespace test;

namespace {
  const auto k_sha256 = Algorithms({HashAlgorithm::Sha256});

  // The file that was discovered by exactly this path
  const Run::File* At(const Run& run, const nt::Path& path) {
    for (const auto& [item, file] : run.files)
      if (file.discovered.path == path)
        return &file;
    return nullptr;
  }

  // Whether the file at the path was hashed, and to what the content hashes to
  bool Hashed(const Run& run, const nt::Path& path, std::string_view content) {
    const auto file = At(run, path);
    return file && file->finished && file->result.status == STATUS_SUCCESS && file->result.bytes == content.size()
           && HasDigest(file->result.digests, HashAlgorithm::Sha256, content);
  }

  void TestTree() {
    const Scratch scratch;
    scratch.MakeDirectory(L"Tree");
    scratch.MakeDirectory(L"Tree\\Sub");
    scratch.MakeDirectory(L"Tree\\Sub\\Deep");
    scratch.MakeDirectory(L"Tree\\Sub\\Deep\\Nothing in here");
    scratch.MakeDirectory(L"Tree\\Empty");
    scratch.MakeDirectory(L"Next to it");
    const std::map<std::wstring, std::string> contents{
      {L"Tree\\a.bin", Content(100, 1)},
      {L"Tree\\b.bin", Content(5000, 2)},
      {L"Tree\\Sub\\c.bin", {}},
      {L"Tree\\Sub\\Deep\\d.bin", Content(2500000, 3)},
      {L"Tree\\Sub\\Deep\\e.bin.txt", Content(70000, 4)},
    };
    for (const auto& [name, content] : contents)
      scratch.MakeFile(name, content);
    scratch.MakeFile(L"Next to it\\Not asked for.bin", "x");

    Run run;
    // Not by the name that it has
    const auto item = run.Submit(scratch.Path(L"TREE"), k_sha256);
    run.Wait();
    Check("tree: as events are to be", run.violations == 0 && run.failed.empty() && run.idles == 1);
    Check("tree: gone into", run.entered.size() == 1 && run.entered.front().item == item);
    if (!run.entered.empty())
      Equal("tree: by the name that it has", run.entered.front().path.String(), scratch.Path(L"Tree").String());
    Check("tree: all that is in it", run.files.size() == contents.size());
    for (const auto& [name, content] : contents)
      Check("tree: file", Hashed(run, scratch.Path(name), content));
    for (const auto& [id, file] : run.files) {
      Check("tree: found below what was submitted", file.discovered.origin == item && id != item);
      Check("tree: size as the directory has it", file.discovered.size == file.result.bytes);
      Check("tree: no directory", !(file.discovered.attributes & FILE_ATTRIBUTE_DIRECTORY));
    }

    // A directory with nothing in it
    Run empty;
    empty.Submit(scratch.Path(L"Tree\\Empty"), k_sha256);
    empty.Wait();
    Check("empty directory: gone into", empty.entered.size() == 1 && empty.files.empty() && empty.failed.empty());
    Check("empty directory: idle", empty.idles == 1 && empty.violations == 0);
  }

  void TestLinks() {
    const Scratch scratch;
    scratch.MakeDirectory(L"Tree");
    scratch.MakeDirectory(L"Tree\\Sub");
    scratch.MakeDirectory(L"Other");
    const auto file = Content(300000, 5);
    const auto below = Content(1000, 6);
    const auto elsewhere = Content(200000, 7);
    scratch.MakeFile(L"Tree\\File.bin", file);
    scratch.MakeFile(L"Tree\\Sub\\Below.bin", below);
    scratch.MakeFile(L"Other\\Elsewhere.bin", elsewhere);

    const auto junction = scratch.MakeLink(L"Tree\\Junction", L"Other", L"/J");
    // Back to where it is in, which going into would never end
    const auto loop = scratch.MakeLink(L"Tree\\Sub\\Loop", L"Tree", L"/J");
    const auto directory_link = scratch.MakeLink(L"Tree\\Directory link", L"Other", L"/D");
    const auto file_link = scratch.MakeLink(L"Tree\\File link.bin", L"Other\\Elsewhere.bin", L"");
    const auto hard_link = scratch.MakeLink(L"Tree\\Sub\\Hard link.bin", L"Tree\\File.bin", L"/H");
    if (!junction || !loop || !directory_link || !file_link || !hard_link)
      std::printf(
        "Not tested: %s%s%s%s\n",
        junction && loop ? "" : "junctions ",
        directory_link ? "" : "links to directories ",
        file_link ? "" : "links to files ",
        hard_link ? "" : "hard links"
      );

    {
      const auto before = engine::GetStatistics();
      Run run;
      run.Submit(scratch.Path(L"Tree"), k_sha256);
      run.Wait();
      Check("links in a directory: as events are to be", run.violations == 0 && run.failed.empty());
      Check("links in a directory: not followed", run.files.size() == 2u + hard_link);
      Check("links in a directory: file", Hashed(run, scratch.Path(L"Tree\\File.bin"), file));
      Check("links in a directory: file below", Hashed(run, scratch.Path(L"Tree\\Sub\\Below.bin"), below));
      if (hard_link) {
        Check("another name of a file: hashed as well", Hashed(run, scratch.Path(L"Tree\\Sub\\Hard link.bin"), file));
        const auto one = At(run, scratch.Path(L"Tree\\File.bin"));
        const auto other = At(run, scratch.Path(L"Tree\\Sub\\Hard link.bin"));
        Check("another name of a file: the same file", one && other && one->discovered.file_id == other->discovered.file_id && one->discovered.file_id != 0);
        Equal("another name of a file: read once", engine::GetStatistics().bytes - before.bytes, file.size() + below.size());
      }
    }

    if (junction) {
      Run run;
      const auto item = run.Submit(scratch.Path(L"Tree\\Junction"), k_sha256);
      run.Wait();
      Check("junction that was submitted: gone into", run.entered.size() == 1 && run.entered.front().item == item && run.failed.empty());
      if (!run.entered.empty())
        Equal("junction that was submitted: by its own path", run.entered.front().path.String(), scratch.Path(L"Tree\\Junction").String());
      Check("junction that was submitted: what it leads to", run.files.size() == 1 && Hashed(run, scratch.Path(L"Tree\\Junction\\Elsewhere.bin"), elsewhere));
    }

    if (junction) {
      // What a junction leads to and that itself are the same files, by other paths
      const auto before = engine::GetStatistics();
      Run run;
      run.Submit(scratch.Path(L"Tree\\Junction"), k_sha256);
      run.Submit(scratch.Path(L"Other"), k_sha256);
      run.Wait();
      Check("two ways to a file: both paths", run.files.size() == 2 && run.violations == 0);
      Check("two ways to a file: through the junction", Hashed(run, scratch.Path(L"Tree\\Junction\\Elsewhere.bin"), elsewhere));
      Check("two ways to a file: directly", Hashed(run, scratch.Path(L"Other\\Elsewhere.bin"), elsewhere));
      Equal("two ways to a file: read once", engine::GetStatistics().bytes - before.bytes, elsewhere.size());
    }

    if (file_link) {
      Run run;
      const auto item = run.Submit(scratch.Path(L"Tree\\File link.bin"), k_sha256);
      run.Wait();
      Check("link to a file that was submitted: followed", run.files.size() == 1 && Hashed(run, scratch.Path(L"Tree\\File link.bin"), elsewhere));
      Check("link to a file that was submitted: is what was submitted", run.files.begin()->first == item);
    }

    if (directory_link) {
      Run run;
      run.Submit(scratch.Path(L"Tree\\Directory link"), k_sha256);
      run.Wait();
      Check("link to a directory that was submitted: followed", run.files.size() == 1 && Hashed(run, scratch.Path(L"Tree\\Directory link\\Elsewhere.bin"), elsewhere));
    }

    if (loop) {
      // Through the loop to where it is in: links are not followed there either
      Run run;
      run.Submit(scratch.Path(L"Tree\\Sub\\Loop"), k_sha256);
      run.Wait();
      Check("loop that was submitted: gone into once", run.files.size() == 2u + hard_link && run.violations == 0);
      Check("loop that was submitted: file", Hashed(run, scratch.Path(L"Tree\\Sub\\Loop\\File.bin"), file));
      Check("loop that was submitted: file below", Hashed(run, scratch.Path(L"Tree\\Sub\\Loop\\Sub\\Below.bin"), below));
    }
  }

  // Paths are told by the names that the file system has, however they were asked for
  void TestSpellings() {
    const Scratch scratch;
    scratch.MakeDirectory(L"Some Directory");
    const auto content = Content(50000, 8);
    scratch.MakeFile(L"Some Directory\\A file with a long name.bin", content);
    const auto real = scratch.Path(L"Some Directory\\A file with a long name.bin");

    {
      Run run;
      run.Submit(scratch.Path(L"SOME DIRECTORY\\a FILE with A long NAME.bin"), k_sha256);
      run.Wait();
      Check("other case: hashed", run.files.size() == 1 && Hashed(run, real, content));
    }

    // Only where the volume makes short names
    wchar_t short_path[MAX_PATH + 1];
    const auto size = GetShortPathNameW(scratch.Win32(L"Some Directory\\A file with a long name.bin").c_str(), short_path, MAX_PATH + 1);
    nt::Path by_short_names;
    if (size != 0 && size <= MAX_PATH && NT_SUCCESS(nt::Path::FromWin32(short_path, by_short_names)) && !(by_short_names == real)) {
      Run run;
      run.Submit(by_short_names, k_sha256);
      run.Wait();
      Check("short names: hashed", run.files.size() == 1 && Hashed(run, real, content));
    } else {
      std::printf("Not tested: short names\n");
    }

    {
      // One file by three ways of writing its path, and once more as part of its directory
      const auto before = engine::GetStatistics();
      Run run;
      run.Submit(real, k_sha256);
      run.Submit(scratch.Path(L"some directory\\A FILE WITH A LONG NAME.BIN"), k_sha256);
      run.Submit(scratch.Resolved(L"Some Directory\\.\\..\\Some Directory\\A file with a long name.bin"), k_sha256);
      run.Submit(scratch.Path(L"SOME DIRECTORY"), k_sha256);
      run.Wait();
      Check("several ways to write a path: each has its file", run.files.size() == 4 && run.violations == 0);
      for (const auto& [item, file] : run.files) {
        Equal("several ways to write a path: by the names it has", file.discovered.path.String(), real.String());
        Equal("several ways to write a path: status", file.result.status, STATUS_SUCCESS);
        Check("several ways to write a path: digest", HasDigest(file.result.digests, HashAlgorithm::Sha256, content));
        Equal("several ways to write a path: all of it", file.hashed, content.size());
      }
      Equal("several ways to write a path: read once", engine::GetStatistics().bytes - before.bytes, content.size());
    }

    {
      // The digests stay for what leads to a file after it was hashed
      const auto before = engine::GetStatistics();
      Run run;
      run.Submit(real, k_sha256);
      run.Wait();
      run.Submit(scratch.Path(L"some directory"), k_sha256);
      run.Wait();
      Check("a file that is done already: each has its file", run.files.size() == 2 && run.violations == 0 && run.idles == 2);
      for (const auto& [item, file] : run.files)
        Check("a file that is done already: digest", file.result.status == STATUS_SUCCESS && HasDigest(file.result.digests, HashAlgorithm::Sha256, content));
      Equal("a file that is done already: read once", engine::GetStatistics().bytes - before.bytes, content.size());
    }
  }

  // What is asked for of a file that is read already may be less, but not more
  void TestOtherAlgorithms() {
    // One after another, so that they come in the order they are submitted in
    Tune([](engine::Tuning& tuning) {
      for (auto& limits : tuning.devices)
        limits.streams = 1;
    });

    const Scratch scratch;
    const auto content = Content(50000, 11);
    scratch.MakeFile(L"File.bin", content);
    const auto real = scratch.Path(L"File.bin");

    {
      const auto before = engine::GetStatistics();
      Run run;
      const auto both = run.Submit(real, Algorithms({HashAlgorithm::Md5, HashAlgorithm::Sha256}));
      const auto one = run.Submit(real, Algorithms({HashAlgorithm::Md5}));
      const auto other = run.Submit(real, Algorithms({HashAlgorithm::Sha1}));
      run.Wait();
      Check("other algorithms: each has its file", run.files.size() == 3 && run.violations == 0);
      if (run.files.size() == 3) {
        const auto& with_both = run.files[both].result.digests;
        const auto& with_one = run.files[one].result.digests;
        const auto& with_other = run.files[other].result.digests;
        Check("other algorithms: both", HasDigest(with_both, HashAlgorithm::Md5, content) && HasDigest(with_both, HashAlgorithm::Sha256, content));
        Check("other algorithms: one of them", HasDigest(with_one, HashAlgorithm::Md5, content) && with_one[HashAlgorithm::Sha256].empty());
        Check("other algorithms: another", HasDigest(with_other, HashAlgorithm::Sha1, content) && with_other[HashAlgorithm::Md5].empty());
      }
      Equal("other algorithms: read once for those that are had, and once more for the other", engine::GetStatistics().bytes - before.bytes, 2 * content.size());
    }
    Tune();
  }

  void TestFailures() {
    const Scratch scratch;
    scratch.MakeDirectory(L"Tree");
    scratch.MakeDirectory(L"Tree\\Locked");
    scratch.MakeDirectory(L"Tree\\Sub");
    const auto content = Content(4000, 9);
    scratch.MakeFile(L"Tree\\File.bin", content);
    scratch.MakeFile(L"Tree\\In use.bin", content);
    scratch.MakeFile(L"Tree\\Unreadable.bin", content);
    scratch.MakeFile(L"Tree\\Locked\\Hidden.bin", content);
    scratch.MakeFile(L"Tree\\Sub\\Below.bin", content);
    const auto failed_with = [](const Run& run, const nt::Path& path) {
      const auto failure = std::ranges::find(run.failed, path, &engine::PathFailed::path);
      return failure == run.failed.end() ? STATUS_SUCCESS : failure->status;
    };

    {
      Run run;
      const auto item = run.Submit(scratch.Path(L"TREE\\Missing.bin"), k_sha256);
      run.Wait();
      Check("missing file: nothing but that", run.files.empty() && run.entered.empty() && run.failed.size() == 1 && run.idles == 1);
      // The names on the way to it are those that there are
      Equal("missing file: status", failed_with(run, scratch.Path(L"Tree\\Missing.bin")), STATUS_OBJECT_NAME_NOT_FOUND);
      Check("missing file: of what was submitted", !run.failed.empty() && run.failed.front().origin == item);
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Tree\\Missing\\Deep\\File.bin"), k_sha256);
      run.Wait();
      Check("missing directory: nothing but that", run.files.empty() && run.failed.size() == 1);
      Equal("missing directory: status", failed_with(run, scratch.Path(L"Tree\\Missing\\Deep\\File.bin")), STATUS_OBJECT_PATH_NOT_FOUND);
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Tree\\File.bin\\Below a file"), k_sha256);
      run.Wait();
      Check("below a file: fails", run.files.empty() && run.failed.size() == 1 && !NT_SUCCESS(run.failed.front().status));
    }
    {
      // One of several does not keep the others from being hashed
      Run run;
      run.Submit(scratch.Path(L"Tree\\Missing.bin"), k_sha256);
      run.Submit(scratch.Path(L"Tree\\File.bin"), k_sha256);
      run.Wait();
      Check("missing file among others: fails", run.failed.size() == 1 && run.idles == 1);
      Check("missing file among others: the other is hashed", run.files.size() == 1 && Hashed(run, scratch.Path(L"Tree\\File.bin"), content));
    }

    // Someone else has the file, and does not share it
    const auto in_use = CreateFileW(scratch.Win32(L"Tree\\In use.bin").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Check("opening a file for nobody else", in_use != INVALID_HANDLE_VALUE);
    const auto unreadable = scratch.Deny(L"Tree\\Unreadable.bin", L"R");
    const auto locked = scratch.Deny(L"Tree\\Locked", L"RD");
    if (!unreadable || !locked)
      std::printf("Not tested: files and directories that may not be read\n");

    {
      Run run;
      const auto item = run.Submit(scratch.Path(L"Tree"), k_sha256);
      run.Wait();
      Check("failures in a tree: as events are to be", run.violations == 0 && run.idles == 1);
      Check("failures in a tree: gone into", run.entered.size() == 1);
      Check("failures in a tree: the others are hashed", Hashed(run, scratch.Path(L"Tree\\File.bin"), content) && Hashed(run, scratch.Path(L"Tree\\Sub\\Below.bin"), content));

      const auto used = At(run, scratch.Path(L"Tree\\In use.bin"));
      Check("file in use: discovered", used != nullptr);
      if (used) {
        Equal("file in use: status", used->result.status, STATUS_SHARING_VIOLATION);
        Check("file in use: nothing of it", used->result.bytes == 0 && used->result.digests[HashAlgorithm::Sha256].empty());
      }
      if (unreadable) {
        const auto denied = At(run, scratch.Path(L"Tree\\Unreadable.bin"));
        Check("unreadable file: discovered", denied != nullptr);
        if (denied)
          Equal("unreadable file: status", denied->result.status, STATUS_ACCESS_DENIED);
      }
      if (locked) {
        Equal("directory that may not be listed: status", failed_with(run, scratch.Path(L"Tree\\Locked")), STATUS_ACCESS_DENIED);
        Check("directory that may not be listed: of what was submitted", run.failed.size() == 1 && run.failed.front().origin == item);
        Check("directory that may not be listed: nothing of it", !At(run, scratch.Path(L"Tree\\Locked\\Hidden.bin")));
      }
      Check("failures in a tree: all files but those of what may not be listed", run.files.size() == 5u - locked);
    }
    {
      // Submitted themselves, they fail as what could not be opened
      Run run;
      run.Submit(scratch.Path(L"Tree\\In use.bin"), k_sha256);
      if (locked)
        run.Submit(scratch.Path(L"Tree\\Locked"), k_sha256);
      run.Wait();
      Check("failures of what was submitted: nothing discovered", run.files.empty() && run.entered.empty() && run.violations == 0);
      Equal("file in use that was submitted: status", failed_with(run, scratch.Path(L"Tree\\In use.bin")), STATUS_SHARING_VIOLATION);
      if (locked)
        Equal("directory that may not be listed and was submitted: status", failed_with(run, scratch.Path(L"Tree\\Locked")), STATUS_ACCESS_DENIED);
    }
    if (locked) {
      // What is in a directory that may not be listed can still be opened
      Run run;
      run.Submit(scratch.Path(L"Tree\\Locked\\Hidden.bin"), k_sha256);
      run.Wait();
      Check("file of a directory that may not be listed: hashed", run.failed.empty() && Hashed(run, scratch.Path(L"Tree\\Locked\\Hidden.bin"), content));
    }

    CloseHandle(in_use);
    scratch.Allow(L"Tree\\Unreadable.bin");
    scratch.Allow(L"Tree\\Locked");
  }

  // More files than a listing runs ahead by, in more directories than are good to have open at once
  void TestMany() {
    constexpr unsigned k_window = 16;
    Tune([](engine::Tuning& tuning) {
      tuning.discovery_window = k_window;
      tuning.open_directories = 4;
      for (auto& limits : tuning.devices)
        limits.streams = 2;
    });

    const Scratch scratch;
    scratch.MakeDirectory(L"Many");
    std::set<std::wstring> names;
    for (auto directory = 0; directory < 60; ++directory) {
      auto in = L"Many\\Directory " + std::to_wstring(directory);
      scratch.MakeDirectory(in);
      // Some of them below one another
      if (directory % 3 == 2) {
        in += L"\\Below";
        scratch.MakeDirectory(in);
      }
      for (auto file = 0; file < 20; ++file) {
        const auto name = in + L"\\A file with a name that takes some room " + std::to_wstring(file) + L".txt";
        scratch.MakeFile(name, std::string(name.begin(), name.end()));
        names.insert(scratch.Path(name).String());
      }
    }

    Run run;
    const auto handles = HandleCount();
    unsigned most = 0;
    run.on_event = [&](const engine::Event&) { most = std::max(most, HandleCount()); };
    run.Submit(scratch.Path(L"Many"), k_sha256);
    run.Wait();
    Check("many: as events are to be", run.violations == 0 && run.failed.empty() && run.idles == 1);
    Check("many: all of them", run.files.size() == names.size());
    auto hashed = true;
    for (const auto& [item, file] : run.files) {
      const auto& path = file.discovered.path.String();
      // What is in a file is how it is called
      const auto name = path.substr(scratch.Path().String().size() + 1);
      hashed = hashed && names.contains(path) && file.result.status == STATUS_SUCCESS
               && HasDigest(file.result.digests, HashAlgorithm::Sha256, std::string(name.begin(), name.end()));
    }
    Check("many: each hashed", hashed);
    // The directories that files wait in, those on the way down to where the listing is, and the files that are read
    Check("many: few are open at once", most <= handles + k_window + 16);
  }

  void TestLongPaths() {
    const Scratch scratch;
    // Far more than MAX_PATH, which is where Win32 stops for a process that did not ask for more
    std::wstring deep = L"Top";
    scratch.MakeDirectory(deep);
    for (auto i = 0; i < 20; ++i) {
      deep += L"\\A directory with quite a long name, number " + std::to_wstring(i);
      scratch.MakeDirectory(deep);
    }
    const auto content = Content(10000, 10);
    scratch.MakeFile(deep + L"\\File.bin", content);
    const auto path = scratch.Path(deep + L"\\File.bin");
    Check("the path is long", path.String().size() > 800);

    {
      Run run;
      run.Submit(scratch.Path(L"Top"), k_sha256);
      run.Wait();
      Check("long path below a directory: hashed", run.files.size() == 1 && run.failed.empty() && Hashed(run, path, content));
    }
    {
      Run run;
      run.Submit(path, k_sha256);
      run.Wait();
      Check("long path that was submitted: hashed", run.files.size() == 1 && run.failed.empty() && Hashed(run, path, content));
    }
  }
} // namespace

void test::TestListing() {
  Tune();
  TestTree();
  TestLinks();
  TestSpellings();
  TestOtherAlgorithms();
  TestFailures();
  TestMany();
  Tune();
  TestLongPaths();
}
