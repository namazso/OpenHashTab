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
#include <HashEngine.h>
#include <Tuning.h>

#include <gtest/gtest.h>

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// EXPECT_EQ for NTSTATUS values formatted in hex.
#define EXPECT_STATUS_EQ(got, wanted) EXPECT_PRED_FORMAT2(::test::StatusEq, got, wanted)

namespace test {
  testing::AssertionResult StatusEq(const char* got_text, const char* wanted_text, NTSTATUS got, NTSTATUS wanted);

  // Temp directory auto-cleaned on destruction.
  class Scratch {
    std::wstring _win32;

  public:
    Scratch();
    ~Scratch();

    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    // Verbatim (\\?\) Win32 path inside the scratch directory.
    [[nodiscard]] std::wstring Win32(std::wstring_view name = {}) const;

    [[nodiscard]] nt::Path Path(std::wstring_view name = {}) const;

    // Win32-normalized path (without \\?\), for testing relative segments like ".." and ".".
    [[nodiscard]] nt::Path Resolved(std::wstring_view name) const;

    void MakeDirectory(std::wstring_view name) const;

    void MakeFile(std::wstring_view name, std::string_view content = {}) const;

    // Returns false if symlink creation privilege is unavailable.
    [[nodiscard]] bool MakeLink(std::wstring_view name, std::wstring_view target, const wchar_t* kind) const;

    // ACL deny/allow via icacls; call Allow() before Scratch teardown.
    [[nodiscard]] bool Deny(std::wstring_view name, const wchar_t* right) const;
    void Allow(std::wstring_view name) const;
  };

  std::string Content(size_t size, uint32_t seed);

  std::vector<uint8_t> Digest(HashAlgorithm::Id algorithm, std::string_view content);

  HashAlgorithm::Selection Algorithms(std::initializer_list<HashAlgorithm::Id> ids);

  bool HasDigest(const engine::Digests& digests, HashAlgorithm::Id algorithm, std::string_view content);

  // Fails allocations of size bytes (plus allocator padding) while in scope.
  class NoMemoryFor {
  public:
    explicit NoMemoryFor(size_t size);
    ~NoMemoryFor();

    NoMemoryFor(const NoMemoryFor&) = delete;
    NoMemoryFor& operator=(const NoMemoryFor&) = delete;

    [[nodiscard]] unsigned Count() const;
  };

  // Waits for any active engine to exit, then applies modified default tuning.
  void Tune(const std::function<void(engine::Tuning&)>& change = {});

  bool WaitForEngineToEnd();

  unsigned ThreadCount();
  // Current process handle count, excluding Event handles.
  unsigned HandleCount();

  bool Eventually(const std::function<bool()>& done, DWORD timeout = 30000);

  // Test helper wrapping a Session and validating event ordering invariants.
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
    bool _idle{true};
    std::vector<engine::Event> _batch;

  public:
    engine::Session session;
    std::function<void(const engine::Event&)> on_event;

    std::map<engine::ItemId, File> files;
    std::vector<engine::DirectoryEntered> entered;
    std::vector<engine::PathFailed> failed;
    unsigned idles{};
    // Count of protocol/ordering violations observed.
    unsigned violations{};

    Run();
    ~Run();

    Run(const Run&) = delete;
    Run& operator=(const Run&) = delete;

    engine::ItemId Submit(const nt::Path& path, const HashAlgorithm::Selection& algorithms, size_t content_limit = 0);

    bool Wait(DWORD timeout = 60000);

    bool Pump();

    [[nodiscard]] HANDLE Event() const { return _event; }

    [[nodiscard]] const File* Find(std::wstring_view ending) const;

    [[nodiscard]] size_t Count(NTSTATUS status) const;

    [[nodiscard]] bool AllFinished() const;

  private:
    void Note(const engine::Event& event);
  };

  class EngineTest : public testing::Test {
  protected:
    // Shadows testing::Test's private Run().
    using Run = test::Run;

    void SetUp() override { Tune(); }
  };

  // Child-process entry point for testing process exit mid-hash; calls std::exit() on success.
  int EndWhileHashing(std::wstring_view where, const wchar_t* win32_path);
} // namespace test
