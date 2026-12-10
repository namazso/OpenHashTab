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
#include <memory>
#include <ranges>
#include <thread>

using namespace test;

namespace {
  const auto k_algorithms = Algorithms({HashAlgorithm::Md5, HashAlgorithm::Sha256});

  constexpr size_t k_directories = 3;
  constexpr size_t k_files = 4;

  // Files in directories, which take a while to get through block by block
  struct Tree {
    Scratch scratch;
    // By the paths of the files
    std::map<std::wstring, std::string> contents;

    Tree() {
      uint32_t seed = 100;
      const auto add = [&](const std::wstring& name, size_t size) {
        scratch.MakeFile(name, contents[scratch.Path(name).String()] = Content(size, seed++));
      };
      scratch.MakeDirectory(L"Tree");
      add(L"Tree\\At the top.bin", 30000);
      for (size_t directory = 0; directory < k_directories; ++directory) {
        const auto in = Directory(directory);
        scratch.MakeDirectory(in);
        for (size_t file = 0; file < k_files; ++file)
          add(in + L"\\File " + std::to_wstring(file) + L".bin", 40000 + 3000 * file);
      }
    }

    [[nodiscard]] static std::wstring Directory(size_t index) { return L"Tree\\Directory " + std::to_wstring(index); }

    [[nodiscard]] nt::Path Top() const { return scratch.Path(L"Tree"); }
  };

  // The tree, and an engine that reads in small blocks, so that a run through the tree has many stages
  class Sessions : public EngineTest {
  protected:
    void SetUp() override {
      Tune([](engine::Tuning& tuning) {
        tuning.block_size = 4096;
        tuning.blocks = 8;
        tuning.read_ahead = 2;
        for (auto& limits : tuning.devices)
          limits.streams = 2;
      });
    }

    const Tree tree;
  };

  // What holds for a run however it went: each file that was discovered is either hashed, and right, or was given
  // up on
  void CheckRun(const char* what, const Run& run, const Tree& tree) {
    EXPECT_EQ(run.violations, 0) << what;
    EXPECT_TRUE(run.AllFinished()) << what;
    auto right = true;
    for (const auto& [item, file] : run.files) {
      const auto content = tree.contents.find(file.discovered.path.String());
      if (content == tree.contents.end() || !file.finished) {
        right = false;
      } else if (file.result.status == STATUS_SUCCESS) {
        right = right && file.result.bytes == content->second.size()
                && HasDigest(file.result.digests, HashAlgorithm::Md5, content->second)
                && HasDigest(file.result.digests, HashAlgorithm::Sha256, content->second);
      } else {
        right = right && file.result.status == STATUS_CANCELLED && file.result.digests[HashAlgorithm::Md5].empty();
      }
    }
    EXPECT_TRUE(right) << what;
  }

  void CheckComplete(const char* what, const Run& run, const Tree& tree) {
    CheckRun(what, run, tree);
    EXPECT_TRUE(run.files.size() == tree.contents.size() && run.Count(STATUS_SUCCESS) == tree.contents.size() && run.failed.empty()) << what;
  }

  TEST_F(Sessions, SubmitWhileRunning) {
    Run run;
    auto discovered = false;
    auto finished = false;
    engine::ItemId last = 0;
    run.on_event = [&](const engine::Event& event) {
      if (std::holds_alternative<engine::FileDiscovered>(event) && !std::exchange(discovered, true))
        run.Submit(tree.scratch.Path(Tree::Directory(1)), k_algorithms);
      if (std::holds_alternative<engine::FileFinished>(event) && !std::exchange(finished, true))
        last = run.Submit(tree.scratch.Path(Tree::Directory(2) + L"\\File 0.bin"), k_algorithms);
    };
    run.Submit(tree.scratch.Path(Tree::Directory(0)), k_algorithms);
    run.Wait();
    CheckRun("submitted while running", run, tree);
    EXPECT_TRUE(run.entered.size() == 2 && run.files.size() == 2 * k_files + 1 && run.failed.empty()) << "submitted while running: all three";
    EXPECT_TRUE(run.files.contains(last) && run.files[last].result.status == STATUS_SUCCESS) << "submitted while running: the last one";
    EXPECT_GE(run.idles, 1) << "submitted while running: idle after all of them";

    // And once more when it has been idle
    const auto idles = run.idles;
    run.Submit(tree.Top(), k_algorithms);
    run.Wait();
    CheckRun("submitted after being idle", run, tree);
    EXPECT_EQ(run.idles, idles + 1) << "submitted after being idle: idle again";
    EXPECT_EQ(run.files.size(), 2 * k_files + 1 + tree.contents.size()) << "submitted after being idle: all files";
  }

