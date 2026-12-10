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

using namespace test;

namespace {
  HashAlgorithm::Selection All() {
    HashAlgorithm::Selection algorithms;
    algorithms.fill(true);
    return algorithms;
  }

  // The only file of a run, if it is one that was hashed
  const Run::File* Only(const Run& run) {
    Check("one file", run.files.size() == 1);
    Check("as events are to be", run.violations == 0);
    Check("nothing failed", run.failed.empty());
    if (run.files.size() != 1)
      return nullptr;
    const auto& file = run.files.begin()->second;
    Check("finished", file.finished);
    return &file;
  }

  void TestOneFile() {
    const Scratch scratch;
    const auto content = Content(3000, 1);
    scratch.MakeFile(L"File.bin", content);

    Run run;
    const auto item = run.Submit(scratch.Path(L"File.bin"), Algorithms({HashAlgorithm::Crc32, HashAlgorithm::Md5, HashAlgorithm::Sha256}));
    Check("something was submitted", item != 0);
    run.Wait();
    Check("idle once", run.idles == 1);
    Check("no directory", run.entered.empty());

    const auto file = Only(run);
    if (!file)
      return;
    Check("it is what was submitted", file->discovered.item == item && file->discovered.origin == item);
    Equal("path", file->discovered.path.String(), scratch.Path(L"File.bin").String());
    Equal("size", file->discovered.size, content.size());
    Check("attributes", (file->discovered.attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ARCHIVE)) == FILE_ATTRIBUTE_ARCHIVE);

    WIN32_FILE_ATTRIBUTE_DATA data{};
    GetFileAttributesExW(scratch.Win32(L"File.bin").c_str(), GetFileExInfoStandard, &data);
    const auto created = static_cast<int64_t>(data.ftCreationTime.dwHighDateTime) << 32 | data.ftCreationTime.dwLowDateTime;
    Check("time it was created", file->discovered.creation_time == created && created != 0);

