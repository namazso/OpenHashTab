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

#include <memory>
#include <thread>

using namespace test;

namespace {
  using Workers = EngineTest;

  const auto k_algorithms = Algorithms({HashAlgorithm::Md5, HashAlgorithm::Sha256});

  // Holds a level-1 oplock so any concurrent open blocks until Release() breaks it.
  class Held {
    HANDLE _file;
    OVERLAPPED _overlapped{};
    bool _held{};

  public:
    explicit Held(const std::wstring& win32)
        : _file(CreateFileW(win32.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr)) {
      _overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      if (_file != INVALID_HANDLE_VALUE)
        _held = !DeviceIoControl(_file, FSCTL_REQUEST_OPLOCK_LEVEL_1, nullptr, 0, nullptr, 0, nullptr, &_overlapped) && GetLastError() == ERROR_IO_PENDING;
    }

    ~Held() {
      Release();
      CloseHandle(_overlapped.hEvent);
    }

    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;

    [[nodiscard]] bool IsHeld() const { return _held; }

    // Signals when another open triggers an oplock break.
    [[nodiscard]] bool WaitForOpen(DWORD timeout) const { return WaitForSingleObject(_overlapped.hEvent, timeout) == WAIT_OBJECT_0; }

    void Release() {
      if (_file != INVALID_HANDLE_VALUE)
        CloseHandle(_file);
      _file = INVALID_HANDLE_VALUE;
    }
  };