  // While there is nothing to do, there are no threads and nothing is open
  TEST_F(Sessions, Idle) {
    EXPECT_TRUE(WaitForEngineToEnd()) << "idle: the engine before this ends";
    const auto threads = ThreadCount();

    Run run;
    const auto handles = HandleCount();
    run.Submit(tree.Top(), k_algorithms);
    run.Wait();
    CheckComplete("idle", run, tree);
    EXPECT_TRUE(Eventually([&] { return ThreadCount() <= threads; })) << "idle: no threads";
    EXPECT_TRUE(Eventually([&] { return HandleCount() <= handles; })) << "idle: nothing open";

    // What is done, or was never there, is not there to give up on
    const auto before = run.files.size();
    run.session.Cancel();
    run.session.Cancel(run.files.begin()->first);
    run.session.Cancel(123456789);
    Sleep(50);
    EXPECT_TRUE(run.Pump() && run.files.size() == before && run.violations == 0 && run.idles == 1) << "idle: nothing comes of giving up on what is done";

    run.Submit(tree.Top(), k_algorithms);
    run.Wait();
    EXPECT_TRUE(run.idles == 2 && run.files.size() == 2 * tree.contents.size() && run.Count(STATUS_SUCCESS) == run.files.size()) << "idle: goes on as before";
    EXPECT_TRUE(Eventually([&] { return ThreadCount() <= threads; })) << "idle: no threads again";
  }

  // How many events a run through the tree has, to give up at each of them
  size_t CountEvents(const Tree& tree) {
    Run run;
    size_t events = 0;
    run.on_event = [&](const engine::Event&) { ++events; };
    run.Submit(tree.Top(), k_algorithms);
    run.Wait();
    CheckComplete("run without giving up", run, tree);
    return events;
  }

  TEST_F(Sessions, Cancel) {
    {
      // Before anything came of it
      Run run;
      const auto handles = HandleCount();
      const auto item = run.Submit(tree.Top(), k_algorithms);
      run.session.Cancel(item);
      run.Wait();
      CheckRun("cancelled at once", run, tree);
      EXPECT_TRUE(run.failed.size() == 1 && run.failed.front().status == STATUS_CANCELLED && run.failed.front().origin == item) << "cancelled at once: told so";
      EXPECT_EQ(run.idles, 1) << "cancelled at once: idle";
      EXPECT_TRUE(Eventually([&] { return HandleCount() <= handles; })) << "cancelled at once: nothing open";

      // A second time is nothing
      run.session.Cancel(item);
      run.session.Cancel();
      EXPECT_TRUE(run.Pump() && run.failed.size() == 1) << "cancelled twice";
    }

    // At every stage that shows in the events
    const auto events = CountEvents(tree);
    EXPECT_GT(events, 3 * tree.contents.size()) << "there are stages to give up at";
    for (const auto all : {false, true}) {
      for (size_t stage = 1; stage <= events; ++stage) {
        Run run;
        const auto handles = HandleCount();
        size_t count = 0;
        engine::ItemId item = 0;
        run.on_event = [&](const engine::Event&) {
          if (++count != stage)
            return;
          if (all)
            run.session.Cancel();
          else
            run.session.Cancel(item);
        };
        item = run.Submit(tree.Top(), k_algorithms);
        if (!run.Wait())
          return;
        CheckRun("cancelled at a stage", run, tree);
        EXPECT_EQ(run.idles, 1) << "cancelled at a stage: idle once";
        // Either all of it was discovered by then, or it is told that not
        const auto told = run.failed.size() == 1 && run.failed.front().status == STATUS_CANCELLED;
        EXPECT_TRUE(told ? run.files.size() <= tree.contents.size() : run.files.size() == tree.contents.size() && run.failed.empty()) << "cancelled at a stage: told unless all was discovered";
        EXPECT_TRUE(Eventually([&] { return HandleCount() <= handles; })) << "cancelled at a stage: nothing open";
      }
    }

    // One file, when it is discovered and when the first of it is hashed
    for (const auto hashed : {false, true}) {
      for (size_t which = 0; which < tree.contents.size(); which += 3) {
        Run run;
        size_t count = 0;
        engine::ItemId given_up = 0;
        run.on_event = [&](const engine::Event& event) {
          if (const auto discovered = std::get_if<engine::FileDiscovered>(&event)) {
            if (count++ != which)
              return;
            given_up = discovered->item;
            if (!hashed)
              run.session.Cancel(given_up);
          } else if (const auto more = std::get_if<engine::BytesHashed>(&event); more && hashed && more->item == given_up) {
            run.session.Cancel(given_up);
          }
        };
        run.Submit(tree.Top(), k_algorithms);
        run.Wait();
        CheckRun("one file cancelled", run, tree);
        EXPECT_TRUE(run.files.size() == tree.contents.size() && run.failed.empty()) << "one file cancelled: the others are not";
        EXPECT_GE(run.Count(STATUS_SUCCESS), tree.contents.size() - 1) << "one file cancelled: the others are hashed";
        // It may have been through by the time it was given up on
        if (run.Count(STATUS_CANCELLED) == 1)
          EXPECT_STATUS_EQ(run.files[given_up].result.status, STATUS_CANCELLED) << "one file cancelled: the one";
      }
    }
  }

