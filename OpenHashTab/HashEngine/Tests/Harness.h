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
#pragma once
#include <phnt_windows.h>

#include <phnt.h>

#include <HashEngine.h>
#include <Tuning.h>

#include <gtest/gtest.h>

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// EXPECT_EQ for statuses, which are printed in hex as they are known by
#define EXPECT_STATUS_EQ(got, wanted) EXPECT_PRED_FORMAT2(::test::StatusEq, got, wanted)

namespace test {
  testing::AssertionResult StatusEq(const char* got_text, const char* wanted_text, NTSTATUS got, NTSTATUS wanted);

  // A directory for the files of a test, which is removed with all that is in it at the end
  class Scratch {
    std::wstring _win32;

  public:
    Scratch();
    ~Scratch();

    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    // The Win32 path of what the name is in the directory, or of the directory if there is no name. It has the
    // prefix that lets Win32 take a path of any length.
    [[nodiscard]] std::wstring Win32(std::wstring_view name = {}) const;

    [[nodiscard]] nt::Path Path(std::wstring_view name = {}) const;

    // The same of a name that Win32 is to make sense of, as one with dots in it
    [[nodiscard]] nt::Path Resolved(std::wstring_view name) const;

    void MakeDirectory(std::wstring_view name) const;

    void MakeFile(std::wstring_view name, std::string_view content = {}) const;

    // Whether it could be made, which takes a privilege for a symbolic link
    [[nodiscard]] bool MakeLink(std::wstring_view name, std::wstring_view target, const wchar_t* kind) const;

    // Whether the system let it. Undone by Allow, which is to happen before the directory is removed.
    [[nodiscard]] bool Deny(std::wstring_view name, const wchar_t* right) const;
    void Allow(std::wstring_view name) const;
  };

  // Bytes for a file of the tests, which are others for another seed
  std::string Content(size_t size, uint32_t seed);

  // What the algorithm makes of the content, without the engine
  std::vector<uint8_t> Digest(HashAlgorithm::Id algorithm, std::string_view content);

  HashAlgorithm::Selection Algorithms(std::initializer_list<HashAlgorithm::Id> ids);

  // Whether the digests have what the algorithm makes of the content
  bool HasDigest(const engine::Digests& digests, HashAlgorithm::Id algorithm, std::string_view content);

  // The numbers that the engine goes by are those that it has by itself but for what is changed here. The engine
  // of what ran before has to end for that, which is waited for.
  void Tune(const std::function<void(engine::Tuning&)>& change = {});

  // Waits for the engine to have ended and its threads to be gone. Whether it got there.
  bool WaitForEngineToEnd();

  // Threads and handles of the process
  unsigned ThreadCount();
  unsigned HandleCount();

  // Whether something that is to come about soon does
  bool Eventually(const std::function<bool()>& done, DWORD timeout = 30000);

  // A session, with all that it came to
  class Run {
  public:
    struct File {
      engine::FileDiscovered discovered;
      uint64_t hashed{};
      bool finished{};
      engine::FileFinished result;
    };

  private:
    HANDLE _event;
    uint64_t _submissions{};
    // With all that was submitted
    bool _idle{true};
    std::vector<engine::Event> _batch;

  public:
    engine::Session session;
    // Called for each event once it is taken note of
    std::function<void(const engine::Event&)> on_event;

    std::map<engine::ItemId, File> files;
    std::vector<engine::DirectoryEntered> entered;
    std::vector<engine::PathFailed> failed;
    // How often the session was idle with all that was submitted
    unsigned idles{};
    // What was against how the events are to be
    unsigned violations{};

    Run();
    ~Run();

    Run(const Run&) = delete;
    Run& operator=(const Run&) = delete;

    engine::ItemId Submit(const nt::Path& path, const HashAlgorithm::Selection& algorithms, size_t content_limit = 0);

    // Fetches events until the session is idle with all that was submitted. False if that takes too long.
    bool Wait(DWORD timeout = 60000);

    // Fetches what there is right now. Whether the session is idle with all that was submitted.
    bool Pump();

    [[nodiscard]] HANDLE Event() const { return _event; }

    // The file that was discovered by a path that ends like this
    [[nodiscard]] const File* Find(std::wstring_view ending) const;

    // How many of the files are finished with the status
    [[nodiscard]] size_t Count(NTSTATUS status) const;

    // Whether every file that was discovered is finished
    [[nodiscard]] bool AllFinished() const;

  private:
    void Note(const engine::Event& event);
  };

  // For tests of the engine, which start with the numbers that it has by itself
  class EngineTest : public testing::Test {
  protected:
    // Over the private Run of testing::Test, which the tests would find first
    using Run = test::Run;

    void SetUp() override { Tune(); }
  };

  // What a process does that the tests start to see it end in the middle of hashing what is at the path, with
  // the engine that is here or with that of the module. It does not return unless it fails to get there.
  int EndWhileHashing(std::wstring_view where, const wchar_t* win32_path);
} // namespace test
