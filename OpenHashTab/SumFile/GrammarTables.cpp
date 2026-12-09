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
  // Dashes in at least two groups, which is what is between the titles of a table and its rows
  bool IsTableRule(const Text& text, Range line) {
    size_t groups = 0;
    for (auto i = line.begin; i < line.end;) {
      if (text[i] != '-')
        return false;
      while (i < line.end && text[i] == '-')
        ++i;
      ++groups;
      i = SkipBlanks(text, i, line.end);
    }
    return groups >= 2;
  }

  bool IsHexRun(const Text& text, Range range) {
    for (auto i = range.begin; i < range.end; ++i)
      if (!IsHex(text[i]))
        return false;
    return !range.Empty();
  }

  // Adds the hex digits to those that the digest has already. Too many end up as one more than a digest can have.
  void AppendHex(const Text& text, Range range, Digest& digest, uint16_t& digits) {
    for (auto i = range.begin; i < range.end; ++i) {
      if (digits < 2 * k_max_digest_size) {
        auto& byte = digest.bytes[digits / 2];
        const auto value = HexValue(text[i]);
        byte = static_cast<uint8_t>(digits % 2 ? byte | value : value << 4);
      }
      if (digits <= 2 * k_max_digest_size)
        ++digits;
    }
  }

  // Which of the columns has the names, count if none does. One with the path is taken over one without.
  template <typename Kind>
  size_t FindNameColumn(size_t count, Kind&& kind) {
    auto name = count;
    for (size_t i = 0; i < count; ++i) {
      if (kind(i).field == Field::Path)
        return i;
      if (kind(i).field == Field::Name && name == count)
        name = i;
    }
    return name;
  }

  template <typename Kind>
  bool HasDigestColumn(size_t count, Kind&& kind) {
    for (size_t i = 0; i < count; ++i)
      if (kind(i).field == Field::Hash || kind(i).field == Field::Digest)
        return true;
    return false;
  }

  // The fields of a line of a delimited file
  struct Fields {
    const Text& text;
    Pos pos;
    Pos end;
    uint32_t delimiter;
    bool quotes;
    // Whether there is another field after the one that was read last
    bool more{true};
    // About the field that was read last
    bool quoted{};
    bool escaped{};
    // Set if the line is not one of fields, because of a quote that does not end or has something after it
    bool bad{};

    Pos SkipPadding(Pos i) const {
      while (i < end && IsBlank(text[i]) && text[i] != delimiter)
        ++i;
      return i;
    }

    bool Next(Range& field) {
      if (!more)
        return false;
      quoted = false;
      escaped = false;
      auto i = SkipPadding(pos);
      if (quotes && i < end && text[i] == '"') {
        quoted = true;
        const auto begin = ++i;
        for (;; ++i) {
          if (i == end) {
            bad = true;
            more = false;
            return false;
          }
          if (text[i] != '"')
            continue;
          if (i + 1 == end || text[i + 1] != '"')
            break;
          escaped = true;
          ++i;
        }
        field = {begin, i};
        i = SkipPadding(i + 1);
        if (i == end) {
          more = false;
        } else if (text[i] == delimiter) {
          pos = i + 1;
        } else {
          bad = true;
          more = false;
          return false;
        }
        return true;
      }

      i = Find(text, {pos, end}, delimiter);
      field = Trim(text, {pos, i});
      if (i == end)
        more = false;
      else
        pos = i + 1;
      return true;
    }
  };
} // namespace

bool Cells::Add(const Text& text, FieldKind kind, size_t column, Range cell) {
  if (cell.Empty())
    return true;
  switch (kind.field) {
  case Field::Algorithm:
    algorithm = FindAlgorithm(text, cell);
    return true;
  case Field::Hash:
  case Field::Digest:
    if (count == k_max_digests)
      return false;
    algorithms[count] = Algorithm::Unknown;
    digits[count] = 0;
    if (IsHexRun(text, cell))
      AppendHex(text, cell, digests[count], digits[count]);
    else if (!DecodeToken(text, cell, algorithms[count], digests[count]))
      return false;
    if (kind.field == Field::Digest)
      algorithms[count] = kind.algorithm;
    columns[count++] = column;
    return true;
  case Field::Other:
  case Field::Name:
  case Field::Path:
    break;
  }
  return true;
}

bool Cells::Continue(const Text& text, size_t column, Range cell) {
  for (size_t i = 0; i < count; ++i) {
    if (columns[i] != column || digits[i] == 0)
      continue;
    if (!IsHexRun(text, cell))
      return false;
    AppendHex(text, cell, digests[i], digits[i]);
    return true;
  }
  return false;
}

