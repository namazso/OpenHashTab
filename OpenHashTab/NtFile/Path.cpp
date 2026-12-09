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
  // The directory of the object manager that has the drives and the other devices of Win32 in it
  constexpr std::wstring_view k_prefix = L"\\??\\";

  // The device that the shares of all servers are under
  constexpr std::wstring_view k_unc = L"UNC";

  constexpr std::wstring_view k_win32_verbatim = L"\\\\?\\";
  constexpr std::wstring_view k_win32_device = L"\\\\.\\";

  bool IsUnc(std::wstring_view device_path) {
    return device_path.size() >= k_unc.size()
           && _wcsnicmp(device_path.data(), k_unc.data(), k_unc.size()) == 0
           && (device_path.size() == k_unc.size() || device_path[k_unc.size()] == L'\\');
  }

  // Takes the first name off the path, with the backslash after it
  std::wstring_view TakeName(std::wstring_view& path) {
    const auto size = std::min(path.find(L'\\'), path.size());
    const auto name = path.substr(0, size);
    path.remove_prefix(std::min(size + 1, path.size()));
    return name;
  }

  bool IsName(std::wstring_view name) {
    return !name.empty() && name != L"." && name != L"..";
  }

  // The path as Win32 has it once all that is relative in it is resolved. Unlike opening a file by a path, this
  // works for one of any length without the process or the system having to allow for long paths.
  NTSTATUS GetFullPath(std::wstring_view win32, std::wstring& full) {
    // ntdll takes the path to end at the first of these
    if (win32.find(L'\0') != win32.npos)
      return STATUS_OBJECT_NAME_INVALID;
    if (win32.size() > UNICODE_STRING_MAX_CHARS)
      return STATUS_NAME_TOO_LONG;

    const std::wstring input{win32};
    std::wstring buffer(input.size() + MAX_PATH, L'\0');
    for (;;) {
      const auto capacity = static_cast<ULONG>((buffer.size() + 1) * sizeof(wchar_t));
      ULONG size = 0;
      const auto status = RtlGetFullPathName_UEx(input.c_str(), capacity, buffer.data(), nullptr, &size);
      if (!NT_SUCCESS(status))
        return status;

      // The size is without the terminator if the path fit, and with it if it did not
      const auto fit = size < capacity;
      buffer.resize(size / sizeof(wchar_t));
      if (fit)
        break;
    }
    full = std::move(buffer);
    return STATUS_SUCCESS;
  }
} // namespace

NTSTATUS Path::FromDevicePath(std::wstring_view device_path, Path& path) {
  if (device_path.find(L'\0') != device_path.npos)
    return STATUS_OBJECT_NAME_INVALID;

  Path result;
  result._path = k_prefix;

  // The volume is one name, or three for a share: UNC, the server and the share
  const auto unc = IsUnc(device_path);
  for (auto names = unc ? 3 : 1; names && !device_path.empty(); --names) {
    const auto name = TakeName(device_path);
    if (!IsName(name))
      return STATUS_OBJECT_NAME_INVALID;
    result._path += name;
    result._path += L'\\';
  }
  if (result._path.size() == k_prefix.size())
    return STATUS_OBJECT_NAME_INVALID;
  result._root_size = result._path.size();

  // Paths are compared as they are written, so what is not told apart by its case is written in one
  if (unc)
    result._path.replace(k_prefix.size(), k_unc.size(), k_unc);
  else if (result._root_size == k_prefix.size() + 3 && result._path[k_prefix.size() + 1] == L':')
    result._path[k_prefix.size()] = RtlUpcaseUnicodeChar(result._path[k_prefix.size()]);

  while (!device_path.empty()) {
    const auto name = TakeName(device_path);
    if (!IsName(name))
      return STATUS_OBJECT_NAME_INVALID;
    result.Append(name);
  }

  path = std::move(result);
  return STATUS_SUCCESS;
}

