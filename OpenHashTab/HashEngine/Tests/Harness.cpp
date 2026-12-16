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
#include <atomic>
#include <cstdlib>
#include <format>
#include <memory>
#include <new>
#include <ranges>

using namespace test;

namespace {
  engine::Tuning s_tuning = engine::DefaultTuning();

  unsigned s_scratches;

  constexpr std::wstring_view k_verbatim = L"\\\\?\\";

  // Deletes directory junctions/symlinks directly without traversing into targets.
  void Remove(const std::wstring& win32) {
    WIN32_FIND_DATAW data;
    const auto find = FindFirstFileW((win32 + L"\\*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
      do {
        const std::wstring_view name = data.cFileName;
        if (name == L"." || name == L"..")
          continue;
        const auto child = win32 + L"\\" + data.cFileName;
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
          DeleteFileW(child.c_str());
        else if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
          RemoveDirectoryW(child.c_str());
        else
          Remove(child);
      } while (FindNextFileW(find, &data));
      FindClose(find);
    }
    RemoveDirectoryW(win32.c_str());
  }

  class EngineEnds : public testing::Environment {
    void TearDown() override { EXPECT_TRUE(WaitForEngineToEnd()) << "the engine ends at the end"; }
  };

  // Allocation size to fail (0 = disabled).
  constinit std::atomic<size_t> s_no_memory_for{0};
  constinit std::atomic<unsigned> s_no_memory_count{0};

  // Max alignment padding std::allocator adds to large allocations.
  constexpr size_t k_allocator_padding = 64;
} // namespace

// Override global new so tests can fail specific allocations.
void* operator new(size_t size) {
  const auto failing = s_no_memory_for.load(std::memory_order_relaxed);
  if (failing != 0 && size >= failing && size - failing < k_allocator_padding) {
    ++s_no_memory_count;
    throw std::bad_alloc{};
  }
  if (const auto memory = std::malloc(std::max<size_t>(size, 1)))
    return memory;
  throw std::bad_alloc{};
}

void operator delete(void* memory) noexcept {
  std::free(memory);
}

void operator delete(void* memory, size_t) noexcept {
  std::free(memory);
}

NoMemoryFor::NoMemoryFor(size_t size) {
  s_no_memory_count = 0;
  s_no_memory_for = size;
}

NoMemoryFor::~NoMemoryFor() {
  s_no_memory_for = 0;
}

unsigned NoMemoryFor::Count() const {
  return s_no_memory_count;
}

bool test::Eventually(const std::function<bool()>& done, DWORD timeout) {
  for (const auto start = GetTickCount64(); !done();) {
    if (GetTickCount64() - start > timeout)
      return false;
    Sleep(2);
  }
  return true;
}

testing::AssertionResult test::StatusEq(const char* got_text, const char* wanted_text, NTSTATUS got, NTSTATUS wanted) {
  if (got == wanted)
    return testing::AssertionSuccess();
  return testing::AssertionFailure() << std::format(
           "Expected equality of these values:\n  {}\n    Which is: {:08X}\n  {}\n    Which is: {:08X}",
           got_text,
           static_cast<ULONG>(got),
           wanted_text,
           static_cast<ULONG>(wanted)
         );
}

Scratch::Scratch() {
  // Expand short names so scratch paths match canonical filesystem names.
  wchar_t temp[MAX_PATH + 1];
  wchar_t temp_long[MAX_PATH + 1];
  if (!GetTempPathW(MAX_PATH + 1, temp) || !GetLongPathNameW(temp, temp_long, MAX_PATH + 1)) {
    ADD_FAILURE() << "No directory for temporary files";
    return;
  }
  _win32 = temp_long + std::format(L"HashEngineTests-{}-{}", GetCurrentProcessId(), s_scratches++);
  Remove(Win32());
  EXPECT_NE(CreateDirectoryW(Win32().c_str(), nullptr), 0) << "Can not make " << _win32;
}

Scratch::~Scratch() {
  Remove(Win32());
}

std::wstring Scratch::Win32(std::wstring_view name) const {
  auto win32 = std::wstring{k_verbatim} + _win32;
  if (!name.empty()) {
    win32 += L'\\';
    win32 += name;
  }
  return win32;
}

nt::Path Scratch::Path(std::wstring_view name) const {
  nt::Path path;
  EXPECT_TRUE(NT_SUCCESS(nt::Path::FromWin32(Win32(name), path))) << "the path of a scratch file";
  return path;
}

nt::Path Scratch::Resolved(std::wstring_view name) const {
  nt::Path path;
  EXPECT_TRUE(NT_SUCCESS(nt::Path::FromWin32(_win32 + L'\\' + std::wstring{name}, path))) << "the path of a scratch file";
  return path;
}

void Scratch::MakeDirectory(std::wstring_view name) const {
  EXPECT_NE(CreateDirectoryW(Win32(name).c_str(), nullptr), 0) << "making a directory";
}

void Scratch::MakeFile(std::wstring_view name, std::string_view content) const {
  const auto file = CreateFileW(Win32(name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  EXPECT_NE(file, INVALID_HANDLE_VALUE) << "making a file";
  if (file == INVALID_HANDLE_VALUE)
    return;
  // WriteFile takes a 32-bit length.
  for (const auto part : content | std::views::chunk(1 << 30)) {
    const auto size = static_cast<DWORD>(part.size());
    DWORD written = 0;
    if (!::WriteFile(file, part.data(), size, &written, nullptr) || written != size) {
      ADD_FAILURE() << "writing a file";
      break;
    }
  }
  CloseHandle(file);
}

bool Scratch::MakeLink(std::wstring_view name, std::wstring_view target, const wchar_t* kind) const {
  // cmd's mklink does not accept \\?\ paths.
  const auto command = std::wstring{L"mklink "} + kind + L" \"" + _win32 + L'\\' + std::wstring{name}
                       + L"\" \"" + _win32 + L'\\' + std::wstring{target} + L"\" >nul 2>&1";
  return _wsystem(command.c_str()) == 0;
}

bool Scratch::Deny(std::wstring_view name, const wchar_t* right) const {
  const auto command = L"icacls \"" + _win32 + L'\\' + std::wstring{name} + L"\" /deny *S-1-1-0:(" + right + L") >nul 2>&1";
  return _wsystem(command.c_str()) == 0;
}

void Scratch::Allow(std::wstring_view name) const {
  _wsystem((L"icacls \"" + _win32 + L'\\' + std::wstring{name} + L"\" /remove:d *S-1-1-0 >nul 2>&1").c_str());
}

std::string test::Content(size_t size, uint32_t seed) {
  std::string content(size, '\0');
  auto state = seed * 2654435761u + 1;
  for (auto& byte : content) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    byte = static_cast<char>(state >> 8);
  }
  return content;
}

std::vector<uint8_t> test::Digest(HashAlgorithm::Id algorithm, std::string_view content) {
  const auto& which = HashAlgorithm::All()[algorithm];
  Hasher hasher{which};
  hasher.Update(content.data(), content.size());
  std::vector<uint8_t> digest(which.digest_size);
  hasher.Finish(digest.data());
  return digest;
}

HashAlgorithm::Selection test::Algorithms(std::initializer_list<HashAlgorithm::Id> ids) {
  HashAlgorithm::Selection algorithms{};
  for (const auto id : ids)
    algorithms[id] = true;
  return algorithms;
}

bool test::HasDigest(const engine::Digests& digests, HashAlgorithm::Id algorithm, std::string_view content) {
  const auto got = digests[algorithm];
  const auto wanted = Digest(algorithm, content);
  return std::ranges::equal(got, wanted);
}

void test::Tune(const std::function<void(engine::Tuning&)>& change) {
  auto tuning = engine::DefaultTuning();
  if (change)
    change(tuning);
  const auto set = Eventually([&] { return engine::SetTuning(tuning); });
  EXPECT_TRUE(set) << "the engine ends once nothing uses it";
  if (set)
    s_tuning = tuning;
}

bool test::WaitForEngineToEnd() {
  return Eventually([] { return engine::SetTuning(s_tuning); });
}

unsigned test::ThreadCount() {
  ULONG size = 1 << 20;
  for (;;) {
    const auto buffer = std::make_unique_for_overwrite<std::byte[]>(size);
    ULONG needed = 0;
    const auto status = NtQuerySystemInformation(SystemProcessInformation, buffer.get(), size, &needed);
    if (status == STATUS_INFO_LENGTH_MISMATCH) {
      size = needed + (1 << 16);
      continue;
    }
    if (!NT_SUCCESS(status))
      return 0;
    const auto self = ULongToHandle(GetCurrentProcessId());
    for (auto process = reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(buffer.get());;) {
      if (process->UniqueProcessId == self)
        return process->NumberOfThreads;
      if (process->NextEntryOffset == 0)
        return 0;
      process = reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(reinterpret_cast<const std::byte*>(process) + process->NextEntryOffset);
    }
  }
}

unsigned test::HandleCount() {
  DWORD all = 0;
  GetProcessHandleCount(GetCurrentProcess(), &all);

  // Exclude Event handles: before Windows 8, contended critical sections lazily allocate and keep one.
  // Process handle values are small multiples of 4, so we can probe them directly.
  unsigned count = 0;
  const ULONG_PTR end = 4 * (static_cast<ULONG_PTR>(all) + 1024);
  for (ULONG_PTR value = 4, seen = 0; seen < all && value < end; value += 4) {
    alignas(OBJECT_TYPE_INFORMATION) std::byte buffer[sizeof(OBJECT_TYPE_INFORMATION) + 64 * sizeof(wchar_t)];
    if (!NT_SUCCESS(NtQueryObject(reinterpret_cast<HANDLE>(value), ObjectTypeInformation, buffer, sizeof(buffer), nullptr)))
      continue;
    ++seen;
    const auto& type = reinterpret_cast<const OBJECT_TYPE_INFORMATION*>(buffer)->TypeName;
    if (std::wstring_view{type.Buffer, type.Length / sizeof(wchar_t)} != L"Event")
      ++count;
  }
  return count;
}

Run::Run()
    : _event(CreateEventW(nullptr, FALSE, FALSE, nullptr))
    , session(_event) {
  EXPECT_TRUE(static_cast<bool>(session)) << "a session";
}

Run::~Run() {
  session.Close();
  CloseHandle(_event);
}

engine::ItemId Run::Submit(const nt::Path& path, const HashAlgorithm::Selection& algorithms, size_t content_limit) {
  ++_submissions;
  _idle = false;
  return session.Submit(path, {algorithms, content_limit});
}

bool Run::Wait(DWORD timeout) {
  for (const auto start = GetTickCount64();;) {
    if (Pump())
      return true;
    const auto elapsed = GetTickCount64() - start;
    if (elapsed >= timeout || WaitForSingleObject(_event, static_cast<DWORD>(timeout - elapsed)) != WAIT_OBJECT_0) {
      ADD_FAILURE() << "the session gets idle in time";
      return false;
    }
  }
}

bool Run::Pump() {
  for (auto more = true; more;) {
    more = session.Drain(_batch);
    for (const auto& event : _batch) {
      Note(event);
      // Ignore stale SessionIdle from before subsequent Submit() calls.
      if (const auto idle = std::get_if<engine::SessionIdle>(&event); idle && idle->submissions == _submissions)
        _idle = true;
      if (on_event)
        on_event(event);
    }
  }
  return _idle;
}

void Run::Note(const engine::Event& event) {
  if (const auto discovered = std::get_if<engine::FileDiscovered>(&event)) {
    if (!files.try_emplace(discovered->item, File{*discovered, 0, false, {}}).second)
      ++violations;
  } else if (const auto hashed = std::get_if<engine::BytesHashed>(&event)) {
    const auto file = files.find(hashed->item);
    if (file == files.end() || file->second.finished || hashed->bytes == 0)
      ++violations;
    else
      file->second.hashed += hashed->bytes;
  } else if (const auto finished = std::get_if<engine::FileFinished>(&event)) {
    const auto file = files.find(finished->item);
    if (file == files.end() || file->second.finished || file->second.hashed != finished->bytes) {
      ++violations;
    } else {
      file->second.finished = true;
      file->second.result = *finished;
    }
  } else if (const auto dir = std::get_if<engine::DirectoryEntered>(&event)) {
    entered.push_back(*dir);
  } else if (const auto path = std::get_if<engine::PathFailed>(&event)) {
    failed.push_back(*path);
  } else if (const auto idle = std::get_if<engine::SessionIdle>(&event)) {
    if (idle->submissions > _submissions)
      ++violations;
    if (idle->submissions == _submissions) {
      ++idles;
      if (!AllFinished())
        ++violations;
    }
  }
}

const Run::File* Run::Find(std::wstring_view ending) const {
  for (const auto& [item, file] : files)
    if (file.discovered.path.String().ends_with(ending))
      return &file;
  return nullptr;
}

size_t Run::Count(NTSTATUS status) const {
  return static_cast<size_t>(std::ranges::count_if(files, [&](const auto& file) {
    return file.second.finished && file.second.result.status == status;
  }));
}

bool Run::AllFinished() const {
  return std::ranges::all_of(files, [](const auto& file) { return file.second.finished; });
}

int wmain(int argc, wchar_t** argv) {
  if (argc == 4 && argv[1] == std::wstring_view{L"--end-while-hashing"})
    return EndWhileHashing(argv[2], argv[3]);

  testing::InitGoogleTest(&argc, argv);
  testing::AddGlobalTestEnvironment(new EngineEnds);
  return RUN_ALL_TESTS();
}