  TEST_F(Sessions, Close) {
    EXPECT_TRUE(WaitForEngineToEnd()) << "close: the engine before this ends";
    const auto handles = HandleCount();
    const auto ended = [&](const char* what) {
      EXPECT_TRUE(WaitForEngineToEnd()) << what;
      EXPECT_TRUE(Eventually([&] { return HandleCount() <= handles; })) << what;
    };

    {
      const Run run;
    }
    ended("closed with nothing submitted");

    {
      Run run;
      run.Submit(tree.Top(), k_algorithms);
    }
    ended("closed at once");

    {
      Run run;
      run.Submit(tree.Top(), k_algorithms);
      Sleep(100);
    }
    ended("closed with the events not fetched");

    {
      Run run;
      run.Submit(tree.Top(), k_algorithms);
      run.Wait();
    }
    ended("closed when idle");

    // At every stage that shows in the events
    const auto events = CountEvents(tree);
    for (size_t stage = 1; stage <= events; ++stage) {
      {
        Run run;
        size_t count = 0;
        auto closed = false;
        run.on_event = [&](const engine::Event&) {
          if (++count == stage) {
            run.session.Close();
            closed = true;
          }
        };
        run.Submit(tree.Top(), k_algorithms);
        while (!run.Pump() && !closed)
          if (WaitForSingleObject(run.Event(), 60000) != WAIT_OBJECT_0)
            FAIL() << "closed at a stage: gets there";
        // Nothing more is to be had, unless it was through before it got to the stage
        std::vector<engine::Event> left;
        if (closed) {
          EXPECT_TRUE(!run.session.Drain(left) && left.empty()) << "closed at a stage: no events";
          EXPECT_TRUE(!run.session && run.session.Submit(tree.Top(), {}) == 0) << "closed at a stage: no session";
        }
      }
      ended("closed at a stage");
    }
  }

  TEST_F(Sessions, ManySessions) {
    {
      // Side by side, fetched from one after another
      std::vector<std::unique_ptr<Run>> runs;
      for (auto i = 0; i < 24; ++i) {
        auto& run = runs.emplace_back(std::make_unique<Run>());
        run->Submit(i % 3 ? tree.Top() : tree.scratch.Path(Tree::Directory(static_cast<size_t>(i) % k_directories)), k_algorithms);
      }
      for (const auto [i, run] : std::views::enumerate(runs)) {
        run->Wait();
        CheckRun("many sessions", *run, tree);
        EXPECT_TRUE(run->files.size() == (i % 3 ? tree.contents.size() : k_files) && run->Count(STATUS_SUCCESS) == run->files.size()) << "many sessions: all files";
      }
    }
    {
      // Each on a thread of its own, coming and going
      std::vector<std::jthread> threads;
      for (auto i = 0; i < 6; ++i)
        threads.emplace_back([&] {
          for (auto round = 0; round < 12; ++round) {
            Run run;
            run.Submit(tree.Top(), k_algorithms);
            run.Wait();
            CheckComplete("sessions on threads", run, tree);
          }
        });
    }
  }