  uint64_t ProcessorTime() {
    FILETIME creation;
    FILETIME exit;
    FILETIME kernel;
    FILETIME user;
    GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user);
    const auto ticks = [](const FILETIME& time) { return static_cast<uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime; };
    return (ticks(kernel) + ticks(user)) / 10000;
  }

  // Spare workers should keep unrelated work moving while opens block.
  void TestBlockedOpen(unsigned concurrency, unsigned blocked) {
    Tune([&](engine::Tuning& tuning) {
      tuning.concurrency = concurrency;
      tuning.spare_threads = blocked;
      for (auto& limits : tuning.devices)
        limits.streams = blocked + 2;
    });

    const Scratch scratch;
    const auto content = Content(300000, 40);
    std::vector<std::unique_ptr<Held>> held;
    for (unsigned i = 0; i < blocked; ++i) {
      const auto name = L"Held " + std::to_wstring(i) + L".bin";
      scratch.MakeFile(name, content);
      held.push_back(std::make_unique<Held>(scratch.Win32(name)));
      if (!held.back()->IsHeld())
        GTEST_SKIP() << "opens that wait";
    }
    scratch.MakeDirectory(L"Free");
    for (auto i = 0; i < 8; ++i)
      scratch.MakeFile(L"Free\\File " + std::to_wstring(i) + L".bin", content);

    EXPECT_TRUE(WaitForEngineToEnd()) << "blocked open: the engine before this ends";
    const auto threads = ThreadCount();
    {
      Run run;
      for (unsigned i = 0; i < blocked; ++i) {
        run.Submit(scratch.Path(L"Held " + std::to_wstring(i) + L".bin"), k_algorithms);
        EXPECT_TRUE(held[i]->WaitForOpen(30000)) << "blocked open: a worker gets to it";
      }

      Run other;
      other.Submit(scratch.Path(L"Free"), k_algorithms);
      const auto through = Eventually([&] { return other.Pump(); }, 20000);
      EXPECT_TRUE(through) << "blocked open: what is elsewhere gets through meanwhile";
      EXPECT_TRUE(other.files.size() == 8 && other.Count(STATUS_SUCCESS) == 8 && other.violations == 0) << "blocked open: all of it";
      EXPECT_TRUE(!run.Pump() && run.files.empty()) << "blocked open: which still waits";
      EXPECT_LE(ThreadCount(), threads + concurrency + blocked) << "blocked open: with no more threads than there are to be";

      // Verify workers don't busy-spin while only blocked opens remain.
      Sleep(100);
      const auto before = ProcessorTime();
      Sleep(500);
      EXPECT_LT(ProcessorTime() - before, 250) << "blocked open: nothing runs while it waits";

      for (const auto& one : held)
        one->Release();
      run.Wait();
      EXPECT_TRUE(run.files.size() == blocked && run.Count(STATUS_SUCCESS) == blocked && run.violations == 0) << "blocked open: goes on once it is let";
      for (const auto& [item, file] : run.files)
        EXPECT_TRUE(HasDigest(file.result.digests, HashAlgorithm::Sha256, content)) << "blocked open: hashed";
    }
    EXPECT_TRUE(WaitForEngineToEnd()) << "blocked open: the engine ends";
  }

  TEST_F(Workers, OneBlockedOpen) {
    TestBlockedOpen(1, 1);
  }

  TEST_F(Workers, MoreBlockedOpensThanRunAtOnce) {
    TestBlockedOpen(2, 3);
  }

  // A spare must pick up work queued before the sole worker blocks on an open.
  TEST_F(Workers, BlockedOpenWithWorkQueued) {
    constexpr size_t k_busy_size = 16 << 20;
    Tune([&](engine::Tuning& tuning) {
      tuning.concurrency = 1;
      tuning.spare_threads = 1;
      // Fit the busy file in one inline block so all hashes run in a single step.
      tuning.block_size = k_busy_size;
      tuning.inline_size = k_busy_size;
      for (auto& limits : tuning.devices)
        limits.streams = 3;
    });

    const Scratch scratch;
    const auto content = Content(1000, 43);
    scratch.MakeFile(L"Busy.bin", Content(k_busy_size, 44));
    scratch.MakeFile(L"Held.bin", content);
    scratch.MakeFile(L"Free.bin", content);
    Held held{scratch.Win32(L"Held.bin")};
    if (!held.IsHeld())
      GTEST_SKIP() << "oplock unavailable";

    HashAlgorithm::Selection all;
    all.fill(true);
    const auto before = engine::GetStatistics();
    Run busy;
    Run blocked;
    Run other;
    busy.Submit(scratch.Path(L"Busy.bin"), all);
    // Wait for the read to finish so the worker is busy hashing while we queue the rest.
    EXPECT_TRUE(Eventually([&] { return engine::GetStatistics().bytes - before.bytes >= k_busy_size; })) << "busy file read did not finish";
    Sleep(100);
    blocked.Submit(scratch.Path(L"Held.bin"), k_algorithms);
    other.Submit(scratch.Path(L"Free.bin"), k_algorithms);

    EXPECT_TRUE(held.WaitForOpen(60000)) << "worker did not reach blocked open";
    EXPECT_TRUE(Eventually([&] { return other.Pump(); }, 20000)) << "spare did not finish unrelated file while open was blocked";
    EXPECT_TRUE(other.Count(STATUS_SUCCESS) == 1 && other.violations == 0) << "unrelated file failed or had event violations";
    EXPECT_TRUE(!blocked.Pump() && blocked.files.empty()) << "blocked file should still be waiting";

    held.Release();
    blocked.Wait();
    busy.Wait();
    EXPECT_TRUE(blocked.Count(STATUS_SUCCESS) == 1 && busy.Count(STATUS_SUCCESS) == 1) << "remaining files did not succeed after oplock release";
    EXPECT_EQ(blocked.violations + busy.violations, 0) << "unexpected event violations";
  }

  // Cancel/Close must not block on a stuck open; cancellation reports once the open returns.
  TEST_F(Workers, GivenUpWhileOpening) {
    Tune([](engine::Tuning& tuning) {
      tuning.concurrency = 1;
      tuning.spare_threads = 1;
    });

    const Scratch scratch;
    scratch.MakeFile(L"Held.bin", Content(1000, 41));
    for (const auto close : {false, true}) {
      EXPECT_TRUE(WaitForEngineToEnd()) << "given up while opening: the engine before this ends";
      const auto threads = ThreadCount();
      const auto handles = HandleCount();
      {
        Held held{scratch.Win32(L"Held.bin")};
        if (!held.IsHeld())
          GTEST_SKIP() << "opens that wait";

        Run run;
        const auto item = run.Submit(scratch.Path(L"Held.bin"), k_algorithms);
        EXPECT_TRUE(held.WaitForOpen(30000)) << "given up while opening: a worker gets to it";

        const auto start = GetTickCount64();
        if (close)
          run.session.Close();
        else
          run.session.Cancel(item);
        EXPECT_LT(GetTickCount64() - start, 1000) << "given up while opening: without waiting";

        Sleep(100);
        EXPECT_GT(ThreadCount(), threads) << "given up while opening: the worker is still in the open";
        if (!close)
          EXPECT_TRUE(!run.Pump() && run.failed.empty()) << "given up while opening: nothing is told before the open is over";

        held.Release();
        if (!close) {
          run.Wait();
          EXPECT_TRUE(run.failed.size() == 1 && run.failed.front().status == STATUS_CANCELLED) << "given up while opening: told once it is over";
          EXPECT_TRUE(run.files.empty() && run.idles == 1 && run.violations == 0) << "given up while opening: and no more";
        }
      }
      EXPECT_TRUE(WaitForEngineToEnd()) << "given up while opening: the engine ends";
      EXPECT_TRUE(Eventually([&] { return HandleCount() <= handles; })) << "given up while opening: nothing open";
    }
  }

  // Failed worker spawns fail queued work with STATUS_NO_MEMORY and recover once spawns succeed.
  TEST_F(Workers, NoThread) {
    const Scratch scratch;
    const auto content = Content(50000, 42);
    scratch.MakeFile(L"File.bin", content);
    const auto hashed = [&](const Run& run, engine::ItemId item) {
      const auto file = run.files.find(item);
      return file != run.files.end() && file->second.result.status == STATUS_SUCCESS && HasDigest(file->second.result.digests, HashAlgorithm::Md5, content);
    };

    // Test failing on the 1st spawn (cold hints) and 2nd spawn (warm hints after worker exit).
    for (const uint32_t failing : {0b01u, 0b10u}) {
      Tune([&](engine::Tuning& tuning) {
        tuning.concurrency = 1;
        tuning.spare_threads = 0;
        tuning.failing_threads = failing;
      });
      const auto threads = ThreadCount();
      const auto handles = HandleCount();
      {
        Run run;
        if (failing == 0b10u) {
          const auto before = run.Submit(scratch.Path(L"File.bin"), k_algorithms);
          run.Wait();
          EXPECT_TRUE(hashed(run, before)) << "no thread: hashed while there was one";
          EXPECT_TRUE(Eventually([&] { return ThreadCount() <= threads; })) << "no thread: which left";
        }

        const auto failed = run.Submit(scratch.Path(L"File.bin"), k_algorithms);
        run.Wait();
        EXPECT_TRUE(run.failed.size() == 1 && run.failed.front().origin == failed && run.failed.front().status == STATUS_NO_MEMORY) << "no thread: told so";
        EXPECT_TRUE(!run.files.contains(failed) && run.violations == 0) << "no thread: nothing came of it";

        const auto after = run.Submit(scratch.Path(L"File.bin"), k_algorithms);
        run.Wait();
        EXPECT_TRUE(hashed(run, after) && run.failed.size() == 1) << "no thread: hashed once there is one";
      }
      EXPECT_TRUE(WaitForEngineToEnd()) << "no thread: the engine ends";
      EXPECT_TRUE(Eventually([&] { return HandleCount() <= handles; })) << "no thread: nothing open";
    }

    // Repeated spawn failures must each fail cleanly without stranding hint waiters.
    Tune([](engine::Tuning& tuning) {
      tuning.concurrency = 1;
      tuning.spare_threads = 0;
      tuning.failing_threads = UINT32_MAX;
    });
    {
      Run run;
      for (size_t i = 1; i <= 5; ++i) {
        run.Submit(scratch.Path(L"File.bin"), k_algorithms);
        run.Wait();
        EXPECT_TRUE(run.failed.size() == i && run.failed.back().status == STATUS_NO_MEMORY && run.files.empty()) << "no thread for long: told so each time";
      }
    }
    EXPECT_TRUE(WaitForEngineToEnd()) << "no thread for long: the engine ends";

    // Intermittent spawn failures under concurrent submitters.
    Tune([](engine::Tuning& tuning) {
      tuning.concurrency = 1;
      tuning.spare_threads = 0;
      tuning.failing_threads = 0x55555555;
    });
    std::vector<std::thread> submitters;
    for (auto i = 0; i < 4; ++i)
      submitters.emplace_back([&] {
        for (auto round = 0; round < 12; ++round) {
          Run run;
          const auto item = run.Submit(scratch.Path(L"File.bin"), k_algorithms);
          if (!run.Wait())
            return;
          const auto failed = run.failed.size() == 1 && run.failed.front().status == STATUS_NO_MEMORY && run.files.empty();
          EXPECT_TRUE(failed || (run.failed.empty() && hashed(run, item))) << "no thread now and then: either hashed or told so";
        }
      });
    for (auto& submitter : submitters)
      submitter.join();
    EXPECT_TRUE(WaitForEngineToEnd()) << "no thread now and then: the engine ends";
  }
} // namespace
