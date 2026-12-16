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

#include "FileList.h"

#include "AlgorithmSelection.h"
#include "SumfileParser.h"

#include <algorithm>
#include <iterator>
#include <utility>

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

  // Infers sumfile type from extension, or nullopt if unrecognized.
  std::optional<FileList::Sumfile> SumfileByExtension(std::wstring_view name) {
    static constexpr const char* k_generic[] = {"hash", "sums"};

    const auto dot = name.rfind(L'.');
    if (dot == name.npos)
      return std::nullopt;
    const auto extension = name.substr(dot + 1);
    for (const auto generic : k_generic)
      if (IsExtension(extension, generic))
        return FileList::Sumfile{};
    for (const auto& algorithm : HashAlgorithm::All())
      for (const auto known : algorithm.extensions)
        if (IsExtension(extension, known))
          return FileList::Sumfile{algorithm.id};
    return std::nullopt;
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

  // Picks the hashes from a sidecar sumfile that apply to the file.
  std::vector<ExpectedHash> SidecarHashes(FileSumList sums, std::wstring_view file) {
    // Compare basenames only; sidecars often carry paths from where they were created.
    const auto names_file = [&](const FileSum& sum) {
      const std::wstring_view name{sum.name};
      const auto last = name.substr(name.find_last_of(L"\\/") + 1);
      return CompareStringOrdinal(last.data(), static_cast<int>(last.size()), file.data(), static_cast<int>(file.size()), TRUE) == CSTR_EQUAL;
    };
    // If nothing matches the filename (e.g. it was renamed), keep all hashes.
    const auto named = std::ranges::any_of(sums, names_file);

    std::vector<ExpectedHash> hashes;
    for (auto& sum : sums)
      if (!named || sum.name.empty() || names_file(sum))
        hashes.push_back(std::move(sum.expected));
    return hashes;
  }

  DWORD ErrorOf(NTSTATUS status) {
    // Still-pending files when the session closes count as cancelled.
    if (status == STATUS_CANCELLED || status == STATUS_PENDING)
      return ERROR_CANCELLED;
    return NT_SUCCESS(status) ? ERROR_SUCCESS : RtlNtStatusToDosError(status);
  }

  FILETIME ToFileTime(int64_t ticks) {
    return {static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
  }
} // namespace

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
  const auto [known, added] = _by_path.try_emplace(path.String(), _entries.size());
  if (added)
    _entries.emplace_back().path = path;
  return known->second;
}

void FileList::ListFailure(std::wstring name, NTSTATUS status, std::vector<ExpectedHash> expected) {
  auto& entry = _entries.emplace_back();
  entry.file.name = std::move(name);
  entry.file.expected = std::move(expected);
  entry.status = status;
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
        auto& entry = _entries[List(entered->path)];
        entry.status = STATUS_FILE_IS_A_DIRECTORY;
        std::ranges::move(submitted.expected, std::back_inserter(entry.file.expected));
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
  auto& file = _entries[index].file;
  file.size = event.size;
  file.creation_time = ToFileTime(event.creation_time);
  if (itself)
    std::ranges::move(std::exchange(submitted.expected, {}), std::back_inserter(file.expected));
  _items.emplace(event.item, Found{index, event.size});

  // Don't load sidecar sumfiles for paths listed inside another sumfile.
  if (submitted.kind == Submitted::Kind::Input)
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
    auto& entry = _entries[index];
    entry.file.size = event.bytes;
    entry.file.creation_time = ToFileTime(discovered.creation_time);
    entry.file.digests = std::move(event.digests);
    entry.status = event.status;
    LookForSumfiles(index, discovered.path, false);
    return;
  }

  if (const auto found = _items.find(event.item); found != _items.end()) {
    auto& entry = _entries[found->second.file];
    // Reconcile progress total if the file size changed or hashing stopped early.
    _bytes_total += event.bytes - found->second.size;
    if (NT_SUCCESS(event.status))
      entry.file.size = event.bytes;
    entry.file.digests = std::move(event.digests);
    entry.status = event.status;
    _items.erase(found);
    return;
  }

  // Sidecar sumfile finished; attach its parsed hashes to the target file.
  const auto submitted = _submitted.find(event.item);
  if (submitted == _submitted.end() || submitted->second.kind != Submitted::Kind::Sumfile || !event.content)
    return;
  auto& entry = _entries[submitted->second.file];
  auto sums = ParseSumfile(*event.content, true, submitted->second.algorithm);
  std::ranges::move(SidecarHashes(std::move(sums), entry.path.Name()), std::back_inserter(entry.file.expected));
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

  auto& entry = _entries[List(event.path)];
  entry.status = event.status;
  std::ranges::move(std::exchange(submitted.expected, {}), std::back_inserter(entry.file.expected));
}