bool Cells::Emit(Out& out, Range name, Name::Escape escape) {
  for (size_t i = 0; i < count; ++i) {
    if (digits[i] != 0) {
      if (digits[i] % 2 || !IsDigestSize(digits[i] / 2))
        return false;
      digests[i].size = static_cast<uint8_t>(digits[i] / 2);
    }
    if (algorithms[i] == Algorithm::Unknown)
      algorithms[i] = algorithm;
    if (!Fits(algorithms[i], digests[i]))
      return false;
  }
  for (size_t i = 0; i < count; ++i)
    out.Emit(name, escape, 0, algorithms[i], digests[i]);
  return true;
}

bool detail::IsTruncated(const Text& text, Range name) {
  if (EndsWith(text, name, "..."))
    return true;
  return text.IsWide() ? !name.Empty() && text[name.end - 1] == 0x2026 : EndsWith(text, name, "\xE2\x80\xA6");
}

bool TableGrammar::ReadHeader(const Text& text, Range titles, Range rule) {
  // A column starts where the dashes under its title do. That is where its values start as well, except for
  // numbers, which are aligned to the other side and of no interest.
  _count = 0;
  std::array<size_t, k_max_columns> dashes{};
  for (auto i = SkipBlanks(text, rule.begin, rule.end); i < rule.end;) {
    if (_count == k_max_columns)
      return false;
    _columns[_count].begin = i - rule.begin;
    while (i < rule.end && text[i] == '-')
      ++i;
    dashes[_count] = i - rule.begin - _columns[_count].begin;
    ++_count;
    i = SkipBlanks(text, i, rule.end);
  }

  // PowerShell has as many dashes as the title is long, 7z as the column is wide
  auto as_titles = true;
  for (size_t i = 0; i < _count; ++i) {
    const auto begin = std::min(titles.begin + _columns[i].begin, titles.end);
    const auto end = i + 1 < _count ? std::min(titles.begin + _columns[i + 1].begin, titles.end) : titles.end;
    const auto title = Trim(text, {begin, end});
    _columns[i].kind = ClassifyField(text, title);
    as_titles = as_titles && title.Size() == dashes[i];
  }
  const auto kind = [this](size_t i) { return _columns[i].kind; };
  _name = FindNameColumn(_count, kind);
  // Of columns after that of the names there is no telling where they are in a line that goes on
  _wraps = as_titles && _name + 1 >= _count;
  _has_row = false;
  return HasDigestColumn(_count, kind);
}

bool TableGrammar::Flush(Out& out) {
  if (!_has_row)
    return true;
  _has_row = false;
  return _row.Emit(out, _row_name, Name::Escape::None);
}

Line TableGrammar::Continue(const Text& text, Range line) {
  const auto end = SkipBlanksBack(text, line.begin, line.end);
  const auto column_begin = [&](size_t i) { return std::min(line.begin + _columns[i].begin, end); };

  auto made = Line::Aside;
  for (size_t i = 0; i < std::min(_name, _count); ++i) {
    const auto cell = Trim(text, {column_begin(i), i + 1 < _count ? column_begin(i + 1) : end});
    const auto field = _columns[i].kind.field;
    if (cell.Empty() || (field != Field::Hash && field != Field::Digest))
      continue;
    if (!_row.Continue(text, i, cell))
      return Line::Unfit;
    made = Line::Part;
  }
  // A name is broken at blanks where it has them, and they are not kept everywhere. So there is no telling how
  // its lines go together again, and the row is left without it.
  if (_name != _count && column_begin(_name) != end)
    _row_name = {};
  return made;
}

Line TableGrammar::Row(const Text& text, Range line, Out& out) {
  // A line that goes on with the cells of the row before it has nothing in the first column
  const auto second = std::min(line.begin + _columns[1].begin, line.end);
  if (_wraps && _has_row && SkipBlanks(text, line.begin, second) == second)
    return Continue(text, line);

  // If the row before turns out to be none, this one is still read, as it is not what is wrong
  const auto flushed = Flush(out);
  Cells cells;

  // A name can be of any width, and of more bytes than characters. So the columns after it are not where the
  // header has them, and are taken from the end of the line instead, a word for each.
  const auto end = SkipBlanksBack(text, line.begin, line.end);
  auto right = end;
  for (auto i = _name + 1; i < _count; ++i)
    right = SkipBlanksBack(text, line.begin, TokenBegin(text, line.begin, right));

  // Where the column is, or after the cell before it if that one is wider than its column
  auto left = line.begin;
  const auto column_begin = [&](size_t i) { return std::clamp(line.begin + _columns[i].begin, left, right); };

  for (size_t i = 0; i < std::min(_name, _count); ++i) {
    const auto limit = i + 1 < _count ? column_begin(i + 1) : right;
    const auto token = SkipBlanks(text, column_begin(i), limit);
    // Nothing in the column is an empty cell. Otherwise the cell is a word, which may go beyond the column.
    const Range cell{token, token == limit ? limit : TokenEnd(text, token, right)};
    if (!cells.Add(text, _columns[i].kind, i, cell))
      return Line::Unfit;
    left = cell.end;
  }

  Range name{};
  if (_name != _count) {
    name = CleanName(text, {column_begin(_name), right});
    if (IsTruncated(text, name))
      name = {};
  }

  auto token = right;
  for (auto i = _name + 1; i < _count; ++i) {
    token = SkipBlanks(text, token, end);
    const auto token_end = TokenEnd(text, token, end);
    if (!cells.Add(text, _columns[i].kind, i, {token, token_end}))
      return Line::Unfit;
    token = token_end;
  }

  _row = cells;
  _row_name = name;
  _has_row = true;
  if (!flushed)
    return Line::Unfit;
  // 7z lists folders as well, with nothing where the digest goes
  return cells.count ? Line::Part : Line::Aside;
}