NTSTATUS Path::FromWin32(std::wstring_view win32, Path& path) {
  // This prefix is how Win32 is told to not touch a path
  if (win32.starts_with(k_win32_verbatim))
    return FromDevicePath(win32.substr(k_win32_verbatim.size()), path);

  std::wstring full;
  if (const auto status = GetFullPath(win32, full); !NT_SUCCESS(status))
    return status;

  const std::wstring_view view = full;
  if (view.starts_with(k_win32_verbatim) || view.starts_with(k_win32_device))
    return FromDevicePath(view.substr(k_win32_device.size()), path);
  if (view.starts_with(L"\\\\"))
    return FromDevicePath(std::wstring{k_unc} + std::wstring{view.substr(1)}, path);
  return FromDevicePath(view, path);
}

NTSTATUS Path::Resolve(std::wstring_view name, Path& path) const {
  if (IsEmpty() || name.empty() || name.find(L'\0') != name.npos)
    return STATUS_OBJECT_NAME_INVALID;

  // Where the names in it start from
  auto result = *this;

  // What kind of path it is shows in no more than this of it
  const std::wstring start{name.substr(0, 4)};
  const auto type = RtlDetermineDosPathNameType_U(start.c_str());
  if (type == RtlPathTypeRooted) {
    result._path.resize(_root_size);
  } else if (type == RtlPathTypeDriveAbsolute || type == RtlPathTypeDriveRelative) {
    // Win32 has a current directory for each drive. This directory is the one of its drive, and the others are
    // at their root, as they are for a process that was never elsewhere on them.
    const auto on_drive = _root_size == k_prefix.size() + 3
                          && _path[k_prefix.size() + 1] == L':'
                          && _path[k_prefix.size()] == RtlUpcaseUnicodeChar(name[0]);
    if (type == RtlPathTypeDriveAbsolute || !on_drive)
      if (const auto status = FromDevicePath(name.substr(0, 2), result); !NT_SUCCESS(status))
        return status;
    name.remove_prefix(2);
  } else if (type != RtlPathTypeRelative) {
    return FromWin32(name, path);
  }

  while (!name.empty()) {
    const auto size = std::min(name.find_first_of(L"\\/"), name.size());
    const auto part = name.substr(0, size);
    name.remove_prefix(std::min(size + 1, name.size()));
    if (part == L"..")
      result.Pop();
    else if (IsName(part))
      result.Append(part);
  }

  // What is left of what Win32 does to a path is dropping dots and blanks at the end of names. It does so for
  // this form of a path too, but does not take a name like NUL in it for the device.
  return FromWin32(std::wstring{k_win32_device} + result._path.substr(k_prefix.size()), path);
}

std::wstring Path::ToWin32() const {
  if (IsEmpty())
    return {};

  const auto device_path = std::wstring_view{_path}.substr(k_prefix.size());
  if (_root_size == k_prefix.size() + 3 && device_path[1] == L':')
    return std::wstring{device_path};
  if (IsUnc(device_path))
    return L"\\" + std::wstring{device_path.substr(k_unc.size())};
  return std::wstring{k_win32_verbatim} + std::wstring{device_path};
}

void Path::Append(std::wstring_view name) {
  if (!IsRoot())
    _path += L'\\';
  _path += name;
}

void Path::Pop() {
  if (!IsRoot())
    _path.resize(std::max(_path.rfind(L'\\'), _root_size));
}

Path Path::Root() const {
  Path root;
  root._path = _path.substr(0, _root_size);
  root._root_size = _root_size;
  return root;
}

Path Path::Parent() const {
  auto parent = *this;
  parent.Pop();
  return parent;
}

std::wstring_view Path::Name() const {
  if (IsRoot())
    return {};
  return std::wstring_view{_path}.substr(_path.rfind(L'\\') + 1);
}

Path Path::operator/(std::wstring_view name) const {
  auto path = *this;
  path.Append(name);
  return path;
}

Path& Path::operator/=(std::wstring_view name) {
  Append(name);
  return *this;
}

std::optional<std::wstring_view> Path::RelativeTo(const Path& directory) const {
  const std::wstring_view path = _path;
  const std::wstring_view base = directory._path;
  if (base.empty() || path.size() <= base.size() || !path.starts_with(base))
    return std::nullopt;
  if (directory.IsRoot())
    return path.substr(base.size());
  // Else this may be next to the directory, with a name that the one of the directory is the start of
  if (path[base.size()] != L'\\')
    return std::nullopt;
  return path.substr(base.size() + 1);
}
