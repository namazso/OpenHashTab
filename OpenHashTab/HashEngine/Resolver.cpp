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
#include "Internal.h"

#include <algorithm>

using namespace engine::detail;

namespace {
  // Takes the first name off a relative path, with the backslash after it
  std::wstring_view TakeName(std::wstring_view& path) {
    const auto name = path.substr(0, path.find(L'\\'));
    path.remove_prefix(std::min(name.size() + 1, path.size()));
    return name;
  }
} // namespace

// The directory at a path that may have short names or names in another case in it. Its own path has the names of
// the file system instead, as far as they exist. It is only open until the next one is asked for.
const nt::Directory& Resolver::GetDirectory(const nt::Path& path) {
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

nt::Path Resolver::Locate(const nt::Path& path) {
  // The root directory of a volume is in none, and has no name to ask for
  if (path.IsRoot())
    return path;
  const Guard guard{_lock};
  const auto& directory = GetDirectory(path.Parent());
  return directory.GetPath() / directory.RealName(path.Name());
}

void Resolver::Rest() {
  if (!_lock.TryAcquire())
    return;
  _directory.reset();
  _directory_asked.clear();
  _lock.Release();
}