// Parses a single input as a sumfile and queues its listed files. Returns false if it isn't one.
bool FileList::TakeAsSumfile(const nt::Path& path, std::span<const uint8_t> content) {
  const auto by_extension = SumfileByExtension(path.Name());
  const auto sumfile = by_extension.value_or(Sumfile{});
  // Known sumfile extensions allow non-hash lines; other files must parse strictly.
  auto sums = ParseSumfile(content, by_extension.has_value(), sumfile.algorithm);

  // Require filenames when opening a sumfile directly.
  const auto has_name = [](const FileSum& sum) { return !sum.name.empty(); };
  if (std::ranges::none_of(sums, has_name))
    return false;
  _sumfile = sumfile;

  // Auto-enable algorithms needed by the sumfile (explicit algorithm, or all matching digest sizes).
  HashAlgorithm::Selection named{};
  DigestSizes sizes;
  for (const auto& sum : sums) {
    if (!has_name(sum))
      continue;
    if (sum.expected.algorithm)
      named[*sum.expected.algorithm] = true;
    else
      sizes.Add(sum.expected.hash.size());
  }
  if (const auto algorithm = _sumfile->algorithm) {
    if (_options.sumfile_algorithm_only)
      _algorithms.fill(false);
    _algorithms[*algorithm] = true;
  }
  for (const auto& algorithm : HashAlgorithm::All())
    if (named[algorithm.id])
      _algorithms[algorithm.id] = true;
  EnableBySize(_algorithms, sizes);

  // Resolve paths relative to the sumfile's directory and merge duplicate entries.
  const auto directory = path.Parent();
  std::vector<std::pair<nt::Path, std::vector<ExpectedHash>>> listed;
  std::unordered_map<std::wstring, size_t> by_path;
  for (auto& sum : sums) {
    if (!has_name(sum))
      continue;
    auto& expected = sum.expected;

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
    Submit(target, request, {.kind = Submitted::Kind::Listed, .located = false, .expected = std::move(expected), .file = 0, .algorithm = {}});
  if (_options.hash_sumfile_too)
    Submit(path, request, {.kind = Submitted::Kind::Listed, .located = false, .expected = {}, .file = 0, .algorithm = {}});
  return true;
}

// Looks for sidecar sumfiles (<filename>.<ext>) beside a file.
void FileList::LookForSumfiles(size_t index, const nt::Path& path, bool found_in_directory) {
  if (!_options.look_for_sumfiles || _cancelled)
    return;

  const auto look_at = [&](const nt::Path& sumfile, size_t of) {
    const auto algorithm = SumfileByExtension(sumfile.Name()).value_or(Sumfile{}).algorithm;
    Submit(
      sumfile,
      {.algorithms = {}, .content_limit = k_max_sumfile_size},
      {.kind = Submitted::Kind::Sumfile, .located = false, .expected = {}, .file = of, .algorithm = algorithm}
    );
  };
  const auto is_extension = [&](std::wstring_view extension) {
    for (const auto& algorithm : HashAlgorithm::All())
      if (_algorithms[algorithm.id])
        for (const auto known : algorithm.extensions)
          if (IsExtension(extension, known))
            return true;
    return false;
  };

  if (!found_in_directory) {
    // Standalone file: probe each enabled algorithm's sidecar extension directly.
    for (const auto& algorithm : HashAlgorithm::All())
      if (_algorithms[algorithm.id])
        for (const std::string_view extension : algorithm.extensions) {
          std::wstring name{path.Name()};
          name += L'.';
          name.append(extension.begin(), extension.end());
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

// Computes relative display paths and verifies hashed files.
void FileList::Finish() {
  _finished = true;
  _submitted.clear();
  _items.clear();
  _by_path.clear();
  _found.clear();
  _sumfiles_of.clear();

  _base = CommonDirectory(_inputs);
  _files.reserve(_entries.size());
  for (auto& [file, path, status] : _entries) {
    if (!path.IsEmpty()) {
      const auto relative = path.RelativeTo(_base);
      file.name = relative ? std::wstring{*relative} : path.ToWin32();
    }
    file.path = std::move(path);
    file.error = ErrorOf(status);
    if (file.error == ERROR_SUCCESS)
      file.verification = Verify(file.digests, file.expected);
    _files.push_back(std::move(file));
  }
  _entries = {};
}
