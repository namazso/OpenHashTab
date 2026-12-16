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

#include <bit>
#include <cstdio>
#include <memory>

using namespace test;

// Verifies undocumented NT IOCP completion semantics that HashEngine relies on.
namespace {
  // Sentinel values to verify the kernel leaves IO_STATUS_BLOCK untouched on immediate error.
  constexpr NTSTATUS k_untouched_status = 0x11111111;
  constexpr ULONG_PTR k_untouched_size = 0x22222222;

  constexpr ULONG k_share_all = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

  struct Port {
    HANDLE handle{};

    Port() { EXPECT_STATUS_EQ(NtCreateIoCompletion(&handle, IO_COMPLETION_ALL_ACCESS, nullptr, 0), STATUS_SUCCESS) << "a port"; }

    ~Port() { NtClose(handle); }

    std::vector<FILE_IO_COMPLETION_INFORMATION> Take(LONGLONG milliseconds) const {
      std::vector<FILE_IO_COMPLETION_INFORMATION> packets;
      for (;;) {
        FILE_IO_COMPLETION_INFORMATION packet{};
        ULONG count = 0;
        LARGE_INTEGER timeout;
        timeout.QuadPart = -10000 * milliseconds;
        if (NtRemoveIoCompletionEx(handle, &packet, 1, &count, &timeout, FALSE) != STATUS_SUCCESS || count == 0)
          return packets;
        packets.push_back(packet);
        // Short follow-up timeout to catch unexpected extra packets.
        milliseconds = 50;
      }
    }

