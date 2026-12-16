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

#include <HashEngine.h>
#include <Tuning.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

// CLI benchmark for measuring HashEngine throughput under custom tuning parameters.
namespace {
  constexpr auto k_usage = R"(Usage:
  HashEngineBenchmark [options] <path>...
      Hashes the files and directories, and tells how long it took.
  HashEngineBenchmark --make <directory> <files> <size> [<files per directory>]
      Makes that many files of that size to measure with, in directories below the one given.

Options:
  --algorithms <names>  Hash with these, like MD5,SHA-256. Without this it is MD5, SHA-1, SHA-256 and SHA-512.
  --all                 Hash with all algorithms
  --none                Hash with none, which is listing only
  --runs <count>        How often to measure, 3 unless given
  --sessions <count>    That many sessions at once, each with all of the paths
  --cold                Drop the files from the cache of the system before each run
  --block-size <bytes>  --blocks <count>  --read-ahead <count>  --inline-size <bytes>
  --concurrency <count> --spare-threads <count>
  --quantum <bytes>     --window <count>  --open-directories <count>
  --streams <count>     For devices of every kind
  --listings-first <0|1>
)";

  double Now() {
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) / static_cast<double>(frequency.QuadPart);
  }

  double ProcessorTime() {
    FILETIME creation;
    FILETIME exit;
    FILETIME kernel;
    FILETIME user;
    GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user);
    const auto ticks = [](const FILETIME& time) { return static_cast<uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime; };
    return static_cast<double>(ticks(kernel) + ticks(user)) / 1e7;
  }

  void MakeDirectories(const std::wstring& directory) {
    for (auto end = directory.find_first_of(L"\\/"); end != directory.npos; end = directory.find_first_of(L"\\/", end + 1))
      CreateDirectoryW(directory.substr(0, end).c_str(), nullptr);
    CreateDirectoryW(directory.c_str(), nullptr);
  }

  int Make(const std::wstring& directory, size_t files, size_t size, size_t per_directory) {
    std::mt19937_64 random{files * 31 + size}; // NOLINT(cert-msc51-cpp)
    std::vector<uint64_t> content((size + 7) / 8);
    for (size_t file = 0; file < files; ++file) {
      const auto in = directory + L"\\Directory " + std::to_wstring(file / per_directory);
      if (file % per_directory == 0)
        MakeDirectories(in);
      std::ranges::generate(content, [&] { return random(); });

      const auto path = in + L"\\File " + std::to_wstring(file) + L".bin";
      const auto handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
      if (handle == INVALID_HANDLE_VALUE) {
        std::printf("Can not make %ls\n", path.c_str());
        return 1;
      }
      // WriteFile takes a 32-bit length.
      for (size_t offset = 0; offset < size;) {
        const auto part = static_cast<DWORD>(std::min<size_t>(size - offset, 1 << 30));
        DWORD written = 0;
        if (!WriteFile(handle, reinterpret_cast<const char*>(content.data()) + offset, part, &written, nullptr) || written != part) {
          std::printf("Can not write %ls\n", path.c_str());
          CloseHandle(handle);
          return 1;
        }
        offset += part;
      }
      CloseHandle(handle);
    }
    return 0;
  }

  // Opening with FILE_FLAG_NO_BUFFERING asks the OS to drop the file from the system cache.
  void Drop(const std::wstring& path) {
    const auto handle = CreateFileW(
      path.c_str(),
      GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
      nullptr,
      OPEN_EXISTING,
      FILE_FLAG_NO_BUFFERING,
      nullptr
    );
    if (handle != INVALID_HANDLE_VALUE)
      CloseHandle(handle);
  }

  // Skips directory reparse points, matching the engine's directory traversal.
  void DropBelow(const std::wstring& directory) {
    WIN32_FIND_DATAW data;
    const auto find = FindFirstFileW((directory + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
      return;
    do {
      const std::wstring_view name = data.cFileName;
      if (name == L"." || name == L"..")
        continue;
      const auto child = directory + L"\\" + data.cFileName;
      if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        Drop(child);
      else if (!(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        DropBelow(child);
    } while (FindNextFileW(find, &data));
    FindClose(find);
  }

  void DropAll(const std::vector<std::wstring>& paths) {
    for (const auto& path : paths) {
      const auto attributes = GetFileAttributesW(path.c_str());
      if (attributes != INVALID_FILE_ATTRIBUTES && attributes & FILE_ATTRIBUTE_DIRECTORY)
        DropBelow(path);
      else
        Drop(path);
    }
  }

  struct Result {
    double seconds{};
    // Elapsed seconds to first FileFinished and last FileDiscovered.
    double first{};
    double discovered{};
    uint64_t bytes{};
    size_t files{};
    size_t failed{};
  };

  Result Run(const std::vector<nt::Path>& paths, const HashAlgorithm::Selection& algorithms, size_t sessions) {
    struct Session {
      HANDLE event{};
      engine::Session session;
      size_t submitted{};
      bool idle{};
    };

    Result result;
    std::vector<Session> all(sessions);
    std::vector<HANDLE> events;
    const auto start = Now();
    for (auto& one : all) {
      one.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
      one.session = engine::Session{one.event};
      events.push_back(one.event);
      for (const auto& path : paths) {
        one.session.Submit(path, {algorithms, 0});
        ++one.submitted;
      }
    }

    std::vector<engine::Event> batch;
    for (size_t idle = 0; idle < all.size();) {
      const auto signalled = WaitForMultipleObjects(static_cast<DWORD>(events.size()), events.data(), FALSE, INFINITE);
      auto& one = all[signalled - WAIT_OBJECT_0];
      while (one.session.Drain(batch, 4096) || !batch.empty()) {
        for (const auto& event : batch) {
          if (std::holds_alternative<engine::FileDiscovered>(event)) {
            result.discovered = Now() - start;
          } else if (const auto finished = std::get_if<engine::FileFinished>(&event)) {
            if (result.files++ == 0)
              result.first = Now() - start;
            result.bytes += finished->bytes;
            result.failed += !NT_SUCCESS(finished->status);
          } else if (std::holds_alternative<engine::PathFailed>(event)) {
            ++result.failed;
          } else if (const auto ended = std::get_if<engine::SessionIdle>(&event); ended && ended->submissions == one.submitted && !one.idle) {
            one.idle = true;
            ++idle;
          }
        }
        batch.clear();
      }
    }
    result.seconds = Now() - start;

    for (auto& one : all) {
      one.session.Close();
      CloseHandle(one.event);
    }
    return result;
  }

  bool ParseAlgorithms(std::wstring_view names, HashAlgorithm::Selection& algorithms) {
    algorithms.fill(false);
    while (!names.empty()) {
      const auto name = names.substr(0, names.find(L','));
      names.remove_prefix(std::min(name.size() + 1, names.size()));
      auto found = false;
      for (const auto& algorithm : HashAlgorithm::All()) {
        const std::string_view known = algorithm.name;
        if (std::ranges::equal(name, known, [](wchar_t a, char b) { return towupper(a) == towupper(static_cast<wchar_t>(b)); })) {
          algorithms[algorithm.id] = true;
          found = true;
        }
      }
      if (!found) {
        std::printf("No algorithm is called %.*ls\n", static_cast<int>(name.size()), name.data());
        return false;
      }
    }
    return true;
  }
} // namespace

int wmain(int argc, wchar_t** argv) {
  const std::vector<std::wstring_view> arguments{argv + 1, argv + argc};
  if (arguments.size() >= 4 && arguments[0] == L"--make") {
    const auto files = wcstoull(arguments[2].data(), nullptr, 10);
    const auto size = wcstoull(arguments[3].data(), nullptr, 10);
    const auto per_directory = arguments.size() > 4 ? wcstoull(arguments[4].data(), nullptr, 10) : 100;
    return Make(std::wstring{arguments[1]}, static_cast<size_t>(files), static_cast<size_t>(size), static_cast<size_t>(std::max<unsigned long long>(per_directory, 1)));
  }

  HashAlgorithm::Selection algorithms{};
  for (const auto id : {HashAlgorithm::Md5, HashAlgorithm::Sha1, HashAlgorithm::Sha256, HashAlgorithm::Sha512})
    algorithms[id] = true;
  auto tuning = engine::DefaultTuning();
  size_t runs = 3;
  size_t sessions = 1;
  auto cold = false;
  std::vector<std::wstring> win32_paths;
  std::vector<nt::Path> paths;

  for (size_t i = 0; i < arguments.size(); ++i) {
    const auto argument = arguments[i];
    const auto number = [&]() -> unsigned long long {
      return i + 1 < arguments.size() ? wcstoull(arguments[++i].data(), nullptr, 10) : 0;
    };
    if (argument == L"--algorithms") {
      if (i + 1 >= arguments.size() || !ParseAlgorithms(arguments[++i], algorithms))
        return 1;
    } else if (argument == L"--all") {
      algorithms.fill(true);
    } else if (argument == L"--none") {
      algorithms.fill(false);
    } else if (argument == L"--runs") {
      runs = std::max<size_t>(static_cast<size_t>(number()), 1);
    } else if (argument == L"--sessions") {
      sessions = std::clamp<size_t>(static_cast<size_t>(number()), 1, MAXIMUM_WAIT_OBJECTS);
    } else if (argument == L"--cold") {
      cold = true;
    } else if (argument == L"--block-size") {
      tuning.block_size = static_cast<size_t>(number());
    } else if (argument == L"--blocks") {
      tuning.blocks = static_cast<unsigned>(number());
    } else if (argument == L"--read-ahead") {
      tuning.read_ahead = static_cast<unsigned>(number());
    } else if (argument == L"--inline-size") {
      tuning.inline_size = static_cast<size_t>(number());
    } else if (argument == L"--concurrency") {
      tuning.concurrency = static_cast<unsigned>(number());
    } else if (argument == L"--spare-threads") {
      tuning.spare_threads = static_cast<unsigned>(number());
    } else if (argument == L"--quantum") {
      tuning.quantum = number();
    } else if (argument == L"--window") {
      tuning.discovery_window = static_cast<unsigned>(number());
    } else if (argument == L"--open-directories") {
      tuning.open_directories = static_cast<unsigned>(number());
    } else if (argument == L"--streams") {
      const auto streams = static_cast<unsigned>(number());
      for (auto& limits : tuning.devices)
        limits.streams = streams;
    } else if (argument == L"--listings-first") {
      const auto first = number() != 0;
      for (auto& limits : tuning.devices)
        limits.listings_first = first;
    } else if (argument.starts_with(L"--")) {
      std::printf("%s", k_usage);
      return 1;
    } else {
      nt::Path path;
      if (!NT_SUCCESS(nt::Path::FromWin32(argument, path))) {
        std::printf("Not a path: %ls\n", argument.data());
        return 1;
      }
      win32_paths.emplace_back(argument);
      paths.push_back(std::move(path));
    }
  }
  if (paths.empty()) {
    std::printf("%s", k_usage);
    return 1;
  }
  if (!engine::SetTuning(tuning)) {
    std::printf("There is an engine already\n");
    return 1;
  }

  std::vector<double> rates;
  for (size_t run = 0; run < runs; ++run) {
    if (cold)
      DropAll(win32_paths);
    const auto before = engine::GetStatistics();
    const auto processor_before = ProcessorTime();
    const auto result = Run(paths, algorithms, sessions);
    const auto processor = ProcessorTime() - processor_before;
    const auto after = engine::GetStatistics();
    const auto megabytes = static_cast<double>(result.bytes) / (1 << 20);
    rates.push_back(megabytes / result.seconds);
    std::printf(
      "%8.3f s  %7.2f s of processor time  %9.1f MB/s  %8.0f files/s  %zu files  %.1f MB  %zu failed  first after %.3f s  "
      "all discovered after %.3f s  %llu opens  %llu queries  %llu reads, %llu of them over at once\n",
      result.seconds,
      processor,
      megabytes / result.seconds,
      static_cast<double>(result.files) / result.seconds,
      result.files,
      megabytes,
      result.failed,
      result.first,
      result.discovered,
      after.opens - before.opens,
      after.queries - before.queries,
      after.reads - before.reads,
      after.immediate - before.immediate
    );
    std::fflush(stdout);
  }

  std::ranges::sort(rates);
  std::printf("median %.1f MB/s, best %.1f MB/s\n", rates[rates.size() / 2], rates.back());
  return 0;
}
