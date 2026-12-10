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
#include <phnt_windows.h>

#include <phnt.h>

#include "NtFile.h"

#include <algorithm>

using namespace nt;

namespace {
  constexpr ULONG k_share_all = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

  constexpr ACCESS_MASK k_list_access = FILE_LIST_DIRECTORY | SYNCHRONIZE;
  constexpr ULONG k_list_options = FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT;

  NTSTATUS ToUnicodeString(std::wstring_view string, UNICODE_STRING& unicode_string) {
    if (string.size() > UNICODE_STRING_MAX_CHARS)
      return STATUS_NAME_TOO_LONG;
    unicode_string.Length = static_cast<USHORT>(string.size() * sizeof(wchar_t));
    unicode_string.MaximumLength = unicode_string.Length;
    unicode_string.Buffer = const_cast<wchar_t*>(string.data());
    return STATUS_SUCCESS;
  }

  // The name is a path if there is no root, and relative to the root otherwise
  NTSTATUS Open(HANDLE root, std::wstring_view name, ACCESS_MASK access, ULONG options, Handle& handle) {
    UNICODE_STRING unicode_name;
    if (const auto status = ToUnicodeString(name, unicode_name); !NT_SUCCESS(status))
      return status;

    OBJECT_ATTRIBUTES attributes{sizeof(attributes), root, &unicode_name, OBJ_CASE_INSENSITIVE, nullptr, nullptr};
    IO_STATUS_BLOCK io_status;
    HANDLE opened = nullptr;
    const auto status = NtOpenFile(&opened, access, &attributes, &io_status, k_share_all, options);
    handle.reset(NT_SUCCESS(status) ? opened : nullptr);
    return status;
  }

  uint64_t FileIdOf(const FILE_ID_FULL_DIR_INFORMATION& info) {
    return static_cast<uint64_t>(info.FileId.QuadPart);
  }

  uint64_t FileIdOf(const FILE_FULL_DIR_INFORMATION&) {
    return 0;
  }