    // Binds handle to IOCP; enables skip-on-success unless also_immediate is true.
    void Bind(HANDLE file, bool also_immediate = false) const {
      IO_STATUS_BLOCK io_status;
      FILE_COMPLETION_INFORMATION completion{handle, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(1))};
      EXPECT_STATUS_EQ(NtSetInformationFile(file, &io_status, &completion, sizeof(completion), FileCompletionInformation), STATUS_SUCCESS) << "binding to the port";
      if (also_immediate)
        return;
      FILE_IO_COMPLETION_NOTIFICATION_INFORMATION notification{FILE_SKIP_COMPLETION_PORT_ON_SUCCESS | FILE_SKIP_SET_EVENT_ON_HANDLE};
      const auto status = NtSetInformationFile(file, &io_status, &notification, sizeof(notification), FileIoCompletionNotificationInformation);
      EXPECT_STATUS_EQ(status, STATUS_SUCCESS) << "asking the port to not tell of what is over at once";
    }
  };

  nt::Handle Open(const nt::Path& path, ULONG options) {
    UNICODE_STRING name;
    RtlInitUnicodeString(&name, path.String().c_str());
    OBJECT_ATTRIBUTES attributes{sizeof(attributes), nullptr, &name, OBJ_CASE_INSENSITIVE, nullptr, nullptr};
    IO_STATUS_BLOCK io_status;
    nt::Handle opened;
    EXPECT_STATUS_EQ(NtOpenFile(std::out_ptr(opened), FILE_READ_DATA | FILE_READ_ATTRIBUTES, &attributes, &io_status, k_share_all, options), STATUS_SUCCESS) << "opening";
    return opened;
  }

  struct Outcome {
    NTSTATUS returned{};
    NTSTATUS status{};
    ULONG_PTR size{};
    bool told{};
  };

  // Engine invariants: IOCP notifies iff STATUS_PENDING; immediate errors leave io_status untouched.
  Outcome Finish(const char* what, const Port& port, NTSTATUS returned, const IO_STATUS_BLOCK& io_status, void* context) {
    Outcome outcome;
    outcome.returned = returned;
    const auto packets = port.Take(returned == STATUS_PENDING ? 10000 : 200);
    outcome.told = !packets.empty();
    EXPECT_EQ(packets.size(), (returned == STATUS_PENDING ? 1u : 0u)) << what;
    if (returned == STATUS_PENDING) {
      if (!packets.empty()) {
        EXPECT_EQ(packets.front().ApcContext, context) << what;
        outcome.status = packets.front().IoStatusBlock.Status;
        outcome.size = packets.front().IoStatusBlock.Information;
      }
    } else if (NT_ERROR(returned)) {
      EXPECT_TRUE(io_status.Status == k_untouched_status && io_status.Information == k_untouched_size) << what;
      outcome.status = returned;
    } else {
      EXPECT_STATUS_EQ(io_status.Status, returned) << what;
      outcome.status = returned;
      outcome.size = io_status.Information;
    }
    return outcome;
  }

  Outcome Read(const char* what, const Port& port, HANDLE file, LONGLONG offset, void* buffer, ULONG size) {
    IO_STATUS_BLOCK io_status;
    io_status.Status = k_untouched_status;
    io_status.Information = k_untouched_size;
    LARGE_INTEGER position;
    position.QuadPart = offset;
    const auto returned = NtReadFile(file, nullptr, nullptr, &io_status, &io_status, buffer, size, &position, nullptr);
    return Finish(what, port, returned, io_status, &io_status);
  }

  Outcome Query(
    const char* what,
    const Port& port,
    HANDLE directory,
    void* buffer,
    ULONG size,
    bool restart,
    FILE_INFORMATION_CLASS kind = FileIdFullDirectoryInformation,
    PUNICODE_STRING pattern = nullptr
  ) {
    IO_STATUS_BLOCK io_status;
    io_status.Status = k_untouched_status;
    io_status.Information = k_untouched_size;
    const auto returned = NtQueryDirectoryFile(directory, nullptr, nullptr, &io_status, &io_status, buffer, size, kind, FALSE, pattern, restart);
    return Finish(what, port, returned, io_status, &io_status);
  }

  // Logs deviations from Windows build 26100 (informational; the engine handles both paths).
  void Observed(const char* what, const Outcome& outcome) {
    if (!outcome.told)
      std::printf("Not as it was when the engine was written: %s was over at once\n", what);
  }

  TEST(Port, Files) {
    const Scratch scratch;
    const auto content = Content(100000, 1);
    scratch.MakeFile(L"File.bin", content);
    scratch.MakeFile(L"Empty.bin");

    const Port port;
    std::string buffer(65536, '\0');
    {
      const auto file = Open(scratch.Path(L"File.bin"), FILE_NON_DIRECTORY_FILE | FILE_SEQUENTIAL_ONLY);
      port.Bind(file.get());

      auto outcome = Read("read: told of if it was not over", port, file.get(), 0, buffer.data(), 65536);
      EXPECT_STATUS_EQ(outcome.status, STATUS_SUCCESS) << "read: status";
      EXPECT_TRUE(outcome.size == 65536 && content.starts_with(buffer)) << "read: all that was asked for";

      outcome = Read("read up to the end: told of if it was not over", port, file.get(), 65536, buffer.data(), 65536);
      EXPECT_STATUS_EQ(outcome.status, STATUS_SUCCESS) << "read up to the end: status";
      EXPECT_EQ(outcome.size, content.size() - 65536) << "read up to the end: what there is";

      outcome = Read("read at the end: told of if it was not over", port, file.get(), static_cast<LONGLONG>(content.size()), buffer.data(), 65536);
      EXPECT_STATUS_EQ(outcome.status, STATUS_END_OF_FILE) << "read at the end: status";
      Observed("a read at the end of a file", outcome);

      outcome = Read("read before the start: not told of", port, file.get(), -5, buffer.data(), 65536);
      EXPECT_STATUS_EQ(outcome.returned, STATUS_INVALID_PARAMETER) << "read before the start: status";
    }
    {
      const auto file = Open(scratch.Path(L"Empty.bin"), FILE_NON_DIRECTORY_FILE | FILE_SEQUENTIAL_ONLY);
      port.Bind(file.get());
      const auto outcome = Read("read of an empty file: told of if it was not over", port, file.get(), 0, buffer.data(), 65536);
      EXPECT_STATUS_EQ(outcome.status, STATUS_END_OF_FILE) << "read of an empty file: status";
    }
  }

  TEST(Port, Directories) {
    const Scratch scratch;
    scratch.MakeFile(L"A file with a name that takes some room.txt");
    scratch.MakeDirectory(L"Empty");

    const Port port;
    alignas(8) std::byte buffer[4096];
    {
      // Matches Root::Probe(), which opens without FILE_DIRECTORY_FILE.
      const auto directory = Open(scratch.Path(), FILE_SEQUENTIAL_ONLY);
      port.Bind(directory.get());

      auto outcome = Query("query: told of if it was not over", port, directory.get(), buffer, sizeof(buffer), true);
      EXPECT_STATUS_EQ(outcome.status, STATUS_SUCCESS) << "query: status";
      EXPECT_TRUE(outcome.size >= offsetof(FILE_ID_FULL_DIR_INFORMATION, FileName) && outcome.size <= sizeof(buffer)) << "query: entries";

      outcome = Query("query at the end: told of if it was not over", port, directory.get(), buffer, sizeof(buffer), false);
      EXPECT_STATUS_EQ(outcome.status, STATUS_NO_MORE_FILES) << "query at the end: status";
      Observed("a query at the end of a directory", outcome);

      // Buffer fits header but not the filename. Open a fresh handle because Windows 7 reuses the first query's pattern.
      const auto narrow = Open(scratch.Path(), FILE_SEQUENTIAL_ONLY);
      port.Bind(narrow.get());
      UNICODE_STRING pattern;
      RtlInitUnicodeString(&pattern, L"A file with a name that takes some room.txt");
      outcome = Query("query without room: told of if it was not over", port, narrow.get(), buffer, sizeof(FILE_ID_FULL_DIR_INFORMATION), true, FileIdFullDirectoryInformation, &pattern);
      EXPECT_STATUS_EQ(outcome.status, STATUS_BUFFER_OVERFLOW) << "query without room: status";
      Observed("a query without room for the name", outcome);

      outcome = Query("query without room for anything: not told of", port, directory.get(), buffer, 8, true);
      EXPECT_STATUS_EQ(outcome.returned, STATUS_INFO_LENGTH_MISMATCH) << "query without room for anything: status";

      const auto unknown = static_cast<FILE_INFORMATION_CLASS>((1u << std::bit_width(static_cast<unsigned>(FileMaximumInformation))) - 1);
      outcome = Query("query for what there is not: not told of", port, directory.get(), buffer, sizeof(buffer), true, unknown);
      // Exact error code differs between native kernel and WoW64.
      EXPECT_TRUE(NT_ERROR(outcome.returned)) << "query for what there is not: fails";
    }
    {
      const auto directory = Open(scratch.Path(L"Empty"), FILE_DIRECTORY_FILE);
      port.Bind(directory.get());
      // Empty NTFS directories still return "." and ".." entries.
      auto outcome = Query("query of an empty directory: told of if it was not over", port, directory.get(), buffer, sizeof(buffer), true);
      EXPECT_STATUS_EQ(outcome.status, STATUS_SUCCESS) << "query of an empty directory: status";
      outcome = Query("query of an empty directory at the end: told of if it was not over", port, directory.get(), buffer, sizeof(buffer), false);
      EXPECT_STATUS_EQ(outcome.status, STATUS_NO_MORE_FILES) << "query of an empty directory at the end: status";
    }
  }

  DWORD WINAPI ReadAndLeave(void* parameter) {
    const auto arguments = static_cast<void**>(parameter);
    static char buffer[16];
    LARGE_INTEGER position{};
    const auto io_status = static_cast<IO_STATUS_BLOCK*>(arguments[1]);
    return static_cast<DWORD>(NtReadFile(arguments[0], nullptr, nullptr, io_status, io_status, buffer, sizeof(buffer), &position, nullptr));
  }

  // Named pipes let us deterministically trigger both immediate and pending async reads.
  TEST(Port, Pipes) {
    const auto name = L"\\\\.\\pipe\\HashEngineTests-Port-" + std::to_wstring(GetCurrentProcessId());
    const auto make = [&](HANDLE& server, HANDLE& client) {
      server = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE, PIPE_UNLIMITED_INSTANCES, 4096, 4096, 0, nullptr);
      client = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
      EXPECT_TRUE(server != INVALID_HANDLE_VALUE && client != INVALID_HANDLE_VALUE) << "a pipe";
    };
    const auto write = [](HANDLE pipe, std::string_view data) {
      OVERLAPPED overlapped{};
      DWORD written = 0;
      if (!::WriteFile(pipe, data.data(), static_cast<DWORD>(data.size()), &written, &overlapped) && GetLastError() == ERROR_IO_PENDING)
        GetOverlappedResult(pipe, &overlapped, &written, TRUE);
      EXPECT_EQ(written, data.size()) << "writing to a pipe";
    };

    char buffer[16];
    {
      const Port port;
      HANDLE server;
      HANDLE client;
      make(server, client);
      port.Bind(client);
      write(server, "abc");
      const auto outcome = Read("read that is over at once: not told of", port, client, 0, buffer, sizeof(buffer));
      EXPECT_STATUS_EQ(outcome.returned, STATUS_SUCCESS) << "read that is over at once: returned";
      EXPECT_TRUE((outcome.size == 3 && std::string_view{buffer, 3} == "abc")) << "read that is over at once: what there is";
      CloseHandle(client);
      CloseHandle(server);
    }
    {
      // Without skip-on-success, even synchronous completions still post to the IOCP.
      const Port port;
      HANDLE server;
      HANDLE client;
      make(server, client);
      port.Bind(client, true);
      write(server, "abc");
      IO_STATUS_BLOCK io_status{};
      LARGE_INTEGER position{};
      EXPECT_STATUS_EQ(NtReadFile(client, nullptr, nullptr, &io_status, &io_status, buffer, sizeof(buffer), &position, nullptr), STATUS_SUCCESS) << "read that is over at once, told of: returned";
      const auto packets = port.Take(2000);
      EXPECT_TRUE(packets.size() == 1 && packets.front().IoStatusBlock.Information == 3) << "read that is over at once, told of: by the port";
      CloseHandle(client);
      CloseHandle(server);
    }
    {
      // Cancelled in-flight reads must still deliver a STATUS_CANCELLED completion packet.
      const Port port;
      HANDLE server;
      HANDLE client;
      make(server, client);
      port.Bind(client);
      IO_STATUS_BLOCK io_status{};
      LARGE_INTEGER position{};
      EXPECT_STATUS_EQ(NtReadFile(client, nullptr, nullptr, &io_status, &io_status, buffer, sizeof(buffer), &position, nullptr), STATUS_PENDING) << "read of nothing: returned";
      EXPECT_TRUE(port.Take(100).empty()) << "read of nothing: in flight";
      IO_STATUS_BLOCK cancel_status;
      EXPECT_STATUS_EQ(NtCancelIoFileEx(client, &io_status, &cancel_status), STATUS_SUCCESS) << "cancel";
      const auto packets = port.Take(10000);
      EXPECT_TRUE(packets.size() == 1 && packets.front().ApcContext == &io_status) << "cancelled read: told of";
      if (!packets.empty())
        EXPECT_STATUS_EQ(packets.front().IoStatusBlock.Status, STATUS_CANCELLED) << "cancelled read: status";
      EXPECT_STATUS_EQ(NtCancelIoFileEx(client, &io_status, &cancel_status), STATUS_NOT_FOUND) << "cancel of nothing";
      CloseHandle(client);
      CloseHandle(server);
    }
    {
      // Pending I/O bound to an IOCP survives the issuing thread exiting.
      const Port port;
      HANDLE server;
      HANDLE client;
      make(server, client);
      port.Bind(client);
      static IO_STATUS_BLOCK io_status;
      void* arguments[] = {client, &io_status};
      const auto thread = CreateThread(nullptr, 0, &ReadAndLeave, arguments, 0, nullptr);
      WaitForSingleObject(thread, INFINITE);
      DWORD returned = 0;
      GetExitCodeThread(thread, &returned);
      CloseHandle(thread);
      EXPECT_STATUS_EQ(static_cast<NTSTATUS>(returned), STATUS_PENDING) << "read by a thread that is gone: returned";
      EXPECT_TRUE(port.Take(100).empty()) << "read by a thread that is gone: in flight";
      write(server, "xyz");
      const auto packets = port.Take(10000);
      EXPECT_TRUE(packets.size() == 1 && packets.front().IoStatusBlock.Information == 3) << "read by a thread that is gone: told of";
      if (!packets.empty())
        EXPECT_STATUS_EQ(packets.front().IoStatusBlock.Status, STATUS_SUCCESS) << "read by a thread that is gone: status";
      CloseHandle(client);
      CloseHandle(server);
    }
  }

  // Wake packets are identified by a null completion key.
  TEST(Port, Wake) {
    const Port port;
    EXPECT_STATUS_EQ(NtSetIoCompletion(port.handle, nullptr, nullptr, STATUS_SUCCESS, 0), STATUS_SUCCESS) << "posting";
    const auto packets = port.Take(1000);
    EXPECT_TRUE(packets.size() == 1 && !packets.front().KeyContext && !packets.front().ApcContext) << "posted packet";
  }
} // namespace
