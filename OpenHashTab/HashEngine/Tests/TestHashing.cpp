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
#include <memory>

using namespace test;

namespace {
  using Hashing = EngineTest;

  HashAlgorithm::Selection All() {
    HashAlgorithm::Selection algorithms;
    algorithms.fill(true);
    return algorithms;
  }

  const Run::File* Only(const Run& run) {
    EXPECT_EQ(run.files.size(), 1) << "one file";
    EXPECT_EQ(run.violations, 0) << "as events are to be";
    EXPECT_TRUE(run.failed.empty()) << "nothing failed";
    if (run.files.size() != 1)
      return nullptr;
    const auto& file = run.files.begin()->second;
    EXPECT_TRUE(file.finished) << "finished";
    return &file;
  }

  TEST_F(Hashing, OneFile) {
    const Scratch scratch;
    const auto content = Content(3000, 1);
    scratch.MakeFile(L"File.bin", content);

    Run run;
    const auto item = run.Submit(scratch.Path(L"File.bin"), Algorithms({HashAlgorithm::Crc32, HashAlgorithm::Md5, HashAlgorithm::Sha256}));
    EXPECT_NE(item, 0) << "something was submitted";
    run.Wait();
    EXPECT_EQ(run.idles, 1) << "idle once";
    EXPECT_TRUE(run.entered.empty()) << "no directory";

    const auto file = Only(run);
    if (!file)
      return;
    EXPECT_TRUE(file->discovered.item == item && file->discovered.origin == item) << "it is what was submitted";
    EXPECT_EQ(file->discovered.path.String(), scratch.Path(L"File.bin").String()) << "path";
    EXPECT_EQ(file->discovered.size, content.size()) << "size";
    EXPECT_EQ(file->discovered.attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ARCHIVE), FILE_ATTRIBUTE_ARCHIVE) << "attributes";

    WIN32_FILE_ATTRIBUTE_DATA data{};
    GetFileAttributesExW(scratch.Win32(L"File.bin").c_str(), GetFileExInfoStandard, &data);
    const auto created = static_cast<int64_t>(data.ftCreationTime.dwHighDateTime) << 32 | data.ftCreationTime.dwLowDateTime;
    EXPECT_TRUE(file->discovered.creation_time == created && created != 0) << "time it was created";

