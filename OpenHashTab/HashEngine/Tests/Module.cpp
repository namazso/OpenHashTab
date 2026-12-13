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
#include <Windows.h>

#include <winternl.h>

#include <HashEngine.h>

#include <memory>

// Test DLL embedding its own HashEngine to test DLL unload and process exit mid-hash.
namespace {
  struct Hashing {
    HANDLE event{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    engine::Session session{event};
    std::vector<engine::Event> events;

    ~Hashing() {
      session.Close();
      CloseHandle(event);
    }
  };
} // namespace

extern "C" {
__declspec(dllexport) void* HashEngineTestStart(const wchar_t* win32_path);

// Waits for first BytesHashed (or SessionIdle if until_idle); returns finished count or -1 on timeout.
__declspec(dllexport) int HashEngineTestWait(void* started, bool until_idle);

__declspec(dllexport) void HashEngineTestEnd(void* started);
}

void* HashEngineTestStart(const wchar_t* win32_path) {
  nt::Path path;
  if (!NT_SUCCESS(nt::Path::FromWin32(win32_path, path)))
    return nullptr;
  HashAlgorithm::Selection algorithms{};
  algorithms[HashAlgorithm::Md5] = true;
  algorithms[HashAlgorithm::Sha256] = true;

  auto hashing = std::make_unique<Hashing>();
  if (!hashing->session || hashing->session.Submit(path, {algorithms, 0}) == 0)
    return nullptr;
  return hashing.release();
}

int HashEngineTestWait(void* started, bool until_idle) {
  const auto hashing = static_cast<Hashing*>(started);
  auto finished = 0;
  for (;;) {
    if (WaitForSingleObject(hashing->event, 60000) != WAIT_OBJECT_0)
      return -1;
    for (auto more = true; more;) {
      more = hashing->session.Drain(hashing->events);
      for (const auto& event : hashing->events) {
        if (const auto file = std::get_if<engine::FileFinished>(&event))
          finished += NT_SUCCESS(file->status);
        if (std::holds_alternative<engine::SessionIdle>(event) || (!until_idle && std::holds_alternative<engine::BytesHashed>(event)))
          return finished;
      }
    }
  }
}

void HashEngineTestEnd(void* started) {
  delete static_cast<Hashing*>(started);
}
