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
  // All of a sumfile has to be there at once to read it, so one that is larger is not taken for one
  constexpr size_t k_max_sumfile_size = 32 << 20;

  // The extensions of sumfiles are ASCII
  std::wstring Widen(const char* extension) {
    return {extension, extension + strlen(extension)};
  }

  // What the extension of a file says about it, in the terms of FileList::GetSumfileType
  int SumfileTypeByExtension(std::wstring_view name) {
    // Sumfiles that are not of one algorithm
    static constexpr LPCWSTR k_generic[] = {L"hash", L"sums"};

    const auto dot = name.rfind(L'.');
    if (dot == name.npos)
      return -2;
    const std::wstring extension{name.substr(dot + 1)};
    for (const auto generic : k_generic)
      if (0 == _wcsicmp(generic, extension.c_str()))
        return -1;
    for (const auto& algo : HashAlgorithm::All())
      for (const auto ext : algo.extensions)
        if (0 == _wcsicmp(Widen(ext).c_str(), extension.c_str()))
          return algo.id;
    return -2;
  }

  // For telling the paths of a directory apart the way the file system does, which is not by their case
  std::wstring Upper(std::wstring_view path) {
    std::wstring upper{path};
    CharUpperBuffW(upper.data(), static_cast<DWORD>(upper.size()));
    return upper;
  }

  // The directory that all of them are in, if there is one. What is in the root directory of a volume has
  // nothing above it to be relative to, so that directory stands in for the one it would be in.
  nt::Path CommonDirectory(const std::vector<nt::Path>& inputs) {
    nt::Path common;
    for (const auto& input : inputs) {
      const auto path = input.IsRoot() ? input : input.Parent();
      if (common.IsEmpty())
        common = path;
      while (path != common && !path.RelativeTo(common)) {
        if (common.IsRoot())
          return {};
        common = common.Parent();
      }
    }
    return common;
  }
} // namespace

FileList::File::File() {
  std::ranges::iota(_lparam_idx, uint8_t{0});
}

DWORD FileList::File::GetError() const {
  if (NT_SUCCESS(_status) && _status != STATUS_PENDING)
    return ERROR_SUCCESS;
  // What was not hashed by the time nothing more was to come was given up on
  if (_status == STATUS_CANCELLED || _status == STATUS_PENDING)
    return ERROR_CANCELLED;
  return RtlNtStatusToDosError(_status);
}

FILETIME FileList::File::GetCreationTime() const {
  return {static_cast<DWORD>(_creation_time), static_cast<DWORD>(_creation_time >> 32)};
}

FileList::FileList(
  std::span<const nt::Path> paths,
  const FileListOptions& options,
  const HashAlgorithm::Selection& algorithms,
  engine::Session session
)
    : _options(options)
    , _algorithms(algorithms)
    , _session(std::move(session)) {
  // If it is a sumfile, what it lists is hashed instead of it. Its content tells, which comes with its hashes.
  _single = paths.size() == 1;
  for (const auto& path : paths) {
    const auto item = Submit(path, {.algorithms = _algorithms, .content_limit = _single ? k_max_sumfile_size : 0}, {});
    if (_single)
      _single_item = item;
    // Without a session nothing ever comes of it
    if (item == 0)
      ListFailure(path.ToWin32(), STATUS_INSUFFICIENT_RESOURCES, {});
  }
  if (paths.empty() || !_session)
    Finish();
}

engine::ItemId FileList::Submit(const nt::Path& path, const engine::Request& request, Submitted submitted) {
  const auto item = _session.Submit(path, request);
  if (item != 0) {
    ++_submissions;
    _submitted.emplace(item, std::move(submitted));
  }
  return item;
}

// What is listed for the path, which is listed now if it was not
size_t FileList::List(const nt::Path& path) {
  const auto [entry, added] = _by_path.try_emplace(path.String(), _files.size());
  if (added)
    _files.emplace_back()._path = path;
  return entry->second;
}

// What is not the path of a file is listed as it is written, with the reason
void FileList::ListFailure(std::wstring name, NTSTATUS status, std::vector<ExpectedHash> expected) {
  auto& file = _files.emplace_back();
  file._name = std::move(name);
  file._status = status;
  file._expected_hashes = std::move(expected);
}

