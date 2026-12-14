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
  // Cap sumfile reads since the whole file is buffered in memory.
  constexpr size_t k_max_sumfile_size = 32 << 20;

  // Case-insensitive ASCII compare.
  bool IsExtension(std::wstring_view extension, std::string_view known) {
    const auto lower = [](wchar_t c) { return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c; };
    return std::ranges::equal(extension, known, [&](wchar_t have, char want) {
      return lower(have) == lower(static_cast<wchar_t>(want));
    });
  }

  // Maps a file extension to a FileList::GetSumfileType() value.
  int SumfileTypeByExtension(std::wstring_view name) {
    static constexpr const char* k_generic[] = {"hash", "sums"};

    const auto dot = name.rfind(L'.');
    if (dot == name.npos)
      return -2;
    const auto extension = name.substr(dot + 1);
    for (const auto generic : k_generic)
      if (IsExtension(extension, generic))
        return -1;
    for (const auto& algo : HashAlgorithm::All())
      for (const auto ext : algo.extensions)
        if (IsExtension(extension, ext))
          return algo.id;
    return -2;
  }

  // Case-folds paths for case-insensitive directory matching.
  std::wstring Upper(std::wstring_view path) {
    std::wstring upper{path};
    CharUpperBuffW(upper.data(), static_cast<DWORD>(upper.size()));
    return upper;
  }

  // Finds the deepest directory containing all inputs, or empty if they span roots.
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
  // Still-pending files when the session closes count as cancelled.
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
  // Single inputs are buffered up to k_max_sumfile_size to check if they are sumfiles.
  const auto single = paths.size() == 1;
  for (const auto& path : paths) {
    const auto item = Submit(path, {.algorithms = _algorithms, .content_limit = single ? k_max_sumfile_size : 0}, {});
    if (item == 0)
      ListFailure(path.ToWin32(), STATUS_INSUFFICIENT_RESOURCES, {});
    else if (single)
      _single.emplace(item);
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

size_t FileList::List(const nt::Path& path) {
  const auto [entry, added] = _by_path.try_emplace(path.String(), _files.size());
  if (added)
    _files.emplace_back()._path = path;
  return entry->second;
}

void FileList::ListFailure(std::wstring name, NTSTATUS status, std::vector<ExpectedHash> expected) {
  auto& file = _files.emplace_back();
  file._name = std::move(name);
  file._status = status;
  file._expected_hashes = std::move(expected);
}

bool FileList::Process() {
  if (_finished)
    return true;

  // Drain one batch at a time so the caller's message loop stays responsive.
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
        _single.reset();
      } else if (submitted.kind == Submitted::Kind::Listed) {
        // Sumfiles list files, not directories; cancel traversal and report the error.
        _session.Cancel(entered->item);
        submitted.kind = Submitted::Kind::Dropped;
        auto& file = _files[List(entered->path)];
        file._status = STATUS_FILE_IS_A_DIRECTORY;
        std::ranges::move(submitted.expected, std::back_inserter(file._expected_hashes));
      }
    } else if (const auto idle = std::get_if<engine::SessionIdle>(&event)) {
      // Ignore stale idle events if new work was submitted since.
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
    // Wait for file contents before deciding whether a single input is a sumfile.
    if (_single) {
      _single->discovered = std::move(event);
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

  // Don't load sidecar sumfiles for paths listed inside another sumfile.
  if (_options.look_for_sumfiles && submitted.kind == Submitted::Kind::Input)
    LookForSumfiles(index, event.path, !itself);
}

void FileList::OnHashed(const engine::BytesHashed& event) {
  if (_items.contains(event.item) || (_single && event.item == _single->item))
    _bytes_hashed += event.bytes;
}

void FileList::OnFinished(engine::FileFinished& event) {
  if (_single && event.item == _single->item) {
    const auto discovered = std::move(_single->discovered);
    _single.reset();
    _bytes_total += event.bytes - discovered.size;
    if (event.content && !_cancelled && TakeAsSumfile(discovered.path, *event.content))
      return;

    // Not a sumfile; record it as a normal file.
    const auto index = List(discovered.path);
    auto& file = _files[index];
    file._size = event.bytes;
    file._creation_time = discovered.creation_time;
    file._status = event.status;
    file._digests = std::move(event.digests);
    if (_options.look_for_sumfiles && !_cancelled)
      LookForSumfiles(index, discovered.path, false);
    return;
  }

  if (const auto found = _items.find(event.item); found != _items.end()) {
    auto& file = _files[found->second.file];
    // Reconcile progress total if the file size changed or hashing stopped early.
    _bytes_total += event.bytes - found->second.size;
    if (NT_SUCCESS(event.status))
      file._size = event.bytes;
    file._status = event.status;
    file._digests = std::move(event.digests);
    _items.erase(found);
    return;
  }

  // Sidecar sumfile finished; attach its parsed hashes to the target file.
  const auto submitted = _submitted.find(event.item);
  if (submitted == _submitted.end() || submitted->second.kind != Submitted::Kind::Sumfile || !event.content)
    return;
  auto& file = _files[submitted->second.file];
  for (auto& sum : ParseSumFile(*event.content, true))
    file._expected_hashes.push_back({std::move(sum.hash), sum.algorithm});
}

void FileList::OnFailed(engine::PathFailed& event) {
  auto& submitted = _submitted[event.origin];
  // Ignore missing sidecar sumfiles and dropped items.
  if (submitted.kind == Submitted::Kind::Sumfile || submitted.kind == Submitted::Kind::Dropped)
    return;

  // Record failed input paths so CommonDirectory() still sees them.
  if (submitted.kind == Submitted::Kind::Input && !std::exchange(submitted.located, true)) {
    _inputs.push_back(event.path);
    _single.reset();
  }

  auto& file = _files[List(event.path)];
  file._status = event.status;
  std::ranges::move(std::exchange(submitted.expected, {}), std::back_inserter(file._expected_hashes));
}

// Parses a single input as a sumfile and queues its listed files. Returns false if it isn't one.
bool FileList::TakeAsSumfile(const nt::Path& path, std::span<const uint8_t> content) {
  const auto extension_type = SumfileTypeByExtension(path.Name());
  // Known sumfile extensions allow non-hash lines; other files must parse strictly.
  auto sums = ParseSumFile(content, extension_type != -2);

  // Require filenames when opening a sumfile directly.
  const auto has_name = [](const FileSum& sum) { return !sum.name.empty(); };
  if (std::ranges::none_of(sums, has_name))
    return false;
  _sumfile_type = std::max(extension_type, -1);

  // Auto-enable algorithms needed by the sumfile (explicit algorithm, or all matching digest sizes).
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

  // Resolve paths relative to the sumfile's directory and merge duplicate entries.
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

// Looks for sidecar sumfiles (<filename>.<ext>) beside a file.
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
          if (IsExtension(extension, ext))
            return true;
    return false;
  };

  if (!found_in_directory) {
    // Standalone file: probe each enabled algorithm's sidecar extension directly.
    for (const auto& algo : HashAlgorithm::All())
      if (_algorithms[algo.id])
        for (const std::string_view ext : algo.extensions) {
          std::wstring name{path.Name()};
          name += L'.';
          name.append(ext.begin(), ext.end());
          look_at(path.Parent() / name, index);
        }
    return;
  }

  // Directory scan: pair files and sidecar sumfiles regardless of discovery order.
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

// Computes display paths relative to _base and matches computed digests against expected hashes.
void FileList::Finish() {
  _finished = true;
  _submitted.clear();
  _items.clear();
  _by_path.clear();
  _found.clear();
  _sumfiles_of.clear();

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
        // Prefer secure algorithms over insecure ones when multiple hashes match.
        if (file._match_state < 0 || !HashAlgorithm::All()[static_cast<size_t>(file._match_state)].is_secure)
          file._match_state = algorithm.id; // TODO: store all matches
      }
    }
  }
}