    Equal("status", file->result.status, STATUS_SUCCESS);
    Equal("all of it is hashed", file->result.bytes, content.size());
    Check("CRC32", HasDigest(file->result.digests, HashAlgorithm::Crc32, content));
    Check("MD5", HasDigest(file->result.digests, HashAlgorithm::Md5, content));
    Check("SHA-256", HasDigest(file->result.digests, HashAlgorithm::Sha256, content));
    Check("nothing of what was not asked for", file->result.digests[HashAlgorithm::Sha1].empty());
    Check("nothing of what there is not", file->result.digests[HashAlgorithm::k_count].empty());
    Check("no content", !file->result.content);
  }

  // Files of sizes around those of the blocks they are read in, with all algorithms
  void TestSizes() {
    constexpr size_t k_block = 4096;
    Tune([](engine::Tuning& tuning) {
      tuning.block_size = k_block;
      tuning.blocks = 4;
      tuning.read_ahead = 2;
    });

    const Scratch scratch;
    const size_t sizes[] = {0, 1, k_block - 1, k_block, k_block + 1, 3 * k_block, 10 * k_block + 17, 300000};
    std::map<std::wstring, std::string> contents;
    for (const auto size : sizes) {
      const auto name = L"Size " + std::to_wstring(size) + L".bin";
      scratch.MakeFile(name, contents[name] = Content(size, static_cast<uint32_t>(size)));
    }

    Run run;
    for (const auto& [name, content] : contents)
      run.Submit(scratch.Path(name), All());
    run.Wait();
    Check("sizes: as events are to be", run.violations == 0 && run.failed.empty());
    Check("sizes: all files", run.files.size() == std::size(sizes));

    for (const auto& [name, content] : contents) {
      const auto file = run.Find(name);
      Check("sizes: discovered", file != nullptr);
      if (!file)
        continue;
      Equal("sizes: status", file->result.status, STATUS_SUCCESS);
      Equal("sizes: all of it is hashed", file->result.bytes, content.size());
      for (const auto& algorithm : HashAlgorithm::All())
        Check(algorithm.name, HasDigest(file->result.digests, algorithm.id, content));
    }
  }

  void TestContent() {
    const Scratch scratch;
    const auto little = Content(5000, 2);
    const auto big = Content(10000, 3);
    scratch.MakeFile(L"Small.bin", little);
    scratch.MakeFile(L"Large.bin", big);
    scratch.MakeFile(L"Empty.bin");
    scratch.MakeDirectory(L"Dir");
    scratch.MakeFile(L"Dir\\Below.bin", little);
    const auto same = [](const engine::FileFinished& result, const std::string& content) {
      return result.content && std::ranges::equal(*result.content, content, {}, {}, [](char c) { return static_cast<uint8_t>(c); });
    };

    {
      Run run;
      run.Submit(scratch.Path(L"Small.bin"), Algorithms({HashAlgorithm::Sha1}), 8192);
      run.Wait();
      if (const auto file = Only(run)) {
        Check("content: of a file that is small enough", same(file->result, little));
        Check("content: and its digest", HasDigest(file->result.digests, HashAlgorithm::Sha1, little));
      }
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Small.bin"), {}, little.size());
      run.Wait();
      if (const auto file = Only(run)) {
        Check("content: of a file that is as big as may be", same(file->result, little));
        Equal("content: read without anything to hash", file->result.bytes, little.size());
        Check("content: no digests", file->result.digests[HashAlgorithm::Sha1].empty());
      }
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Large.bin"), Algorithms({HashAlgorithm::Sha1}), 8192);
      run.Wait();
      if (const auto file = Only(run)) {
        Check("content: not of a file that is larger", !file->result.content);
        Check("content: which is still hashed", HasDigest(file->result.digests, HashAlgorithm::Sha1, big));
      }
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Large.bin"), {}, 8192);
      run.Wait();
      if (const auto file = Only(run)) {
        Check("content: a file that is larger is not read for it", !file->result.content && file->result.bytes == 0);
        Equal("content: which is no failure", file->result.status, STATUS_SUCCESS);
      }
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Empty.bin"), {}, 8192);
      run.Wait();
      if (const auto file = Only(run))
        Check("content: of an empty file", file->result.content && file->result.content->empty());
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Dir"), Algorithms({HashAlgorithm::Sha1}), 8192);
      run.Wait();
      if (const auto file = Only(run)) {
        Check("content: not of the files of a directory", !file->result.content);
        Check("content: which are hashed", HasDigest(file->result.digests, HashAlgorithm::Sha1, little));
      }
    }
  }

  void TestNothingAskedFor() {
    const Scratch scratch;
    scratch.MakeFile(L"File.bin", "content");
    scratch.MakeDirectory(L"Dir");
    scratch.MakeFile(L"Dir\\Below.bin", "content");

    const auto before = engine::GetStatistics();
    Run run;
    run.Submit(scratch.Path(L"File.bin"), {});
    run.Submit(scratch.Path(L"Dir"), {});
    run.Wait();
    Check("nothing asked for: as events are to be", run.violations == 0 && run.failed.empty() && run.idles == 1);
    Check("nothing asked for: both are discovered", run.files.size() == 2 && run.Find(L"File.bin") && run.Find(L"Dir\\Below.bin"));
    for (const auto& [item, file] : run.files) {
      Equal("nothing asked for: finished", file.result.status, STATUS_SUCCESS);
      Check("nothing asked for: nothing hashed", file.result.bytes == 0 && file.result.digests[HashAlgorithm::Md5].empty());
    }
    Check("nothing asked for: nothing read", engine::GetStatistics().reads == before.reads);
  }

  // A file that changes after it was found in its directory is hashed as it is when it is opened
  void TestChangedSize() {
    Tune([](engine::Tuning& tuning) {
      tuning.block_size = 4096;
      tuning.read_ahead = 1;
      // One at a time, so that the second file is not opened before the first one is read
      for (auto& limits : tuning.devices)
        limits.streams = 1;
    });

    const Scratch scratch;
    scratch.MakeDirectory(L"Dir");
    scratch.MakeFile(L"Dir\\A first.bin", Content(32 << 20, 4));
    scratch.MakeFile(L"Dir\\B grows.bin", Content(1000, 5));
    const auto grown = Content(50000, 6);

    Run run;
    auto changed = false;
    run.on_event = [&](const engine::Event& event) {
      if (!std::holds_alternative<engine::BytesHashed>(event) || std::exchange(changed, true))
        return;
      scratch.MakeFile(L"Dir\\B grows.bin", grown);
    };
    run.Submit(scratch.Path(L"Dir"), Algorithms({HashAlgorithm::Sha256}));
    run.Wait();

    const auto file = run.Find(L"B grows.bin");
    Check("changed size: discovered", file != nullptr && run.violations == 0);
    if (!file)
      return;
    Equal("changed size: discovered with the size it had", file->discovered.size, 1000);
    Equal("changed size: hashed with the size it has", file->result.bytes, grown.size());
    Check("changed size: hashed as it is", HasDigest(file->result.digests, HashAlgorithm::Sha256, grown));
  }

  // A part of a file that someone else has locked can not be read
  void TestLockedRange() {
    constexpr size_t k_block = 4096;
    Tune([](engine::Tuning& tuning) {
      tuning.block_size = k_block;
      tuning.read_ahead = 1;
    });

    const Scratch scratch;
    scratch.MakeFile(L"Locked.bin", Content(8 * k_block, 7));
    const auto locker = CreateFileW(
      scratch.Win32(L"Locked.bin").c_str(),
      GENERIC_READ | GENERIC_WRITE,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
      nullptr,
      OPEN_EXISTING,
      0,
      nullptr
    );
    OVERLAPPED range{};
    range.Offset = 5 * k_block + 100;
    Check("locking a range", LockFileEx(locker, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 10, 0, &range) != 0);

    {
      Run run;
      run.Submit(scratch.Path(L"Locked.bin"), Algorithms({HashAlgorithm::Md5, HashAlgorithm::Sha256}));
      run.Wait();
      if (const auto file = Only(run)) {
        Equal("locked range: the file fails with what the read failed with", file->result.status, STATUS_FILE_LOCK_CONFLICT);
        Check("locked range: no digests", file->result.digests[HashAlgorithm::Md5].empty());
        Check("locked range: hashed up to before it at most", file->result.bytes <= 5 * k_block && file->result.bytes % k_block == 0);
      }
    }
    CloseHandle(locker);
  }

  // The file system of the pipes answers at once, so asking it is over by the time the call returns. That is the
  // other way for an operation to end than the one that the files on a disk take here. Nothing is asked of the
  // pipes themselves, which are not opened then.
  void TestImmediate() {
    nt::Path pipes;
    Equal("the path of the pipes", nt::Path::FromWin32(L"\\\\.\\pipe\\", pipes), STATUS_SUCCESS);

    const auto before = engine::GetStatistics();
    Run run;
    run.Submit(pipes, {});
    run.Wait();
    const auto after = engine::GetStatistics();

    Check("immediate: as events are to be", run.violations == 0 && run.idles == 1);
    Check("immediate: gone into", run.entered.size() == 1 && run.entered.front().path == pipes);
    Check("immediate: there are pipes", !run.files.empty());
    Check("immediate: of which nothing is asked", run.Count(STATUS_SUCCESS) == run.files.size());
    Check("immediate: by queries", after.queries > before.queries);
    Equal("immediate: none of which the port told of", after.immediate - before.immediate, after.queries - before.queries);
    Equal("immediate: and nothing was opened but the directory and what it is on", after.opens - before.opens, 1);
  }
} // namespace

void test::TestHashing() {
  Tune();
  TestOneFile();
  TestContent();
  TestNothingAskedFor();
  TestSizes();
  TestChangedSize();
  TestLockedRange();
  TestImmediate();
  Tune();
}
