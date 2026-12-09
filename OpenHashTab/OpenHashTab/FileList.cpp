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
#include "FileList.h"

#include "SumFileParser.h"

namespace {
  // The extensions of sumfiles are ASCII
  std::wstring Widen(const char* extension) {
    return {extension, extension + strlen(extension)};
  }

  // What the extension of a file says about it, in the terms of FileList::sumfile_type
  int SumfileTypeByExtension(const std::wstring& name) {
    // Sumfiles that are not of one algorithm
    static constexpr LPCWSTR k_generic[] = {L"hash", L"sums"};

    const auto dot = name.rfind(L'.');
    if (dot == name.npos)
      return -2;
    const auto extension = name.c_str() + dot + 1;
    for (const auto generic : k_generic)
      if (0 == _wcsicmp(generic, extension))
        return -1;
    for (const auto& algo : LegacyHashAlgorithm::Algorithms())
      for (auto ext = algo.GetExtensions(); *ext; ++ext)
        if (0 == _wcsicmp(Widen(*ext).c_str(), extension))
          return algo.Idx();
    return -2;
  }

  // Takes the first name off a relative path, with the backslash after it
  std::wstring_view TakeName(std::wstring_view& path) {
    const auto name = path.substr(0, path.find(L'\\'));
    path.remove_prefix(std::min(name.size() + 1, path.size()));
    return name;
  }

  class Scanner {
    const FileListOptions _options;
    const LegacyHashAlgorithm::Selection& _algorithms;
    FileList _list;

    // What is listed, by its path, as a file is to be listed and hashed once however often it comes up
    std::unordered_map<std::wstring, FileList::File*> _files;

    // A directory by a name that it was asked for by. Directories are numbered as they come up, and the one
    // above the root of a volume is number 0.
    struct Asked {
      size_t above;
      std::wstring name;

      bool operator==(const Asked&) const = default;
    };

    struct AskedHash {
      size_t operator()(const Asked& asked) const {
        const auto hash = std::hash<std::wstring>{}(asked.name);
        return hash ^ (asked.above + 0x9E3779B9 + (hash << 6) + (hash >> 2));
      }
    };

    struct Known {
      size_t number;
      // As the file system has it
      std::wstring name;
    };

    // The directories that were asked for, each by every name that it was asked for by. Asking the file system
    // what a directory is called takes a few calls, and what is asked for is mostly in few directories. It is
    // names that are kept and not open directories, as there is no telling how many there will be.
    std::unordered_map<Asked, Known, AskedHash> _known;

    // The directory that was asked for last and the path it was asked for by, which is the only directory that
    // is kept open. What is asked for next is most likely in it as well.
    std::optional<nt::Directory> _directory;
    std::wstring _directory_asked;

    // A path that was asked for, by the names that the file system has for what is on the way to it
    struct Input {
      // Empty for the root directory of a volume, which is in none
      nt::Path directory;
      std::wstring name;
      nt::Path path;
    };

    // The directory at a path that may have short names or names in another case in it. Its own path has the
    // names of the file system instead, as far as they exist. It is only open until the next one is asked for.
    const nt::Directory& GetDirectory(const nt::Path& path) {
      if (_directory && (path.String() == _directory_asked || path == _directory->GetPath()))
        return *_directory;

      // Down from the root of the volume by the names that the file system has for the directories. It is only
      // asked for those that are not known yet, in the directory above, which is opened for that.
      auto real = path.Root();
      auto above = _known.try_emplace({0, real.String()}, Known{_known.size() + 1, {}}).first->second.number;
      std::optional<nt::Directory> directory;
      auto names = path.RelativeTo(real).value_or(std::wstring_view{});
      while (!names.empty()) {
        auto rest = names;
        const std::wstring name{TakeName(rest)};
        auto known = _known.find({above, name});
        if (known != _known.end()) {
          directory.reset();
        } else {
          if (!directory)
            directory.emplace(real);
          // A directory that is not open has no names for what is in it, so the rest of the way is gone by the
          // path as it is. That is one step however far it is, which matters for a path that leads deep into
          // nothing.
          if (!directory->IsOpen())
            break;

          // Written another way, it may be a directory that is known already
          auto real_name = directory->RealName(name);
          const auto number = _known.try_emplace({above, real_name}, Known{_known.size() + 1, real_name}).first->second.number;
          known = _known.try_emplace({above, name}, Known{number, std::move(real_name)}).first;
          // Where one name is not known, the next one is most likely not known either
          directory = nt::Directory{*directory, known->second.name};
        }
        real /= known->second.name;
        above = known->second.number;
        names = rest;
      }

      if (!names.empty())
        directory = nt::Directory{real / names};
      else if (!directory)
        directory.emplace(real);

      _directory = std::move(directory);
      _directory_asked = path.String();
      return *_directory;
    }