Line TableGrammar::Feed(const Text& text, Range line, Out& out) {
  const auto r = Trim(text, line);
  switch (_stage) {
  case Stage::Outside:
    if (r.Empty())
      return Line::Aside;
    if (_has_previous && IsTableRule(text, r) && ReadHeader(text, _previous, line)) {
      _stage = Stage::Rows;
      return Line::Aside;
    }
    _previous = line;
    _has_previous = true;
    return ++_outside <= k_max_outside ? Line::Aside : Line::Unfit;
  case Stage::Rows:
    // The tables of PowerShell end at a blank line, and another one may follow
    if (r.Empty()) {
      _stage = Stage::Outside;
      _has_previous = false;
      return Flush(out) ? Line::Aside : Line::Unfit;
    }
    if (IsTableRule(text, r)) {
      _stage = Stage::Closed;
      return Flush(out) ? Line::Aside : Line::Unfit;
    }
    return Row(text, line, out);
  case Stage::Closed:
    break;
  }
  return r.Empty() || ++_outside <= k_max_outside ? Line::Aside : Line::Unfit;
}

bool DelimitedGrammar::ReadHeader(const Text& text, Range line) {
  // The delimiter is the one of these that the header has the most of
  static constexpr uint32_t k_delimiters[] = {',', ';', '\t', '|'};
  size_t most = 0;
  uint32_t delimiter = 0;
  for (const auto candidate : k_delimiters) {
    size_t count = 0;
    auto quoted = false;
    for (auto i = line.begin; i < line.end; ++i) {
      const auto c = text[i];
      if (c == '"' && !_plain)
        quoted = !quoted;
      else if (c == candidate && !quoted)
        ++count;
    }
    if (count > most) {
      most = count;
      delimiter = candidate;
    }
  }
  if (most == 0)
    return false;

  Fields fields{text, line.begin, line.end, delimiter, !_plain};
  size_t count = 0;
  Range field;
  while (fields.Next(field)) {
    if (count == k_max_columns)
      return false;
    _columns[count++] = ClassifyField(text, field);
  }
  const auto kind = [this](size_t i) { return _columns[i]; };
  if (fields.bad || !HasDigestColumn(count, kind))
    return false;

  _count = count;
  _name = FindNameColumn(count, kind);
  _delimiter = delimiter;
  return true;
}

Line DelimitedGrammar::Row(const Text& text, Range line, Out& out) {
  Fields fields{text, line.begin, line.end, _delimiter, !_plain};
  Cells cells;
  Range name{};
  auto escape = Name::Escape::None;
  size_t column = 0;
  Range field;
  while (fields.Next(field)) {
    if (column == _count)
      return Line::Unfit;
    // A name in the last column has what is left of the line if that is not in quotes, so it may have the
    // delimiter in it. This is what hashdeep counts on.
    if (column + 1 == _count && column == _name && fields.more && !fields.quoted) {
      field = Trim(text, {field.begin, line.end});
      fields.more = false;
    }
    if (column == _name) {
      name = field;
      if (fields.escaped)
        escape = Name::Escape::Quote;
    } else if (!cells.Add(text, _columns[column], column, field)) {
      return Line::Unfit;
    }
    ++column;
  }
  if (fields.bad || column != _count || !cells.Emit(out, name, escape))
    return Line::Unfit;
  return cells.count ? Line::Part : Line::Aside;
}

Line DelimitedGrammar::Feed(const Text& text, Range line, Out& out) {
  auto r = Trim(text, line);
  if (r.Empty())
    return Line::Aside;
  if (StartsWith(text, r, "%%%%")) {
    // hashdeep starts with "%%%% HASHDEEP-1.0", and has its header in "%%%% size,md5,sha256,filename"
    _plain = true;
    r = Trim(text, {r.begin + 4, r.end});
    return StartsWithNoCase(text, r, "hashdeep") || ReadHeader(text, r) ? Line::Aside : Line::Unfit;
  }
  // "#TYPE ..." of Export-Csv, "## ..." of hashdeep
  if (text[r.begin] == '#')
    return Line::Aside;
  if (_delimiter != 0)
    return Row(text, line, out);
  // Not without the blanks around it, as a tab there is a delimiter
  return ReadHeader(text, line) ? Line::Aside : Line::Unfit;
}
