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
#include "Grammar.h"

#include <algorithm>

using namespace sumfile;
using namespace sumfile::detail;

namespace {
  // Rejects overly long or non-identifier keys (e.g. sentences containing a colon).
  bool IsKey(const Text& text, Range key) {
    if (key.Empty() || key.Size() > 40)
      return false;
    for (auto i = key.begin; i < key.end; ++i) {
      const auto c = text[i];
      if (c < 0x80 && !IsAlnum(c) && !IsBlank(c) && c != '-' && c != '_' && c != '.' && c != '/' && c != '(' && c != ')')
        return false;
    }
    return true;
  }
} // namespace

// Parses header lines like "SHA256 hash of name:" (localized variants also end with ':').
void CertUtilGrammar::Announce(const Text& text, Range line) {
  static constexpr std::string_view k_hash_of = "hash of ";
  static constexpr std::string_view k_file = "file ";

  _name = {};
  _name_after_file = 0;
  _algorithm = Algorithm::Unknown;

  const auto body = Trim(text, {line.begin, line.end - 1});
  const auto token = TokenEnd(text, body.begin, body.end);
  const auto algorithm = FindAlgorithm(text, {body.begin, token});
  const Range rest{SkipBlanks(text, token, body.end), body.end};
  if (algorithm != Algorithm::Unknown && StartsWithNoCase(text, rest, k_hash_of)) {
    _algorithm = algorithm;
    _name = Trim(text, {rest.begin + k_hash_of.size(), rest.end});
    if (StartsWithNoCase(text, _name, k_file))
      _name_after_file = SkipBlanks(text, _name.begin + k_file.size(), _name.end);
    return;
  }

  // Fallback for localized output: extract the algorithm name, leave filename empty.
  for (auto i = body.begin; i < body.end;) {
    auto end = i;
    while (end < body.end && !IsBlank(text[end]) && text[end] != '-')
      ++end;
    if (const auto found = FindAlgorithm(text, {i, end}); found != Algorithm::Unknown) {
      _algorithm = found;
      return;
    }
    i = end;
    while (i < body.end && (IsBlank(text[i]) || text[i] == '-'))
      ++i;
  }
}

Line CertUtilGrammar::Feed(const Text& text, Range line, Out& out) {
  const auto r = Trim(text, line);
  if (r.Empty())
    return Line::Aside;
  // Skip CertUtil status/error lines.
  if (StartsWithNoCase(text, r, "certutil:")) {
    _announced = false;
    return Line::Aside;
  }

  if (_announced) {
    _announced = false;
    Digest digest;
    auto name = _name;
    if (!DecodeHex(text, r, digest)) {
      // Pre-Windows 10 prints space-separated bytes and prefixes the header name with "file ".
      if (!DecodeHexGroups(text, r, digest))
        return Line::Unfit;
      if (_name_after_file != 0)
        name.begin = _name_after_file;
    }
    if (!Fits(_algorithm, digest))
      return Line::Unfit;
    out.Emit(CleanName(text, name), _algorithm, digest);
    return Line::Part;
  }

  if (text[r.end - 1] != ':')
    return Line::Unfit;
  Announce(text, r);
  _announced = true;
  return Line::Aside;
}

bool PropertiesGrammar::Flush(const Text& text, Out& out) {
  auto good = true;
  for (const auto& value : std::span(_digests).first(_count)) {
    auto algorithm = value.generic ? _algorithm : value.algorithm;
    Digest digest;
    auto decoded = false;
    if (value.wrapped) {
      decoded = DecodeWrappedHex(text, value.range, digest);
    } else {
      auto named = Algorithm::Unknown;
      decoded = DecodeToken(text, value.range, named, digest) || DecodeHexGroups(text, value.range, digest);
      if (algorithm == Algorithm::Unknown)
        algorithm = named;
    }
    if (!decoded || !Fits(algorithm, digest)) {
      good = false;
      continue;
    }
    out.Emit(_name, _name_wrapped ? Name::Escape::Wrap : Name::Escape::None, _name_column, algorithm, digest);
  }

  _count = 0;
  _name = {};
  _name_rank = 0;
  _name_wrapped = false;
  _algorithm = Algorithm::Unknown;
  _has_algorithm = false;
  return good;
}

Line PropertiesGrammar::Feed(const Text& text, Range line, Out& out) {
  const auto r = Trim(text, line);
  // Records end on blank lines or separator rules (HashMyFiles).
  if (r.Empty() || IsRule(text, r)) {
    _last = Last::None;
    return Flush(text, out) ? Line::Aside : Line::Unfit;
  }

  const auto colon = Find(text, r, ':');
  const auto key = Trim(text, {r.begin, colon});
  const auto is_property = colon != r.end && IsKey(text, key);
  const auto kind = is_property ? ClassifyField(text, key) : FieldKind{};

  // PowerShell Format-List wraps long values indented to _column.
  // Skip known property fields so indented key/value formats (e.g. sigcheck) aren't misread as wraps.
  if (kind.field == Field::Other && _last != Last::None && _column != 0 && r.begin - line.begin >= _column) {
    if (_last == Last::Name) {
      _name.end = r.end;
      _name_wrapped = true;
    } else if (_last == Last::Digest) {
      auto& value = _digests[_count - 1];
      value.range.end = r.end;
      value.wrapped = true;
      return Line::Part;
    }
    return Line::Aside;
  }

  if (!is_property)
    return Line::Unfit;
  const auto value = Trim(text, {colon + 1, r.end});
  _column = value.Empty() ? 0 : value.begin - line.begin;
  _last = Last::Other;

  // A repeated field starts the next record; still parse this line even if flushing the old one fails.
  auto good = true;
  switch (kind.field) {
  case Field::Name:
  case Field::Path: {
    const uint8_t rank = kind.field == Field::Path ? 2 : 1;
    if (rank == _name_rank)
      good = Flush(text, out);
    if (rank > _name_rank && !value.Empty()) {
      _name = CleanName(text, value);
      _name_rank = rank;
      _name_wrapped = false;
      _name_column = _column;
      _last = Last::Name;
    }
    break;
  }
  case Field::Algorithm:
    if (_has_algorithm)
      good = Flush(text, out);
    _algorithm = FindAlgorithm(text, value);
    _has_algorithm = true;
    break;
  case Field::Hash:
  case Field::Digest: {
    // HashMyFiles prints empty values for disabled algorithms.
    if (value.Empty())
      break;
    const auto generic = kind.field == Field::Hash;
    const auto same_kind = [&](const Value& digest) { return digest.generic == generic && digest.algorithm == kind.algorithm; };
    if (std::ranges::any_of(std::span(_digests).first(_count), same_kind))
      good = Flush(text, out);
    if (_count == k_max_digests)
      return Line::Unfit;
    _digests[_count++] = {.range = value, .algorithm = kind.algorithm, .generic = generic, .wrapped = false};
    _last = Last::Digest;
    return good ? Line::Part : Line::Unfit;
  }
  case Field::Other:
    break;
  }
  return good ? Line::Aside : Line::Unfit;
}