    // Finds the directory that a path is in, and the name that it has for what the path is of
    Input Locate(const nt::Path& path) {
      if (path.IsRoot())
        return {{}, {}, path};
      const auto& directory = GetDirectory(path.Parent());
      auto name = directory.RealName(path.Name());
      auto real_path = directory.GetPath() / name;
      return {directory.GetPath(), std::move(name), std::move(real_path)};
    }

    // The directory that all of them are in, if there is one. What is in the root directory of a volume has
    // nothing above it to be relative to, so that directory stands in for the one it would be in.
    static nt::Path CommonDirectory(const std::vector<Input>& inputs) {
      nt::Path common;
      for (const auto& input : inputs) {
        const auto& path = input.directory.IsEmpty() ? input.path : input.directory;
        if (common.IsEmpty())
          common = path;
        while (!(path == common) && !path.RelativeTo(common)) {
          if (common.IsRoot())
            return {};
          common = common.Parent();
        }
      }
      return common;
    }

    // What is listed for the path and whether that was added just now, for the caller to fill in
    std::pair<FileList::File&, bool> Add(const nt::Path& path) {
      const auto [entry, added] = _files.try_emplace(path.String());
      if (added) {
        auto& file = _list.files.emplace_back();
        const auto relative = path.RelativeTo(_list.base);
        file.name = relative ? std::wstring{*relative} : path.ToWin32();
        entry->second = &file;
      }
      return {*entry->second, added};
    }

    // Looks for the sumfiles of a file, which are next to it under its name with the extension of a sumfile added
    void AddExpectedHashes(const nt::Directory& directory, std::wstring_view name, FileList::File& file) {
      if (!_options.look_for_sumfiles)
        return;

      for (auto i = 0u; i < LegacyHashAlgorithm::k_count; ++i) {
        if (!_algorithms[i])
          continue;

        for (auto ext = LegacyHashAlgorithm::Algorithms()[i].GetExtensions(); *ext; ++ext) {
          nt::Handle sumfile;
          if (!NT_SUCCESS(directory.OpenFile(std::wstring{name} + L'.' + Widen(*ext), sumfile)))
            continue;
          FileSumList sums;
          // we ignore the error returned, result will just be empty
          TryParseSumFile(sumfile.get(), true, sums);
          for (auto& sum : sums)
            file.expected_hashes.push_back({std::move(sum.hash), sum.algorithm});
        }
      }
    }

    // Lists the files in a directory and in the directories below it. Fails without listing anything if the
    // directory can not be opened, which is also how a path turns out to not be of a directory.
    NTSTATUS AddTree(const nt::Path& top) {
      // Not by recursion, as a tree may be deeper than the stack. One directory is open at a time, and those
      // that are still to be gone into wait as paths.
      std::vector<nt::Path> pending{top};
      while (!pending.empty()) {
        const nt::Directory directory{std::move(pending.back())};
        pending.pop_back();

        const auto status = directory.List([&](const nt::Entry& entry) {
          // A link leads to what is not in the directory that was asked for, and one to a directory may lead
          // back to a directory that it is in
          if (entry.IsLink())
            return;

          auto path = directory.GetPath() / entry.name;
          if (entry.IsDirectory()) {
            pending.push_back(std::move(path));
          } else if (const auto [file, added] = Add(path); added) {
            file.status = directory.OpenFile(entry.name, file.handle);
            AddExpectedHashes(directory, entry.name, file);
          }
        });

        if (NT_SUCCESS(status))
          continue;
        if (!directory.IsOpen() && directory.GetPath() == top)
          return status;
        // A directory of the tree that can not be listed is itself listed with the reason
        Add(directory.GetPath()).first.status = status;
      }
      return STATUS_SUCCESS;
    }

