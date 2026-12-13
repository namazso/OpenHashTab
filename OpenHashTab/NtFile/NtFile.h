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

// Keep phnt out of this header: it won't compile if callers set _WIN32_WINNT older than the SDK.
typedef _Return_type_success_(return >= 0) LONG NTSTATUS;

// Native NT path and file wrappers, avoiding MAX_PATH limits and Win32 path mangling.
namespace nt {
  struct HandleCloser {
    static void operator()(HANDLE handle);
  };

  using Handle = std::unique_ptr<void, HandleCloser>;

  // Normalized absolute NT path (e.g. \??\C:\dir\file or \??\UNC\server\share\file): no "." or ".."
  // components and no trailing backslash except on volume roots. Comparisons are case-sensitive;
  // use Directory::RealName to match on-disk casing.
  class Path {
    std::wstring _path;
    // Length of the volume prefix including the root backslash.
    size_t _root_size{};

    // Parses the part after \??\; a volume root may omit its trailing backslash.
    static NTSTATUS FromDevicePath(std::wstring_view device_path, Path& path);

    void Append(std::wstring_view name);
    void Pop();

  public:
    Path() = default;

    // Converts a Win32 path (relative to CWD, or verbatim if prefixed with \\?\).
    static NTSTATUS FromWin32(std::wstring_view win32, Path& path);

    // Resolves a Win32 path against this directory instead of the process CWD.
    // DOS device names like NUL are treated as regular filenames, not devices.
    NTSTATUS Resolve(std::wstring_view name, Path& path) const;

    [[nodiscard]] std::wstring ToWin32() const;

    [[nodiscard]] bool IsEmpty() const { return _path.empty(); }

    [[nodiscard]] bool IsRoot() const { return _path.size() == _root_size; }

    [[nodiscard]] Path Root() const;

    // Returns *this if already at a volume root.
    [[nodiscard]] Path Parent() const;

    [[nodiscard]] std::wstring_view Name() const;

    [[nodiscard]] Path operator/(std::wstring_view name) const;

    Path& operator/=(std::wstring_view name);

    // Returns the suffix under directory, or nullopt if this path is not strictly inside it.
    [[nodiscard]] std::optional<std::wstring_view> RelativeTo(const Path& directory) const;

    [[nodiscard]] const std::wstring& String() const { return _path; }

    bool operator==(const Path& other) const { return _path == other._path; }
  };

  struct Entry {
    std::wstring_view name;
    ULONG attributes{};
    ULONG reparse_tag{};
    uint64_t size{};
    // 0 if the filesystem does not provide file IDs.
    uint64_t file_id{};
    // Windows FILETIME.
    int64_t creation_time{};

    [[nodiscard]] bool IsDirectory() const { return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0; }

    // True for name-surrogate reparse points (junctions, symlinks) rather than cloud placeholders.
    // Unknown tags (0) are treated as links to avoid infinite recursion on directory cycles.
    [[nodiscard]] bool IsLink() const {
      return (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 && (reparse_tag == 0 || IsReparseTagNameSurrogate(reparse_tag));
    }
  };

  using EntryCallback = void(void* context, const Entry& entry);

  // Parses a FileIdFullDirectoryInformation (with_ids) or FileFullDirectoryInformation buffer,
  // invoking callback for each entry except "." and "..". Validates bounds, alignment, and names
  // since the buffer may come from an untrusted network filesystem.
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

  // Open directory handle used to look up canonical on-disk filenames.
  // Still tracks its path even if the handle could not be opened.
  class Directory {
    Path _path;
    Handle _handle;

  public:
    explicit Directory(Path path);

    // Opens relative to parent's handle when open, avoiding full path traversal.
    Directory(const Directory& parent, std::wstring_view name);

    [[nodiscard]] const Path& GetPath() const { return _path; }

    [[nodiscard]] bool IsOpen() const { return _handle != nullptr; }

    // Resolves a case-mismatched or 8.3 short name to its on-disk name, or returns name unchanged.
    [[nodiscard]] std::wstring RealName(std::wstring_view name) const;
  };

  // Creates or overwrites a file with data.
  NTSTATUS WriteFile(const Path& path, std::span<const std::byte> data);
} // namespace nt
