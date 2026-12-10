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
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>

using namespace test;

namespace {
  // Some tests check on several threads
  std::atomic<int> s_checks;
  std::atomic<int> s_failures;

  // What the engine of the tests goes by right now
  engine::Tuning s_tuning = engine::DefaultTuning();

  constexpr std::wstring_view k_verbatim = L"\\\\?\\";

  std::string ToUtf8(std::wstring_view wide) {
    const auto size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), size, nullptr, nullptr);
    return utf8;
  }

  void Fail(const char* what, const std::string& why) {
    ++s_failures;
    std::printf("FAILED %s\n%s\n", what, why.c_str());
    std::fflush(stdout);
  }

  // Links are removed instead of what they lead to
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

} // namespace

bool test::Eventually(const std::function<bool()>& done, DWORD timeout) {
  for (const auto start = GetTickCount64(); !done();) {
    if (GetTickCount64() - start > timeout)
      return false;
    Sleep(2);
  }
  return true;
}

void test::Check(const char* what, bool condition) {
  ++s_checks;
  if (!condition)
    Fail(what, "    is not so");
}

void test::Equal(const char* what, std::wstring_view got, std::wstring_view wanted) {
  ++s_checks;
  if (got != wanted)
    Fail(what, "    wanted [" + ToUtf8(wanted) + "]\n    got    [" + ToUtf8(got) + "]");
}

void test::Equal(const char* what, NTSTATUS got, NTSTATUS wanted) {
  ++s_checks;
  if (got == wanted)
    return;
  char why[64];
  std::snprintf(why, sizeof(why), "    wanted %08lX\n    got    %08lX", static_cast<ULONG>(wanted), static_cast<ULONG>(got));
  Fail(what, why);
}

void test::Equal(const char* what, uint64_t got, uint64_t wanted) {
  ++s_checks;
  if (got == wanted)
    return;
  char why[96];
  std::snprintf(why, sizeof(why), "    wanted %llu\n    got    %llu", wanted, got);
  Fail(what, why);
}

Scratch::Scratch() {
  // The directory for temporary files may be given by its short names, which would not be the names that the
  // file system has for what is made in it
  wchar_t temp[MAX_PATH + 1];
  wchar_t temp_long[MAX_PATH + 1];
  if (!GetTempPathW(MAX_PATH + 1, temp) || !GetLongPathNameW(temp, temp_long, MAX_PATH + 1)) {
    std::printf("No directory for temporary files\n");
    std::exit(1);
  }
  _win32 = temp_long + (L"HashEngineTests-" + std::to_wstring(GetCurrentProcessId()));
  Remove(Win32());
  if (!CreateDirectoryW(Win32().c_str(), nullptr)) {
    std::printf("Can not make %s\n", ToUtf8(_win32).c_str());
    std::exit(1);
  }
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
  Check("the path of a scratch file", NT_SUCCESS(nt::Path::FromWin32(Win32(name), path)));
  return path;
}

nt::Path Scratch::Resolved(std::wstring_view name) const {
  nt::Path path;
  Check("the path of a scratch file", NT_SUCCESS(nt::Path::FromWin32(_win32 + L'\\' + std::wstring{name}, path)));
  return path;
}

void Scratch::MakeDirectory(std::wstring_view name) const {
  Check("making a directory", CreateDirectoryW(Win32(name).c_str(), nullptr) != 0);
}

void Scratch::MakeFile(std::wstring_view name, std::string_view content) const {
  const auto file = CreateFileW(Win32(name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  Check("making a file", file != INVALID_HANDLE_VALUE);
  if (file == INVALID_HANDLE_VALUE)
    return;
  // A write takes its size in 32 bits
  for (size_t offset = 0; offset < content.size();) {
    const auto size = static_cast<DWORD>(std::min<size_t>(content.size() - offset, 1 << 30));
    DWORD written = 0;
    if (!::WriteFile(file, content.data() + offset, size, &written, nullptr) || written != size) {
      Check("writing a file", false);
      break;
    }
    offset += size;
  }
  CloseHandle(file);
}

bool Scratch::MakeLink(std::wstring_view name, std::wstring_view target, const wchar_t* kind) const {
  // mklink is a part of cmd, which takes no \\?\ paths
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
  Check("the engine ends once nothing uses it", set);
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
  DWORD count = 0;
  GetProcessHandleCount(GetCurrentProcess(), &count);
  return count;
}

Run::Run()
    : _event(CreateEventW(nullptr, FALSE, FALSE, nullptr))
    , session(_event) {
  Check("a session", static_cast<bool>(session));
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
      Check("the session gets idle in time", false);
      return false;
    }
  }
}

bool Run::Pump() {
  for (auto more = true; more;) {
    more = session.Drain(_batch);
    for (const auto& event : _batch) {
      Note(event);
      // What is submitted on an event is not covered by an idle from before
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
      // Nothing is left to do then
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

  TestPort();
  TestHashing();
  TestListing();
  TestSessions();
  TestWorkers();
  TestModule();
  Check("the engine ends at the end", WaitForEngineToEnd());
  std::printf("%d checks, %d failed\n", s_checks.load(), s_failures.load());
  return s_failures ? 1 : 0;
}