bool FileList::Process() {
  if (_finished)
    return true;

  // One lot of them at a time: the session tells again if there are more, and what this is called by has other
  // things to see to in between
  _session.Drain(_events);
  for (auto& event : _events) {
    if (const auto discovered = std::get_if<engine::FileDiscovered>(&event)) {
      OnDiscovered(*discovered);
    } else if (const auto hashed = std::get_if<engine::BytesHashed>(&event)) {
      OnHashed(*hashed);
    } else if (const auto finished = std::get_if<engine::FileFinished>(&event)) {
      OnFinished(*finished);
    } else if (const auto failed = std::get_if<engine::PathFailed>(&event)) {
      OnFailed(*failed);
    } else if (const auto entered = std::get_if<engine::DirectoryEntered>(&event)) {
      auto& submitted = _submitted[entered->item];
      submitted.located = true;
      if (submitted.kind == Submitted::Kind::Input) {
        _inputs.push_back(std::move(entered->path));
        _single = false;
      } else if (submitted.kind == Submitted::Kind::Listed) {
        // A sumfile lists files. What is in a directory that it names is not what it has a hash of.
        _session.Cancel(entered->item);
        submitted.kind = Submitted::Kind::Dropped;
        auto& file = _files[List(entered->path)];
        file._status = STATUS_FILE_IS_A_DIRECTORY;
        std::ranges::move(submitted.expected, std::back_inserter(file._expected_hashes));
      }
    } else if (const auto idle = std::get_if<engine::SessionIdle>(&event)) {
      // Unless more was handed in since
      if (idle->submissions == _submissions) {
        Finish();
        break;
      }
    }
  }
  _events.clear();
  return _finished;
}

void FileList::OnDiscovered(engine::FileDiscovered& event) {
  auto& submitted = _submitted[event.origin];
  const auto itself = event.item == event.origin;
  if (itself)
    submitted.located = true;

  if (submitted.kind == Submitted::Kind::Sumfile || submitted.kind == Submitted::Kind::Dropped)
    return;

  _bytes_total += event.size;
  if (submitted.kind == Submitted::Kind::Input) {
    if (itself)
      _inputs.push_back(event.path);
    // Whether it is a file like any other shows when all of it is there
    if (_single) {
      _single_discovered = std::move(event);
      return;
    }
  }

  const auto index = List(event.path);
  auto& file = _files[index];
  file._size = event.size;
  file._creation_time = event.creation_time;
  if (itself)
    std::ranges::move(std::exchange(submitted.expected, {}), std::back_inserter(file._expected_hashes));
  _items.emplace(event.item, Found{index, event.size});

  // The sumfiles next to a file that a sumfile lists are not looked for, for security
  if (_options.look_for_sumfiles && submitted.kind == Submitted::Kind::Input)
    LookForSumfiles(index, event.path, !itself);
}

void FileList::OnHashed(const engine::BytesHashed& event) {
  if (_items.contains(event.item) || (_single && event.item == _single_item))
    _bytes_hashed += event.bytes;
}

void FileList::OnFinished(engine::FileFinished& event) {
  if (_single && event.item == _single_item) {
    _single = false;
    _bytes_total += event.bytes - _single_discovered.size;
    if (event.content && !_cancelled && TakeAsSumfile(event))
      return;

    // A file like any other
    const auto index = List(_single_discovered.path);
    auto& file = _files[index];
    file._size = event.bytes;
    file._creation_time = _single_discovered.creation_time;
    file._status = event.status;
    file._digests = std::move(event.digests);
    if (_options.look_for_sumfiles && !_cancelled)
      LookForSumfiles(index, _single_discovered.path, false);
    return;
  }

  if (const auto found = _items.find(event.item); found != _items.end()) {
    auto& file = _files[found->second.file];
    // What was hashed is not the size that the file was found with if it changed, or if it was not hashed to its end
    _bytes_total += event.bytes - found->second.size;
    if (NT_SUCCESS(event.status))
      file._size = event.bytes;
    file._status = event.status;
    file._digests = std::move(event.digests);
    _items.erase(found);
    return;
  }

  // A sumfile next to a file, all of which is taken for what the file is expected to hash to
  const auto submitted = _submitted.find(event.item);
  if (submitted == _submitted.end() || submitted->second.kind != Submitted::Kind::Sumfile || !event.content)
    return;
  auto& file = _files[submitted->second.file];
  for (auto& sum : ParseSumFile(*event.content, true))
    file._expected_hashes.push_back({std::move(sum.hash), sum.algorithm});
}