  // A session that comes later does not wait for all of what another one has on the device
  TEST_F(Sessions, Fairness) {
    Tune([](engine::Tuning& tuning) {
      tuning.block_size = 64 * 1024;
      tuning.quantum = 1 << 20;
      for (auto& limits : tuning.devices)
        limits.streams = 1;
    });

    const Scratch scratch;
    const auto long_one = Content(96 << 20, 20);
    const auto short_one = Content(300000, 21);
    scratch.MakeFile(L"Long.bin", long_one);
    scratch.MakeFile(L"Short.bin", short_one);

    Run first;
    Run second;
    auto started = false;
    first.on_event = [&](const engine::Event& event) {
      if (std::holds_alternative<engine::BytesHashed>(event) && !std::exchange(started, true))
        second.Submit(scratch.Path(L"Short.bin"), k_algorithms);
    };
    first.Submit(scratch.Path(L"Long.bin"), k_algorithms);

    const HANDLE events[] = {first.Event(), second.Event()};
    auto first_done = false;
    for (;;) {
      first_done = first.Pump() || first_done;
      if (started && second.Pump())
        break;
      if (WaitForMultipleObjects(2, events, FALSE, 60000) == WAIT_TIMEOUT)
        FAIL() << "fairness: gets there";
    }
    EXPECT_TRUE(second.files.size() == 1 && second.Count(STATUS_SUCCESS) == 1) << "fairness: the one that came later is through";
    EXPECT_TRUE(!first_done && first.files.size() == 1 && !first.files.begin()->second.finished) << "fairness: before the one that was there is";
    EXPECT_LT(first.files.begin()->second.hashed, long_one.size()) << "fairness: which is on its way";

    first.Wait();
    const auto file = first.files.begin()->second;
    EXPECT_TRUE(file.result.status == STATUS_SUCCESS && HasDigest(file.result.digests, HashAlgorithm::Sha256, long_one)) << "fairness: the one that was there gets through as well";
    EXPECT_TRUE(first.violations == 0 && second.violations == 0) << "fairness: as events are to be";
  }

  // With as few blocks as there can be, and with more read ahead than there are blocks
  TEST_F(Sessions, FewBlocks) {
    Tune([](engine::Tuning& tuning) {
      tuning.block_size = 4096;
      tuning.blocks = 1;
      tuning.read_ahead = 1;
      for (auto& limits : tuning.devices)
        limits.streams = 8;
    });
    {
      Run run;
      run.Submit(tree.Top(), k_algorithms);
      run.Wait();
      CheckComplete("one block", run, tree);
    }

    Tune([](engine::Tuning& tuning) {
      tuning.block_size = 4096;
      tuning.blocks = 3;
      tuning.read_ahead = 64;
      for (auto& limits : tuning.devices)
        limits.streams = 8;
    });
    {
      Run run;
      run.Submit(tree.Top(), k_algorithms);
      run.Wait();
      CheckComplete("more read ahead than blocks", run, tree);
    }
  }

  // What a device with one place sees to first: all there is to list, or the files that were found so far
  TEST_F(Sessions, ListingsOrReads) {
    for (const auto listings_first : {true, false}) {
      Tune([&](engine::Tuning& tuning) {
        tuning.block_size = 4096;
        tuning.read_ahead = 2;
        for (auto& limits : tuning.devices) {
          limits.streams = 1;
          limits.listings_first = listings_first;
        }
      });

      Run run;
      size_t count = 0;
      size_t last_discovered = 0;
      size_t first_hashed = 0;
      run.on_event = [&](const engine::Event& event) {
        ++count;
        if (std::holds_alternative<engine::FileDiscovered>(event))
          last_discovered = count;
        else if (std::holds_alternative<engine::BytesHashed>(event) && first_hashed == 0)
          first_hashed = count;
      };
      run.Submit(tree.Top(), k_algorithms);
      run.Wait();
      CheckComplete("listings or reads first", run, tree);
      if (listings_first)
        EXPECT_LT(last_discovered, first_hashed) << "listings first: all is found before any of it is read";
      else
        EXPECT_LT(first_hashed, last_discovered) << "reads first: what was found is read before all is found";
    }
  }

  LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    return DefWindowProcW(window, message, wparam, lparam);
  }

  // Told by a message, as a window is
  TEST_F(Sessions, Window) {
    constexpr UINT k_message = WM_APP + 7;
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = &WindowProc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = L"HashEngineTests";
    RegisterClassW(&window_class);
    const auto window = CreateWindowExW(0, window_class.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, window_class.hInstance, nullptr);
    ASSERT_NE(window, nullptr) << "a window";

    {
      engine::Session session{window, k_message, 0x1234, 0x5678};
      EXPECT_TRUE(static_cast<bool>(session)) << "window: a session";
      session.Submit(tree.Top(), {k_algorithms, 0});

      SetTimer(window, 1, 60000, nullptr);
      std::vector<engine::Event> events;
      size_t told = 0;
      size_t finished = 0;
      auto idle = false;
      auto as_asked = true;
      MSG message;
      while (!idle && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (message.hwnd == window && message.message == WM_TIMER)
          break;
        if (message.hwnd != window || message.message != k_message) {
          DispatchMessageW(&message);
          continue;
        }
        ++told;
        as_asked = as_asked && message.wParam == 0x1234 && message.lParam == 0x5678;
        // A few at a time: it is told again for the rest
        session.Drain(events, 8);
        for (const auto& event : events) {
          if (const auto file = std::get_if<engine::FileFinished>(&event))
            finished += file->status == STATUS_SUCCESS;
          idle = idle || std::holds_alternative<engine::SessionIdle>(event);
        }
      }
      KillTimer(window, 1);
      EXPECT_TRUE(idle) << "window: idle";
      EXPECT_EQ(finished, tree.contents.size()) << "window: all files";
      EXPECT_TRUE(as_asked) << "window: told as asked for";
      EXPECT_GE(told, 3 * tree.contents.size() / 8) << "window: told for as long as there are events";
    }
    DestroyWindow(window);
    UnregisterClassW(window_class.lpszClassName, window_class.hInstance);
  }

  TEST_F(Sessions, NoSession) {
    engine::Session none;
    std::vector<engine::Event> events{engine::SessionIdle{}};
    EXPECT_FALSE(none) << "no session";
    EXPECT_EQ(none.Submit(tree.Top(), {k_algorithms, 0}), 0) << "no session: nothing is submitted";
    none.Cancel();
    none.Cancel(1);
    EXPECT_TRUE(!none.Drain(events) && events.empty()) << "no session: no events";
    none.Close();

    const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    {
      engine::Session first{event};
      EXPECT_TRUE(static_cast<bool>(first)) << "moved session: there is one";
      first.Submit(tree.scratch.Path(L"Tree\\At the top.bin"), {k_algorithms, 0});
      auto second = std::move(first);
      EXPECT_TRUE(!first && second) << "moved session: in the one it was moved to"; // NOLINT(bugprone-use-after-move)

      size_t finished = 0;
      auto idle = false;
      while (!idle && WaitForSingleObject(event, 60000) == WAIT_OBJECT_0) {
        second.Drain(events);
        for (const auto& one : events) {
          finished += std::holds_alternative<engine::FileFinished>(one);
          idle = idle || std::holds_alternative<engine::SessionIdle>(one);
        }
      }
      EXPECT_TRUE(idle && finished == 1) << "moved session: goes on";

      // The handle that was given is not needed anymore
      EXPECT_FALSE(engine::Session{static_cast<HANDLE>(nullptr)}) << "no event: no session";
    }
    CloseHandle(event);
  }

  // All of the above at random, for a while
  TEST_F(Sessions, AtRandom) {
    EXPECT_TRUE(WaitForEngineToEnd()) << "at random: the engine before this ends";
    const auto handles = HandleCount();
    {
      std::vector<std::unique_ptr<Run>> runs;
      uint32_t state = 12345;
      const auto random = [&](size_t below) {
        state = state * 1664525 + 1013904223;
        return static_cast<size_t>(state >> 8) % below;
      };
      const auto what = [&]() -> nt::Path {
        switch (random(4)) {
        case 0:
          return tree.Top();
        case 1:
          return tree.scratch.Path(Tree::Directory(random(k_directories)));
        case 2:
          return tree.scratch.Path(Tree::Directory(random(k_directories)) + L"\\File " + std::to_wstring(random(k_files)) + L".bin");
        default:
          return tree.scratch.Path(L"Tree\\Not there");
        }
      };

      for (const auto start = GetTickCount64(); GetTickCount64() - start < 3000;) {
        const auto action = random(100);
        if (runs.empty() || (action < 10 && runs.size() < 8)) {
          runs.emplace_back(std::make_unique<Run>())->Submit(what(), k_algorithms);
          continue;
        }
        auto& run = *runs[random(runs.size())];
        if (action < 40) {
          run.Pump();
        } else if (action < 55) {
          run.Submit(what(), k_algorithms);
        } else if (action < 75) {
          if (!run.files.empty())
            run.session.Cancel(std::next(run.files.begin(), static_cast<ptrdiff_t>(random(run.files.size())))->first);
        } else if (action < 80) {
          run.session.Cancel();
        } else if (action < 90) {
          runs.erase(std::ranges::find(runs, &run, &std::unique_ptr<Run>::get));
        } else {
          Sleep(1);
        }
      }

      for (const auto& run : runs) {
        run->Wait();
        CheckRun("at random", *run, tree);
      }
    }
    EXPECT_TRUE(WaitForEngineToEnd()) << "at random: the engine ends";
    EXPECT_TRUE(Eventually([&] { return HandleCount() <= handles; })) << "at random: nothing open";
  }
} // namespace