    EXPECT_STATUS_EQ(file->result.status, STATUS_SUCCESS) << "status";
    EXPECT_EQ(file->result.bytes, content.size()) << "all of it is hashed";
    EXPECT_TRUE(HasDigest(file->result.digests, HashAlgorithm::Crc32, content)) << "CRC32";
    EXPECT_TRUE(HasDigest(file->result.digests, HashAlgorithm::Md5, content)) << "MD5";
    EXPECT_TRUE(HasDigest(file->result.digests, HashAlgorithm::Sha256, content)) << "SHA-256";
    EXPECT_TRUE(file->result.digests[HashAlgorithm::Sha1].empty()) << "nothing of what was not asked for";
    EXPECT_TRUE(file->result.digests[HashAlgorithm::k_count].empty()) << "nothing of what there is not";
    EXPECT_FALSE(file->result.content) << "no content";
  }

  TEST_F(Hashing, Sizes) {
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
    EXPECT_TRUE(run.violations == 0 && run.failed.empty()) << "sizes: as events are to be";
    EXPECT_EQ(run.files.size(), std::size(sizes)) << "sizes: all files";

    for (const auto& [name, content] : contents) {
      const auto file = run.Find(name);
      EXPECT_NE(file, nullptr) << "sizes: discovered";
      if (!file)
        continue;
      EXPECT_STATUS_EQ(file->result.status, STATUS_SUCCESS) << "sizes: status";
      EXPECT_EQ(file->result.bytes, content.size()) << "sizes: all of it is hashed";
      for (const auto& algorithm : HashAlgorithm::All())
        EXPECT_TRUE(HasDigest(file->result.digests, algorithm.id, content)) << algorithm.name;
    }
  }

  TEST_F(Hashing, Content) {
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
        EXPECT_TRUE(same(file->result, little)) << "content: of a file that is small enough";
        EXPECT_TRUE(HasDigest(file->result.digests, HashAlgorithm::Sha1, little)) << "content: and its digest";
      }
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Small.bin"), {}, little.size());
      run.Wait();
      if (const auto file = Only(run)) {
        EXPECT_TRUE(same(file->result, little)) << "content: of a file that is as big as may be";
        EXPECT_EQ(file->result.bytes, little.size()) << "content: read without anything to hash";
        EXPECT_TRUE(file->result.digests[HashAlgorithm::Sha1].empty()) << "content: no digests";
      }
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Large.bin"), Algorithms({HashAlgorithm::Sha1}), 8192);
      run.Wait();
      if (const auto file = Only(run)) {
        EXPECT_FALSE(file->result.content) << "content: not of a file that is larger";
        EXPECT_TRUE(HasDigest(file->result.digests, HashAlgorithm::Sha1, big)) << "content: which is still hashed";
      }
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Large.bin"), {}, 8192);
      run.Wait();
      if (const auto file = Only(run)) {
        EXPECT_TRUE(!file->result.content && file->result.bytes == 0) << "content: a file that is larger is not read for it";
        EXPECT_STATUS_EQ(file->result.status, STATUS_SUCCESS) << "content: which is no failure";
      }
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Empty.bin"), {}, 8192);
      run.Wait();
      if (const auto file = Only(run))
        EXPECT_TRUE(file->result.content && file->result.content->empty()) << "content: of an empty file";
    }
    {
      Run run;
      run.Submit(scratch.Path(L"Dir"), Algorithms({HashAlgorithm::Sha1}), 8192);
      run.Wait();
      if (const auto file = Only(run)) {
        EXPECT_FALSE(file->result.content) << "content: not of the files of a directory";
        EXPECT_TRUE(HasDigest(file->result.digests, HashAlgorithm::Sha1, little)) << "content: which are hashed";
      }
    }
  }

  TEST_F(Hashing, NoMemoryForContent) {
    const Scratch scratch;
    // Unique size so only the content buffer fails to allocate.
    const auto content = Content(1500001, 13);
    scratch.MakeFile(L"File.bin", content);
    scratch.MakeFile(L"Other.bin", "other");

    {
      const NoMemoryFor no_memory{content.size()};
      Run run;
      const auto item = run.Submit(scratch.Path(L"File.bin"), {}, content.size());
      const auto other = run.Submit(scratch.Path(L"Other.bin"), Algorithms({HashAlgorithm::Sha1}));
      run.Wait(20000);
      EXPECT_EQ(no_memory.Count(), 1) << "content buffer allocation should fail once";
      EXPECT_TRUE(run.failed.size() == 1 && run.failed.front().origin == item && !run.files.contains(item)) << "content-only file should fail";
      if (!run.failed.empty())
        EXPECT_STATUS_EQ(run.failed.front().status, STATUS_NO_MEMORY) << "failure should report STATUS_NO_MEMORY";
      EXPECT_TRUE(run.files.contains(other) && HasDigest(run.files[other].result.digests, HashAlgorithm::Sha1, "other")) << "other file should still be hashed";
      EXPECT_TRUE(run.idles == 1 && run.violations == 0) << "session should reach idle cleanly";
    }
    {
      const NoMemoryFor no_memory{content.size()};
      Run run;
      run.Submit(scratch.Path(L"File.bin"), Algorithms({HashAlgorithm::Sha1}), content.size());
      run.Wait();
      EXPECT_EQ(no_memory.Count(), 1) << "content buffer allocation should fail once";
      if (const auto file = Only(run)) {
        EXPECT_FALSE(file->result.content) << "content should be omitted on OOM";
        EXPECT_TRUE(HasDigest(file->result.digests, HashAlgorithm::Sha1, content)) << "file should still be hashed on content OOM";
      }
    }
  }

  TEST_F(Hashing, NothingAskedFor) {
    const Scratch scratch;
    scratch.MakeFile(L"File.bin", "content");
    scratch.MakeDirectory(L"Dir");
    scratch.MakeFile(L"Dir\\Below.bin", "content");

    const auto before = engine::GetStatistics();
    Run run;
    run.Submit(scratch.Path(L"File.bin"), {});
    run.Submit(scratch.Path(L"Dir"), {});
    run.Wait();
    EXPECT_TRUE(run.violations == 0 && run.failed.empty() && run.idles == 1) << "nothing asked for: as events are to be";
    EXPECT_TRUE(run.files.size() == 2 && run.Find(L"File.bin") && run.Find(L"Dir\\Below.bin")) << "nothing asked for: both are discovered";
    for (const auto& [item, file] : run.files) {
      EXPECT_STATUS_EQ(file.result.status, STATUS_SUCCESS) << "nothing asked for: finished";
      EXPECT_TRUE(file.result.bytes == 0 && file.result.digests[HashAlgorithm::Md5].empty()) << "nothing asked for: nothing hashed";
    }
    EXPECT_EQ(engine::GetStatistics().reads, before.reads) << "nothing asked for: nothing read";
  }

  // Verifies a file resized between discovery and open is hashed with its new size.
  TEST_F(Hashing, ChangedSize) {
    Tune([](engine::Tuning& tuning) {
      tuning.block_size = 4096;
      tuning.read_ahead = 1;
      // Serialize streams so file B isn't opened before file A starts hashing.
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
    EXPECT_TRUE(file != nullptr && run.violations == 0) << "changed size: discovered";
    if (!file)
      return;
    EXPECT_EQ(file->discovered.size, 1000) << "changed size: discovered with the size it had";
    EXPECT_EQ(file->result.bytes, grown.size()) << "changed size: hashed with the size it has";
    EXPECT_TRUE(HasDigest(file->result.digests, HashAlgorithm::Sha256, grown)) << "changed size: hashed as it is";
  }

  TEST_F(Hashing, LockedRange) {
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
    EXPECT_NE(LockFileEx(locker, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 10, 0, &range), 0) << "locking a range";

    {
      Run run;
      run.Submit(scratch.Path(L"Locked.bin"), Algorithms({HashAlgorithm::Md5, HashAlgorithm::Sha256}));
      run.Wait();
      if (const auto file = Only(run)) {
        EXPECT_STATUS_EQ(file->result.status, STATUS_FILE_LOCK_CONFLICT) << "locked range: the file fails with what the read failed with";
        EXPECT_TRUE(file->result.digests[HashAlgorithm::Md5].empty()) << "locked range: no digests";
        EXPECT_TRUE(file->result.bytes <= 5 * k_block && file->result.bytes % k_block == 0) << "locked range: hashed up to before it at most";
      }
    }
    CloseHandle(locker);
  }

  bool IsKnownAsDirectory(const nt::Path& path) {
    UNICODE_STRING name;
    RtlInitUnicodeString(&name, path.String().c_str());
    OBJECT_ATTRIBUTES attributes{sizeof(attributes), nullptr, &name, OBJ_CASE_INSENSITIVE, nullptr, nullptr};
    IO_STATUS_BLOCK io_status;
    nt::Handle opened;
    FILE_STANDARD_INFORMATION standard{};
    return NT_SUCCESS(NtOpenFile(std::out_ptr(opened), FILE_READ_ATTRIBUTES, &attributes, &io_status, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0))
           && NT_SUCCESS(NtQueryInformationFile(opened.get(), &io_status, &standard, sizeof(standard), FileStandardInformation))
           && standard.Directory;
  }

  // Named pipe directory queries complete synchronously, exercising the non-IOCP completion path.
  TEST_F(Hashing, Immediate) {
    nt::Path pipes;
    EXPECT_STATUS_EQ(nt::Path::FromWin32(L"\\\\.\\pipe\\", pipes), STATUS_SUCCESS) << "the path of the pipes";
    // On Windows 7, \\.\pipe\ is not reported as a directory.
    if (!IsKnownAsDirectory(pipes)) {
      std::printf("Skipping synchronous directory query test (not supported on this OS)\n");
      return;
    }

    const auto before = engine::GetStatistics();
    Run run;
    run.Submit(pipes, {});
    run.Wait();
    const auto after = engine::GetStatistics();

    EXPECT_TRUE(run.violations == 0 && run.idles == 1) << "immediate: as events are to be";
    EXPECT_TRUE(run.entered.size() == 1 && run.entered.front().path == pipes) << "immediate: gone into";
    EXPECT_FALSE(run.files.empty()) << "immediate: there are pipes";
    EXPECT_EQ(run.Count(STATUS_SUCCESS), run.files.size()) << "immediate: of which nothing is asked";
    EXPECT_GT(after.queries, before.queries) << "immediate: by queries";
    EXPECT_EQ(after.immediate - before.immediate, after.queries - before.queries) << "immediate: none of which the port told of";
    EXPECT_EQ(after.opens - before.opens, 1) << "immediate: and nothing was opened but the directory and what it is on";
  }
} // namespace
