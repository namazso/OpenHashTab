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

#include <cstdio>
#include <cstdlib>

using namespace test;

// The engine is in a module that the shell loads and unloads, in a process that may end at any time. Here a module
// with an engine in it is unloaded while that is at work, and a process is ended while one is.
namespace {
  constexpr auto k_module = L"HashEngineTestModule.dll";

  constexpr size_t k_files = 12;

  // What the process that ends while it hashes ends with
  constexpr DWORD k_ended = 77;

  // The module of the tests, which is next to them
  struct LoadedModule {
    HMODULE handle{LoadLibraryW(k_module)};
    void* (*start)(const wchar_t*){};
    int (*wait)(void*, bool){};
    void (*end)(void*){};

    LoadedModule() {
      if (!handle)
        return;
      start = reinterpret_cast<decltype(start)>(reinterpret_cast<void*>(GetProcAddress(handle, "HashEngineTestStart")));
      wait = reinterpret_cast<decltype(wait)>(reinterpret_cast<void*>(GetProcAddress(handle, "HashEngineTestWait")));
      end = reinterpret_cast<decltype(end)>(reinterpret_cast<void*>(GetProcAddress(handle, "HashEngineTestEnd")));
    }

    explicit operator bool() const { return start && wait && end; }
  };

  // The threads of an engine each have the module loaded for themselves, so it is only gone once they are
  bool IsUnloaded() {
    return GetModuleHandleW(k_module) == nullptr;
  }

  enum class Stage {
    AtOnce,
    Hashing,
    Idle,
  };

  class Module : public EngineTest {
  protected:
    void SetUp() override {
      EngineTest::SetUp();
      scratch.MakeDirectory(L"Tree");
      for (size_t i = 0; i < k_files; ++i)
        scratch.MakeFile(L"Tree\\File " + std::to_wstring(i) + L".bin", Content(i == 0 ? 48 << 20 : 1 << 20, static_cast<uint32_t>(50 + i)));
    }

    const Scratch scratch;
  };

  TEST_F(Module, Unload) {
    for (const auto stage : {Stage::AtOnce, Stage::Hashing, Stage::Idle}) {
      for (auto round = 0; round < 3; ++round) {
        const LoadedModule module;
        ASSERT_TRUE(static_cast<bool>(module)) << "module: is there";

        const auto hashing = module.start(scratch.Win32(L"Tree").c_str());
        EXPECT_NE(hashing, nullptr) << "module: hashes";
        if (hashing) {
          if (stage != Stage::AtOnce) {
            const auto finished = module.wait(hashing, stage == Stage::Idle);
            EXPECT_TRUE(stage == Stage::Idle ? finished == static_cast<int>(k_files) : finished >= 0) << "module: gets there";
          }
          module.end(hashing);
        }

        // With threads of its engine still in it, which leave by themselves
        FreeLibrary(module.handle);
        EXPECT_TRUE(Eventually(IsUnloaded)) << "module: gone once its threads are";
      }
    }
  }

  TEST_F(Module, End) {
    wchar_t self[MAX_PATH + 1];
    const auto length = GetModuleFileNameW(nullptr, self, MAX_PATH + 1);
    EXPECT_TRUE(length != 0 && length <= MAX_PATH) << "end: the path of the tests";

    for (const auto where : {L"here", L"module"}) {
      // std::exit destroys the statics of the process while the engine is still at work in it. Where iterators are
      // debugged they take a lock that is one of them, so there the engine is only ended in a module, whose statics
      // are destroyed after its threads are gone.
      if (_ITERATOR_DEBUG_LEVEL == 2 && std::wstring_view{where} == L"here") {
        std::printf("Not tested with iterator debugging: ending a process with the engine in it\n");
        continue;
      }

      auto command = L'"' + std::wstring{self} + L"\" --end-while-hashing " + where + L" \"" + scratch.Win32(L"Tree") + L'"';
      STARTUPINFOW startup{};
      startup.cb = sizeof(startup);
      PROCESS_INFORMATION process{};
      const auto started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process);
      EXPECT_NE(started, FALSE) << "end: a process";
      if (!started)
        continue;

      // One that waits for a thread that is no more, or for a lock that one of them had, does not end
      const auto ended = WaitForSingleObject(process.hProcess, 60000) == WAIT_OBJECT_0;
      EXPECT_TRUE(ended) << "end: the process ends";
      if (!ended)
        TerminateProcess(process.hProcess, 1);
      DWORD code = 0;
      GetExitCodeProcess(process.hProcess, &code);
      EXPECT_EQ(code, k_ended) << "end: as it meant to";
      CloseHandle(process.hThread);
      CloseHandle(process.hProcess);
    }
  }
} // namespace

int test::EndWhileHashing(std::wstring_view where, const wchar_t* win32_path) {
  if (where == L"module") {
    const LoadedModule module;
    const auto hashing = module ? module.start(win32_path) : nullptr;
    if (!hashing || module.wait(hashing, false) < 0)
      return 1;
  } else {
    nt::Path path;
    if (!NT_SUCCESS(nt::Path::FromWin32(win32_path, path)))
      return 1;
    const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    // Not closed, as nothing is when a process ends
    const auto session = new engine::Session{event};
    session->Submit(path, {Algorithms({HashAlgorithm::Md5, HashAlgorithm::Sha256}), 0});
    std::vector<engine::Event> events;
    for (auto hashed = false; !hashed;) {
      if (WaitForSingleObject(event, 60000) != WAIT_OBJECT_0)
        return 1;
      session->Drain(events);
      for (const auto& one : events) {
        if (std::holds_alternative<engine::SessionIdle>(one))
          return 1;
        hashed = hashed || std::holds_alternative<engine::BytesHashed>(one);
      }
    }
  }

  // With workers in the middle of files
  std::exit(static_cast<int>(k_ended));
}
