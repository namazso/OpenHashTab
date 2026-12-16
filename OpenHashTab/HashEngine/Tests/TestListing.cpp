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

#include <algorithm>
#include <cstdio>
#include <set>

using namespace test;

namespace {
  using Listing = EngineTest;

  const auto k_sha256 = Algorithms({HashAlgorithm::Sha256});

  const Run::File* At(const Run& run, const nt::Path& path) {
    for (const auto& [item, file] : run.files)
      if (file.discovered.path == path)
        return &file;
    return nullptr;
  }

  bool Hashed(const Run& run, const nt::Path& path, std::string_view content) {
    const auto file = At(run, path);
    return file && file->finished && file->result.status == STATUS_SUCCESS && file->result.bytes == content.size()
           && HasDigest(file->result.digests, HashAlgorithm::Sha256, content);
  }

  TEST_F(Listing, Tree) {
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
    // Wrong casing on purpose to verify canonicalization.
    const auto item = run.Submit(scratch.Path(L"TREE"), k_sha256);
    run.Wait();
    EXPECT_TRUE(run.violations == 0 && run.failed.empty() && run.idles == 1) << "tree: as events are to be";
    EXPECT_TRUE(run.entered.size() == 1 && run.entered.front().item == item) << "tree: gone into";
    if (!run.entered.empty())
      EXPECT_EQ(run.entered.front().path.String(), scratch.Path(L"Tree").String()) << "tree: by the name that it has";
    EXPECT_EQ(run.files.size(), contents.size()) << "tree: all that is in it";
    for (const auto& [name, content] : contents)
      EXPECT_TRUE(Hashed(run, scratch.Path(name), content)) << "tree: file";
    for (const auto& [id, file] : run.files) {
      EXPECT_TRUE(file.discovered.origin == item && id != item) << "tree: found below what was submitted";
      EXPECT_EQ(file.discovered.size, file.result.bytes) << "tree: size as the directory has it";
      EXPECT_FALSE(file.discovered.attributes & FILE_ATTRIBUTE_DIRECTORY) << "tree: no directory";
    }

    Run empty;
    empty.Submit(scratch.Path(L"Tree\\Empty"), k_sha256);
    empty.Wait();
    EXPECT_TRUE(empty.entered.size() == 1 && empty.files.empty() && empty.failed.empty()) << "empty directory: gone into";
    EXPECT_TRUE(empty.idles == 1 && empty.violations == 0) << "empty directory: idle";
  }

  TEST_F(Listing, Links) {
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
    // Cycle back to Tree; traversal must not follow it.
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
      EXPECT_TRUE(run.violations == 0 && run.failed.empty()) << "links in a directory: as events are to be";
      EXPECT_EQ(run.files.size(), 2u + hard_link) << "links in a directory: not followed";
      EXPECT_TRUE(Hashed(run, scratch.Path(L"Tree\\File.bin"), file)) << "links in a directory: file";
      EXPECT_TRUE(Hashed(run, scratch.Path(L"Tree\\Sub\\Below.bin"), below)) << "links in a directory: file below";
      if (hard_link) {
        EXPECT_TRUE(Hashed(run, scratch.Path(L"Tree\\Sub\\Hard link.bin"), file)) << "another name of a file: hashed as well";
        const auto one = At(run, scratch.Path(L"Tree\\File.bin"));
        const auto other = At(run, scratch.Path(L"Tree\\Sub\\Hard link.bin"));
        EXPECT_TRUE(one && other && one->discovered.file_id == other->discovered.file_id && one->discovered.file_id != 0) << "another name of a file: the same file";
        EXPECT_EQ(engine::GetStatistics().bytes - before.bytes, file.size() + below.size()) << "another name of a file: read once";
      }
    }