  // Of the two kinds of entries that only differ in whether they have an id
  template <typename Info>
  NTSTATUS ReadEntriesOf(std::span<const std::byte> buffer, EntryCallback* callback, void* context) {
    constexpr auto header_size = offsetof(Info, FileName);
    const auto size = buffer.size();
    for (size_t offset = 0;;) {
      const auto at = buffer.data() + offset;
      if (size - offset < header_size || reinterpret_cast<uintptr_t>(at) % alignof(Info) != 0)
        return STATUS_INFO_LENGTH_MISMATCH;
      const auto info = reinterpret_cast<const Info*>(at);
      if (info->FileNameLength > size - offset - header_size)
        return STATUS_INFO_LENGTH_MISMATCH;

      Entry entry;
      entry.name = {info->FileName, info->FileNameLength / sizeof(wchar_t)};
      // No file is called so, and opening by such a name would get to something else than what is in here
      if (entry.name.empty() || entry.name.find(L'\\') != entry.name.npos)
        return STATUS_OBJECT_NAME_INVALID;
      entry.attributes = info->FileAttributes;
      // For a reparse point this field has the tag instead of the size
      if (info->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        entry.reparse_tag = info->EaSize;
      entry.size = static_cast<uint64_t>(std::max<LONGLONG>(info->EndOfFile.QuadPart, 0));
      entry.file_id = FileIdOf(*info);
      entry.creation_time = info->CreationTime.QuadPart;
      if (entry.name != L"." && entry.name != L"..")
        callback(context, entry);

      if (info->NextEntryOffset == 0)
        return STATUS_SUCCESS;
      // The next one is behind this one, and not in it
      if (info->NextEntryOffset > size - offset || info->NextEntryOffset < header_size + info->FileNameLength)
        return STATUS_INFO_LENGTH_MISMATCH;
      offset += info->NextEntryOffset;
    }
  }

  bool EqualNames(std::wstring_view a, std::wstring_view b) {
    UNICODE_STRING unicode_a;
    UNICODE_STRING unicode_b;
    return NT_SUCCESS(ToUnicodeString(a, unicode_a))
           && NT_SUCCESS(ToUnicodeString(b, unicode_b))
           && RtlEqualUnicodeString(&unicode_a, &unicode_b, TRUE);
  }
} // namespace

void HandleCloser::operator()(HANDLE handle) const {
  NtClose(handle);
}

Directory::Directory(Path path)
    : _path(std::move(path)) {
  Open(nullptr, _path.String(), k_list_access, k_list_options, _handle);
}

Directory::Directory(const Directory& parent, std::wstring_view name)
    : _path(parent._path / name) {
  if (parent._handle)
    Open(parent._handle.get(), name, k_list_access, k_list_options, _handle);
  else
    Open(nullptr, _path.String(), k_list_access, k_list_options, _handle);
}

std::wstring Directory::RealName(std::wstring_view name) const {
  std::wstring real{name};

  // The name is looked for as a pattern, which would find whatever comes first of what one with these matches
  if (!_handle || name.empty() || name.find_first_of(L"*?<>\"") != name.npos)
    return real;

  // On some file systems all that is ever looked for with a handle is what it was first asked for, so each name
  // takes a new one
  Handle search;
  if (!NT_SUCCESS(Open(_handle.get(), {}, k_list_access, k_list_options, search)))
    return real;

  UNICODE_STRING pattern;
  if (!NT_SUCCESS(ToUnicodeString(name, pattern)))
    return real;

  // More than the 255 characters that the names of the common file systems are limited to
  alignas(FILE_BOTH_DIR_INFORMATION) std::byte buffer[sizeof(FILE_BOTH_DIR_INFORMATION) + 512 * sizeof(wchar_t)];
  IO_STATUS_BLOCK io_status;
  const auto status = NtQueryDirectoryFile(
    search.get(),
    nullptr,
    nullptr,
    nullptr,
    &io_status,
    buffer,
    sizeof(buffer),
    FileBothDirectoryInformation,
    TRUE,
    &pattern,
    TRUE
  );
  if (!NT_SUCCESS(status))
    return real;

  constexpr auto header_size = offsetof(FILE_BOTH_DIR_INFORMATION, FileName);
  const auto size = std::min<size_t>(io_status.Information, sizeof(buffer));
  if (size < header_size)
    return real;

  const auto info = reinterpret_cast<const FILE_BOTH_DIR_INFORMATION*>(buffer);
  if (info->FileNameLength > size - header_size || static_cast<size_t>(info->ShortNameLength) > sizeof(info->ShortName))
    return real;

  // Only what is the file under one of its names is taken, whatever the file system made of the pattern
  const std::wstring_view found{info->FileName, info->FileNameLength / sizeof(wchar_t)};
  const std::wstring_view short_name{info->ShortName, static_cast<size_t>(info->ShortNameLength) / sizeof(wchar_t)};
  if (EqualNames(name, found) || EqualNames(name, short_name))
    real = found;
  return real;
}

NTSTATUS nt::ReadEntries(std::span<const std::byte> buffer, bool with_ids, EntryCallback* callback, void* context) {
  return with_ids
           ? ReadEntriesOf<FILE_ID_FULL_DIR_INFORMATION>(buffer, callback, context)
           : ReadEntriesOf<FILE_FULL_DIR_INFORMATION>(buffer, callback, context);
}

NTSTATUS nt::WriteFile(const Path& path, std::span<const std::byte> data) {
  UNICODE_STRING name;
  if (const auto status = ToUnicodeString(path.String(), name); !NT_SUCCESS(status))
    return status;

  OBJECT_ATTRIBUTES attributes{sizeof(attributes), nullptr, &name, OBJ_CASE_INSENSITIVE, nullptr, nullptr};
  IO_STATUS_BLOCK io_status;
  HANDLE created = nullptr;
  auto status = NtCreateFile(
    &created,
    FILE_GENERIC_WRITE,
    &attributes,
    &io_status,
    nullptr,
    FILE_ATTRIBUTE_NORMAL,
    0,
    FILE_OVERWRITE_IF,
    FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
    nullptr,
    0
  );
  if (!NT_SUCCESS(status))
    return status;
  const Handle file{created};

  // A write takes its size in 32 bits
  constexpr size_t k_max_write = 1 << 30;
  while (NT_SUCCESS(status) && !data.empty()) {
    const auto size = std::min(data.size(), k_max_write);
    status = NtWriteFile(
      file.get(),
      nullptr,
      nullptr,
      nullptr,
      &io_status,
      const_cast<std::byte*>(data.data()),
      static_cast<ULONG>(size),
      nullptr,
      nullptr
    );
    data = data.subspan(size);
  }
  return status;
}