    // Lists a path that was asked for, whatever it is. The status is that of opening it as a file.
    void AddInput(const Input& input, nt::Handle handle, NTSTATUS status) {
      // What is no file may be a directory. Opening it tells, whatever the file system has to say about why
      // it is no file.
      if (!NT_SUCCESS(status) && NT_SUCCESS(AddTree(input.path)))
        return;

      if (const auto [file, added] = Add(input.path); added) {
        file.handle = std::move(handle);
        file.status = status;
        AddExpectedHashes(GetDirectory(input.directory), input.name, file);
      }
    }

    // Lists a file that a sumfile in the directory names. The sumfiles next to such a file are not looked for,
    // for security.
    void AddListed(const nt::Path& directory, FileSum& sum) {
      FileList::ExpectedHash expected{std::move(sum.hash), sum.algorithm};

      nt::Path path;
      auto status = directory.Resolve(sum.name, path);
      if (NT_SUCCESS(status) && path.IsRoot())
        status = STATUS_FILE_IS_A_DIRECTORY;
      if (!NT_SUCCESS(status)) {
        // What is not the path of a file is listed as it is written, with the reason
        auto& file = _list.files.emplace_back();
        file.name = sum.name;
        file.status = status;
        file.expected_hashes.push_back(std::move(expected));
        return;
      }

      const auto& in = GetDirectory(path.Parent());
      const auto name = in.RealName(path.Name());
      const auto [file, added] = Add(in.GetPath() / name);
      if (added)
        file.status = in.OpenFile(name, file.handle);
      file.expected_hashes.push_back(std::move(expected));
    }

    // Whether the file is a sumfile, in which case the files that it names are listed
    bool AddSumfile(const Input& input, nt::Handle& handle) {
      const auto extension_type = SumfileTypeByExtension(input.name);
      FileSumList sums;
      // we ignore the error returned, result will just be empty
      //
      // A file with the extension of a sumfile is taken for one even if there are lines in it that are not of one.
      // Any other file has to be nothing but a sumfile.
      TryParseSumFile(handle.get(), extension_type != -2, sums);

      // we disallow no filename when sumfile is main file
      const auto has_name = [](const FileSum& sum) { return !sum.name.empty(); };
      if (std::ranges::none_of(sums, has_name))
        return false;

      _list.sumfile_type = std::max(extension_type, -1);
      for (auto& sum : sums)
        if (has_name(sum))
          AddListed(input.directory, sum);

      if (_options.hash_sumfile_too)
        if (const auto [file, added] = Add(input.path); added)
          file.handle = std::move(handle);
      return true;
    }

  public:
    Scanner(const FileListOptions& options, const LegacyHashAlgorithm::Selection& algorithms)
        : _options(options)
        , _algorithms(algorithms) {}

    FileList List(const std::list<nt::Path>& paths) {
      // All of them are found before any is listed, as what they are listed as depends on where all of them are
      std::vector<Input> inputs;
      for (const auto& path : paths)
        inputs.push_back(Locate(path));

      _list.base = CommonDirectory(inputs);

      for (const auto& input : inputs) {
        if (input.directory.IsEmpty()) {
          if (const auto status = AddTree(input.path); !NT_SUCCESS(status))
            Add(input.path).first.status = status;
          continue;
        }

        nt::Handle handle;
        const auto status = GetDirectory(input.directory).OpenFile(input.name, handle);
        if (inputs.size() == 1 && NT_SUCCESS(status) && AddSumfile(input, handle))
          break;
        AddInput(input, std::move(handle), status);
      }

      return std::move(_list);
    }
  };
} // namespace

FileList ListFiles(const std::list<nt::Path>& paths, const FileListOptions& options, const LegacyHashAlgorithm::Selection& algorithms) {
  return Scanner{options, algorithms}.List(paths);
}