    if (junction) {
      Run run;
      const auto item = run.Submit(scratch.Path(L"Tree\\Junction"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.entered.size() == 1 && run.entered.front().item == item && run.failed.empty()) << "junction that was submitted: gone into";
      if (!run.entered.empty())
        EXPECT_EQ(run.entered.front().path.String(), scratch.Path(L"Tree\\Junction").String()) << "junction that was submitted: by its own path";
      EXPECT_TRUE(run.files.size() == 1 && Hashed(run, scratch.Path(L"Tree\\Junction\\Elsewhere.bin"), elsewhere)) << "junction that was submitted: what it leads to";
    }

    if (junction) {
      // Junction and target resolve to the same file; should only be read once.
      const auto before = engine::GetStatistics();
      Run run;
      run.Submit(scratch.Path(L"Tree\\Junction"), k_sha256);
      run.Submit(scratch.Path(L"Other"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 2 && run.violations == 0) << "two ways to a file: both paths";
      EXPECT_TRUE(Hashed(run, scratch.Path(L"Tree\\Junction\\Elsewhere.bin"), elsewhere)) << "two ways to a file: through the junction";
      EXPECT_TRUE(Hashed(run, scratch.Path(L"Other\\Elsewhere.bin"), elsewhere)) << "two ways to a file: directly";
      EXPECT_EQ(engine::GetStatistics().bytes - before.bytes, elsewhere.size()) << "two ways to a file: read once";
    }

    if (file_link) {
      Run run;
      const auto item = run.Submit(scratch.Path(L"Tree\\File link.bin"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 1 && Hashed(run, scratch.Path(L"Tree\\File link.bin"), elsewhere)) << "link to a file that was submitted: followed";
      EXPECT_EQ(run.files.begin()->first, item) << "link to a file that was submitted: is what was submitted";
    }

    if (directory_link) {
      Run run;
      run.Submit(scratch.Path(L"Tree\\Directory link"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 1 && Hashed(run, scratch.Path(L"Tree\\Directory link\\Elsewhere.bin"), elsewhere)) << "link to a directory that was submitted: followed";
    }

    if (loop) {
      // Directly submitted loop junction is entered once, not recursed infinitely.
      Run run;
      run.Submit(scratch.Path(L"Tree\\Sub\\Loop"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 2u + hard_link && run.violations == 0) << "loop that was submitted: gone into once";
      EXPECT_TRUE(Hashed(run, scratch.Path(L"Tree\\Sub\\Loop\\File.bin"), file)) << "loop that was submitted: file";
      EXPECT_TRUE(Hashed(run, scratch.Path(L"Tree\\Sub\\Loop\\Sub\\Below.bin"), below)) << "loop that was submitted: file below";
    }
  }

  TEST_F(Listing, Streams) {
    // Run one at a time so submission order is preserved.
    Tune([](engine::Tuning& tuning) {
      for (auto& limits : tuning.devices)
        limits.streams = 1;
    });

    const Scratch scratch;
    std::vector<std::pair<std::wstring, std::string>> streams{
      {      L"File.bin", Content(3000,  9)},
      {L"File.bin:notes", Content(2000, 10)},
      { L"File.bin:more", Content(1000, 12)},
    };
    for (const auto& [name, content] : streams)
      scratch.MakeFile(name, content);

    // Test file first, then streams first.
    for (auto order = 0; order < 2; ++order) {
      Run run;
      for (const auto& [name, content] : streams)
        run.Submit(scratch.Path(name), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 3 && run.violations == 0 && run.failed.empty()) << "streams: each hashed separately";
      for (const auto& [name, content] : streams)
        EXPECT_TRUE(Hashed(run, scratch.Path(name), content)) << "streams: content matches";
      std::ranges::reverse(streams);
    }
  }

  TEST_F(Listing, Spellings) {
    const Scratch scratch;
    scratch.MakeDirectory(L"Some Directory");
    const auto content = Content(50000, 8);
    scratch.MakeFile(L"Some Directory\\A file with a long name.bin", content);
    const auto real = scratch.Path(L"Some Directory\\A file with a long name.bin");

    {
      Run run;
      run.Submit(scratch.Path(L"SOME DIRECTORY\\a FILE with A long NAME.bin"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 1 && Hashed(run, real, content)) << "other case: hashed";
    }

    // Skip if 8.3 short names are disabled on this volume.
    wchar_t short_path[MAX_PATH + 1];
    const auto size = GetShortPathNameW(scratch.Win32(L"Some Directory\\A file with a long name.bin").c_str(), short_path, MAX_PATH + 1);
    nt::Path by_short_names;
    if (size != 0 && size <= MAX_PATH && NT_SUCCESS(nt::Path::FromWin32(short_path, by_short_names)) && by_short_names != real) {
      Run run;
      run.Submit(by_short_names, k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 1 && Hashed(run, real, content)) << "short names: hashed";
    } else {
      std::printf("Not tested: short names\n");
    }

    {
      // Deduplicate multiple path spellings and directory traversal into a single read.
      const auto before = engine::GetStatistics();
      Run run;
      run.Submit(real, k_sha256);
      run.Submit(scratch.Path(L"some directory\\A FILE WITH A LONG NAME.BIN"), k_sha256);
      run.Submit(scratch.Resolved(L"Some Directory\\.\\..\\Some Directory\\A file with a long name.bin"), k_sha256);
      run.Submit(scratch.Path(L"SOME DIRECTORY"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 4 && run.violations == 0) << "several ways to write a path: each has its file";
      for (const auto& [item, file] : run.files) {
        EXPECT_EQ(file.discovered.path.String(), real.String()) << "several ways to write a path: by the names it has";
        EXPECT_STATUS_EQ(file.result.status, STATUS_SUCCESS) << "several ways to write a path: status";
        EXPECT_TRUE(HasDigest(file.result.digests, HashAlgorithm::Sha256, content)) << "several ways to write a path: digest";
        EXPECT_EQ(file.hashed, content.size()) << "several ways to write a path: all of it";
      }
      EXPECT_EQ(engine::GetStatistics().bytes - before.bytes, content.size()) << "several ways to write a path: read once";
    }

    {
      // Re-submitting after completion should reuse cached digests without re-reading.
      const auto before = engine::GetStatistics();
      Run run;
      run.Submit(real, k_sha256);
      run.Wait();
      run.Submit(scratch.Path(L"some directory"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 2 && run.violations == 0 && run.idles == 2) << "a file that is done already: each has its file";
      for (const auto& [item, file] : run.files)
        EXPECT_TRUE(file.result.status == STATUS_SUCCESS && HasDigest(file.result.digests, HashAlgorithm::Sha256, content)) << "a file that is done already: digest";
      EXPECT_EQ(engine::GetStatistics().bytes - before.bytes, content.size()) << "a file that is done already: read once";
    }
  }

  // Dedup applies only when the active/cached file covers all requested algorithms.
  TEST_F(Listing, OtherAlgorithms) {
    // Serialize streams so submissions run in order.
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
      EXPECT_TRUE(run.files.size() == 3 && run.violations == 0) << "other algorithms: each has its file";
      if (run.files.size() == 3) {
        const auto& with_both = run.files[both].result.digests;
        const auto& with_one = run.files[one].result.digests;
        const auto& with_other = run.files[other].result.digests;
        EXPECT_TRUE(HasDigest(with_both, HashAlgorithm::Md5, content) && HasDigest(with_both, HashAlgorithm::Sha256, content)) << "other algorithms: both";
        EXPECT_TRUE(HasDigest(with_one, HashAlgorithm::Md5, content) && with_one[HashAlgorithm::Sha256].empty()) << "other algorithms: one of them";
        EXPECT_TRUE(HasDigest(with_other, HashAlgorithm::Sha1, content) && with_other[HashAlgorithm::Md5].empty()) << "other algorithms: another";
      }
      EXPECT_EQ(engine::GetStatistics().bytes - before.bytes, 2 * content.size()) << "other algorithms: read once for those that are had, and once more for the other";
    }
  }

  TEST_F(Listing, Failures) {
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
      EXPECT_TRUE(run.files.empty() && run.entered.empty() && run.failed.size() == 1 && run.idles == 1) << "missing file: nothing but that";
      // Existing prefix components are still canonicalized on failure.
      EXPECT_STATUS_EQ(failed_with(run, scratch.Path(L"Tree\\Missing.bin")), STATUS_OBJECT_NAME_NOT_FOUND) << "missing file: status";
      EXPECT_TRUE(!run.failed.empty() && run.failed.front().origin == item) << "missing file: of what was submitted";
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Tree\\Missing\\Deep\\File.bin"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.empty() && run.failed.size() == 1) << "missing directory: nothing but that";
      EXPECT_STATUS_EQ(failed_with(run, scratch.Path(L"Tree\\Missing\\Deep\\File.bin")), STATUS_OBJECT_PATH_NOT_FOUND) << "missing directory: status";
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Tree\\File.bin\\Below a file"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.empty() && run.failed.size() == 1 && !NT_SUCCESS(run.failed.front().status)) << "below a file: fails";
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Tree\\Missing.bin"), k_sha256);
      run.Submit(scratch.Path(L"Tree\\File.bin"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.failed.size() == 1 && run.idles == 1) << "missing file among others: fails";
      EXPECT_TRUE(run.files.size() == 1 && Hashed(run, scratch.Path(L"Tree\\File.bin"), content)) << "missing file among others: the other is hashed";
    }

    // Hold exclusive handle so the engine hits a sharing violation.
    const auto in_use = CreateFileW(scratch.Win32(L"Tree\\In use.bin").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    EXPECT_NE(in_use, INVALID_HANDLE_VALUE) << "opening a file for nobody else";
    const auto unreadable = scratch.Deny(L"Tree\\Unreadable.bin", L"R");
    const auto locked = scratch.Deny(L"Tree\\Locked", L"RD");
    if (!unreadable || !locked)
      std::printf("Not tested: files and directories that may not be read\n");

    {
      Run run;
      const auto item = run.Submit(scratch.Path(L"Tree"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.violations == 0 && run.idles == 1) << "failures in a tree: as events are to be";
      EXPECT_EQ(run.entered.size(), 1) << "failures in a tree: gone into";
      EXPECT_TRUE(Hashed(run, scratch.Path(L"Tree\\File.bin"), content) && Hashed(run, scratch.Path(L"Tree\\Sub\\Below.bin"), content)) << "failures in a tree: the others are hashed";

      const auto used = At(run, scratch.Path(L"Tree\\In use.bin"));
      EXPECT_NE(used, nullptr) << "file in use: discovered";
      if (used) {
        EXPECT_STATUS_EQ(used->result.status, STATUS_SHARING_VIOLATION) << "file in use: status";
        EXPECT_TRUE(used->result.bytes == 0 && used->result.digests[HashAlgorithm::Sha256].empty()) << "file in use: nothing of it";
      }
      if (unreadable) {
        const auto denied = At(run, scratch.Path(L"Tree\\Unreadable.bin"));
        EXPECT_NE(denied, nullptr) << "unreadable file: discovered";
        if (denied)
          EXPECT_STATUS_EQ(denied->result.status, STATUS_ACCESS_DENIED) << "unreadable file: status";
      }
      if (locked) {
        EXPECT_STATUS_EQ(failed_with(run, scratch.Path(L"Tree\\Locked")), STATUS_ACCESS_DENIED) << "directory that may not be listed: status";
        EXPECT_TRUE(run.failed.size() == 1 && run.failed.front().origin == item) << "directory that may not be listed: of what was submitted";
        EXPECT_FALSE(At(run, scratch.Path(L"Tree\\Locked\\Hidden.bin"))) << "directory that may not be listed: nothing of it";
      }
      EXPECT_EQ(run.files.size(), 5u - locked) << "failures in a tree: all files but those of what may not be listed";
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Tree\\In use.bin"), k_sha256);
      if (locked)
        run.Submit(scratch.Path(L"Tree\\Locked"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.empty() && run.entered.empty() && run.violations == 0) << "failures of what was submitted: nothing discovered";
      EXPECT_STATUS_EQ(failed_with(run, scratch.Path(L"Tree\\In use.bin")), STATUS_SHARING_VIOLATION) << "file in use that was submitted: status";
      if (locked)
        EXPECT_STATUS_EQ(failed_with(run, scratch.Path(L"Tree\\Locked")), STATUS_ACCESS_DENIED) << "directory that may not be listed and was submitted: status";
    }
    if (locked) {
      // A file inside an unlistable directory can still be opened directly by path.
      Run run;
      run.Submit(scratch.Path(L"Tree\\Locked\\Hidden.bin"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.failed.empty() && Hashed(run, scratch.Path(L"Tree\\Locked\\Hidden.bin"), content)) << "file of a directory that may not be listed: hashed";
    }

    CloseHandle(in_use);
    scratch.Allow(L"Tree\\Unreadable.bin");
    scratch.Allow(L"Tree\\Locked");
  }

  TEST_F(Listing, Many) {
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
    EXPECT_TRUE(run.violations == 0 && run.failed.empty() && run.idles == 1) << "many: as events are to be";
    EXPECT_EQ(run.files.size(), names.size()) << "many: all of them";
    auto hashed = true;
    for (const auto& [item, file] : run.files) {
      const auto& path = file.discovered.path.String();
      // Each file's content equals its relative path.
      const auto name = path.substr(scratch.Path().String().size() + 1);
      hashed = hashed && names.contains(path) && file.result.status == STATUS_SUCCESS
               && HasDigest(file.result.digests, HashAlgorithm::Sha256, std::string(name.begin(), name.end()));
    }
    EXPECT_TRUE(hashed) << "many: each hashed";
    // Bound open handles: held directories + active traversal stack + active files.
    EXPECT_LE(most, handles + k_window + 16) << "many: few are open at once";
  }

  TEST_F(Listing, LongPaths) {
    const Scratch scratch;
    // Exceed MAX_PATH to verify long-path NT handling.
    std::wstring deep = L"Top";
    scratch.MakeDirectory(deep);
    for (auto i = 0; i < 20; ++i) {
      deep += L"\\A directory with quite a long name, number " + std::to_wstring(i);
      scratch.MakeDirectory(deep);
    }
    const auto content = Content(10000, 10);
    scratch.MakeFile(deep + L"\\File.bin", content);
    const auto path = scratch.Path(deep + L"\\File.bin");
    EXPECT_GT(path.String().size(), 800) << "the path is long";

    {
      Run run;
      run.Submit(scratch.Path(L"Top"), k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 1 && run.failed.empty() && Hashed(run, path, content)) << "long path below a directory: hashed";
    }
    {
      Run run;
      run.Submit(path, k_sha256);
      run.Wait();
      EXPECT_TRUE(run.files.size() == 1 && run.failed.empty() && Hashed(run, path, content)) << "long path that was submitted: hashed";
    }
  }
} // namespace