void FileList::OnFailed(engine::PathFailed& event) {
  auto& submitted = _submitted[event.origin];
  // Most files have no sumfile next to them
  if (submitted.kind == Submitted::Kind::Sumfile || submitted.kind == Submitted::Kind::Dropped)
    return;

  // What is not there to be opened is still where it was asked for
  if (submitted.kind == Submitted::Kind::Input && !std::exchange(submitted.located, true)) {
    _inputs.push_back(event.path);
    _single = false;
  }

  // A path that can not be opened, or a directory that can not be listed, is itself listed with the reason
  auto& file = _files[List(event.path)];
  file._status = event.status;
  std::ranges::move(std::exchange(submitted.expected, {}), std::back_inserter(file._expected_hashes));
}

// Whether the only file that was asked for is a sumfile, in which case the files that it names are hashed
bool FileList::TakeAsSumfile(const engine::FileFinished& event) {
  const auto& path = _single_discovered.path;
  const auto extension_type = SumfileTypeByExtension(path.Name());
  // A file with the extension of a sumfile is taken for one even if there are lines in it that are not of one.
  // Any other file has to be nothing but a sumfile.
  auto sums = ParseSumFile(*event.content, extension_type != -2);

  // we disallow no filename when sumfile is main file
  const auto has_name = [](const FileSum& sum) { return !sum.name.empty(); };
  if (std::ranges::none_of(sums, has_name))
    return false;
  _sumfile_type = std::max(extension_type, -1);

  // If the sumfile is of a hash format we don't have enabled we want to enable it. A hash that the sumfile names
  // the algorithm of needs just that one, any other all of those of its size.
  HashAlgorithm::Selection algorithm_expected{};
  bool size_expected[HashAlgorithm::k_max_digest_size + 1]{};
  for (const auto& sum : sums) {
    if (!has_name(sum))
      continue;
    if (sum.algorithm >= 0)
      algorithm_expected[static_cast<size_t>(sum.algorithm)] = true;
    else if (sum.hash.size() < std::size(size_expected))
      size_expected[sum.hash.size()] = true;
  }
  if (_sumfile_type != -1) {
    const auto type = static_cast<size_t>(_sumfile_type);
    if (_options.sumfile_algorithm_only)
      _algorithms.fill(false);
    _algorithms[type] = true;
    size_expected[HashAlgorithm::All()[type].digest_size] = false;
  }
  for (const auto& algorithm : HashAlgorithm::All())
    if (algorithm_expected[algorithm.id] || size_expected[algorithm.digest_size])
      _algorithms[algorithm.id] = true;

  // The names are relative to where the sumfile is. A file that it names more than once is hashed once.
  const auto directory = path.Parent();
  std::vector<std::pair<nt::Path, std::vector<ExpectedHash>>> listed;
  std::unordered_map<std::wstring, size_t> by_path;
  for (auto& sum : sums) {
    if (!has_name(sum))
      continue;
    ExpectedHash expected{std::move(sum.hash), sum.algorithm};

    nt::Path target;
    auto status = directory.Resolve(sum.name, target);
    if (NT_SUCCESS(status) && target.IsRoot())
      status = STATUS_FILE_IS_A_DIRECTORY;
    if (!NT_SUCCESS(status)) {
      std::vector<ExpectedHash> only;
      only.push_back(std::move(expected));
      ListFailure(std::move(sum.name), status, std::move(only));
      continue;
    }

    const auto [entry, added] = by_path.try_emplace(target.String(), listed.size());
    if (added)
      listed.emplace_back(std::move(target), std::vector<ExpectedHash>{});
    listed[entry->second].second.push_back(std::move(expected));
  }

  const engine::Request request{.algorithms = _algorithms, .content_limit = 0};
  for (auto& [target, expected] : listed)
    Submit(target, request, {.kind = Submitted::Kind::Listed, .located = false, .expected = std::move(expected), .file = 0});
  if (_options.hash_sumfile_too)
    Submit(path, request, {.kind = Submitted::Kind::Listed, .located = false, .expected = {}, .file = 0});
  return true;
}

