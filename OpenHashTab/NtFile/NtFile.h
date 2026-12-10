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
#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

// The one type of the native API that is needed to use this. Its headers are kept out of here, as phnt does not
// compile where _WIN32_WINNT is set to a Windows older than the SDK, which those who use this may do.
typedef _Return_type_success_(return >= 0) LONG NTSTATUS;

// Files by the paths and the calls of the kernel. Unlike those of Win32, the paths have one form, no limit of
// MAX_PATH, and nothing in them is reinterpreted on the way. Paths of other kinds become NT paths where they come
// in, and Win32 paths again where they are shown.
namespace nt {
  struct HandleCloser {
    static void operator()(HANDLE handle);
  };

  using Handle = std::unique_ptr<void, HandleCloser>;

  // An absolute path like \??\C:\Windows\notepad.exe or \??\UNC\server\share\file. It starts with a volume and the
  // backslash of its root directory. The names after that have one backslash between them and none at the end,
  // and none of them is . or .. either.
  //
  // Paths compare as they are written. Those of what exists are the same for the same file once the names in them
  // are the ones their directories have, see Directory::RealName.
  class Path {
    std::wstring _path;
    // Of the volume and the backslash after it
    size_t _root_size{};

    // Takes what is after \??\, which the root directory of a volume may be missing its backslash in
    static NTSTATUS FromDevicePath(std::wstring_view device_path, Path& path);

    void Append(std::wstring_view name);
    void Pop();

  public:
    Path() = default;

    // Converts a path the way Win32 would open it: one that is relative is so to the current directory, and
    // one with the \\?\ prefix is taken as it is.
    static NTSTATUS FromWin32(std::wstring_view win32, Path& path);

    // The path that a Win32 path stands for with this directory as the current one, which is what a path in a
    // file is to be relative to. It does not depend on the current directory of the process, and a name like NUL
    // on a drive is the file of that name instead of the device.
    NTSTATUS Resolve(std::wstring_view name, Path& path) const;

    // For showing, and for the parts of Windows that take no other kind of path
    [[nodiscard]] std::wstring ToWin32() const;

    [[nodiscard]] bool IsEmpty() const { return _path.empty(); }

    // Whether this is the root directory of a volume, which has neither a parent nor a name
    [[nodiscard]] bool IsRoot() const { return _path.size() == _root_size; }

    // The root directory of the volume that this is on
    [[nodiscard]] Path Root() const;

    // Of a root this is the root
    [[nodiscard]] Path Parent() const;

    [[nodiscard]] std::wstring_view Name() const;

    // The path of what the directory at this path has under the name
    [[nodiscard]] Path operator/(std::wstring_view name) const;

    Path& operator/=(std::wstring_view name);

    // What is to be appended to the path of the directory to get to this path, if it is below the directory
    [[nodiscard]] std::optional<std::wstring_view> RelativeTo(const Path& directory) const;

    [[nodiscard]] const std::wstring& String() const { return _path; }

    bool operator==(const Path& other) const { return _path == other._path; }
  };

  // What a directory has for one of the files in it
  struct Entry {
    std::wstring_view name;
    ULONG attributes{};
    // 0 if it is no reparse point
    ULONG reparse_tag{};
    uint64_t size{};
    // What the file system tells the file by whatever its name is, which is not all of them do
    uint64_t file_id{};
    // As a FILETIME
    int64_t creation_time{};

    [[nodiscard]] bool IsDirectory() const { return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0; }

    // Whether this only stands for something that is elsewhere, like a junction or a symbolic link. The other
    // reparse points, such as the placeholders of cloud files, are what they look like. One that the file system
    // does not tell the kind of is taken for a link, as going into a link to a directory may never end.
    [[nodiscard]] bool IsLink() const {
      return (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 && (reparse_tag == 0 || IsReparseTagNameSurrogate(reparse_tag));
    }
  };

  using EntryCallback = void(void* context, const Entry& entry);

  // Goes through what a directory returned when it was queried for FileIdFullDirectoryInformation, or for
  // FileFullDirectoryInformation if it is without ids, as not every file system has the former. Calls back for
  // every entry but . and .. up to one that is not as it has to be. The entries are written by the file system,
  // which may be one on the other end of a network, so nothing about them is taken for granted: they are within
  // the buffer, and their names are ones that a file can have, so that they are safe to open.
  NTSTATUS ReadEntries(std::span<const std::byte> buffer, bool with_ids, EntryCallback* callback, void* context);

  template <typename Fn>
    requires std::is_invocable_v<Fn&, const Entry&>
  NTSTATUS ReadEntries(std::span<const std::byte> buffer, bool with_ids, Fn&& fn) {
    return ReadEntries(
      buffer,
      with_ids,
      [](void* context, const Entry& entry) { (*static_cast<std::remove_reference_t<Fn>*>(context))(entry); },
      const_cast<void*>(static_cast<const void*>(&fn))
    );
  }

  // A directory that is kept open to be asked for the names that it has for what is in it.
  //
  // A directory that can not be opened still stands for its path.
  class Directory {
    Path _path;
    Handle _handle;

  public:
    explicit Directory(Path path);

    // Opened by the name alone instead of through all the directories above once more, if the parent is open
    Directory(const Directory& parent, std::wstring_view name);

    [[nodiscard]] const Path& GetPath() const { return _path; }

    [[nodiscard]] bool IsOpen() const { return _handle != nullptr; }

    // The name that the directory has a file under, for one that may be its short name or in another case. A
    // name that is not found is returned as it is, which all are if the directory is not open.
    [[nodiscard]] std::wstring RealName(std::wstring_view name) const;
  };

  // Writes a file, in place of the one that may be there
  NTSTATUS WriteFile(const Path& path, std::span<const std::byte> data);
} // namespace nt