// Looks for the sumfiles of a file, which are next to it under its name with the extension of a sumfile added
void FileList::LookForSumfiles(size_t index, const nt::Path& path, bool found_in_directory) {
  const auto look_at = [&](const nt::Path& sumfile, size_t of) {
    Submit(
      sumfile,
      {.algorithms = {}, .content_limit = k_max_sumfile_size},
      {.kind = Submitted::Kind::Sumfile, .located = false, .expected = {}, .file = of}
    );
  };
  const auto is_extension = [&](std::wstring_view extension) {
    for (const auto& algo : HashAlgorithm::All())
      if (_algorithms[algo.id])
        for (const auto ext : algo.extensions)
          if (0 == _wcsicmp(Widen(ext).c_str(), std::wstring{extension}.c_str()))
            return true;
    return false;
  };

  if (!found_in_directory) {
    // Asked for itself, nothing is known of what is next to it, so each of them is tried
    for (const auto& algo : HashAlgorithm::All())
      if (_algorithms[algo.id])
        for (const auto ext : algo.extensions)
          look_at(path.Parent() / (std::wstring{path.Name()} + L'.' + Widen(ext)), index);
    return;
  }

  // All that is in its directory is found as well, in no order that could be relied on
  auto key = Upper(path.String());
  if (const auto waiting = _sumfiles_of.find(key); waiting != _sumfiles_of.end()) {
    for (const auto& sumfile : waiting->second)
      look_at(sumfile, index);
    _sumfiles_of.erase(waiting);
  }

  const auto name = path.Name();
  if (const auto dot = name.rfind(L'.'); dot != name.npos && dot != 0 && is_extension(name.substr(dot + 1))) {
    const auto of_key = key.substr(0, key.size() - (name.size() - dot));
    if (const auto of = _found.find(of_key); of != _found.end())
      look_at(path, of->second);
    else
      _sumfiles_of[of_key].push_back(path);
  }
  _found.emplace(std::move(key), index);
}

void FileList::Cancel() {
  _cancelled = true;
  _session.Cancel();
}

void FileList::Close() {
  _session.Close();
  if (!_finished)
    Finish();
}

unsigned FileList::GetProgress(unsigned resolution) const {
  if (_bytes_total == 0)
    return 0;
  return static_cast<unsigned>(std::min<uint64_t>(_bytes_hashed, _bytes_total) * resolution / _bytes_total);
}

// Nothing more comes, so what the files are shown as and what they match is settled
void FileList::Finish() {
  _finished = true;
  _submitted.clear();
  _items.clear();
  _found.clear();
  _sumfiles_of.clear();

  // What the files are listed as depends on where all of what was asked for is
  _base = CommonDirectory(_inputs);
  for (auto& file : _files) {
    if (!file._path.IsEmpty()) {
      const auto relative = file._path.RelativeTo(_base);
      file._name = relative ? std::wstring{*relative} : file._path.ToWin32();
    }
    if (file.GetError() != ERROR_SUCCESS)
      continue;

    for (const auto& algorithm : HashAlgorithm::All()) {
      const auto hash = file.GetHash(algorithm.id);
      if (hash.empty())
        continue;
      // TODO: O(n^2) BABY HERE WE GO
      for (const auto& expected : file._expected_hashes) {
        if (expected.algorithm >= 0 && expected.algorithm != static_cast<int>(algorithm.id))
          continue;
        if (hash.size() != expected.hash.size())
          continue;
        if (!std::ranges::equal(hash, expected.hash)) {
          if (file._match_state == File::MatchState_None)
            file._match_state = File::MatchState_Mismatch;
          continue;
        }
        // secure algorithms trump insecure ones
        if (file._match_state < 0 || !HashAlgorithm::All()[static_cast<size_t>(file._match_state)].is_secure)
          file._match_state = algorithm.id; // TODO: store all matches somehow
      }
    }
  }
}
