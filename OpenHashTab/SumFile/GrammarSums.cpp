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
  // Whether the escapes of an escaped line are the ones md5sum writes
  bool HasValidEscapes(const Text& text, Range name) {
    for (auto i = name.begin; i < name.end; ++i) {
      if (text[i] != '\\')
        continue;
      if (++i == name.end)
        return false;
      const auto c = text[i];
      if (c != '\\' && c != 'n' && c != 'r')
        return false;
    }
    return true;
  }

  bool IsNumber(const Text& text, Range token) {
    for (auto i = token.begin; i < token.end; ++i)
      if (!IsDigit(text[i]))
        return false;
    return !token.Empty();
  }

  // What may follow the algorithm in a comment that says what the digests after it are of
  bool IsDigestWord(const Text& text, Range word) {
    static constexpr std::string_view k_words[] = {"hash", "hashes", "sum", "sums", "checksum", "checksums", "digest", "digests"};
    return std::ranges::any_of(k_words, [&](std::string_view w) { return EqualsNoCase(text, word, w); });
  }
} // namespace

void Out::Emit(Range name, Name::Escape escape, size_t indent, Algorithm algorithm, const Digest& digest) {
  if (_count++ >= _limit || !_callback)
    return;

  if (algorithm == Algorithm::Sha3) {
    switch (digest.size) {
    case 28:
      algorithm = Algorithm::Sha3_224;
      break;
    case 32:
      algorithm = Algorithm::Sha3_256;
      break;
    case 48:
      algorithm = Algorithm::Sha3_384;
      break;
    case 64:
      algorithm = Algorithm::Sha3_512;
      break;
    default:
      algorithm = Algorithm::Unknown;
      break;
    }
  }

  Entry entry;
  entry.name.raw = _text->Bytes(name);
  entry.name.encoding = _text->GetEncoding();
  entry.name.escape = escape;
  entry.name.indent = static_cast<uint16_t>(std::min<size_t>(indent, UINT16_MAX));
  entry.algorithm = algorithm;
  entry.digest = digest;
  _callback(_context, entry);
}

bool detail::IsRule(const Text& text, Range line) {
  if (line.Size() < 3)
    return false;
  for (auto i = line.begin; i < line.end; ++i) {
    const auto c = text[i];
    if (c != '-' && c != '=' && c != '_' && c != '*' && c != '~' && c != '+' && !IsBlank(c))
      return false;
  }
  return true;
}

Range detail::CleanName(const Text& text, Range name) {
  name = Trim(text, name);
  // No file has a quote in its name on Windows, so these are around the name and not part of it
  if (name.Size() >= 2 && text[name.begin] == '"' && text[name.end - 1] == '"') {
    ++name.begin;
    --name.end;
  }
  return name;
}

bool detail::IsFileName(const Text& text, Range name) {
  for (auto i = name.begin; i < name.end; ++i) {
    const auto c = text[i];
    if (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*')
      return false;
    // Only after the letter of a drive
    if (c == ':' && (i != name.begin + 1 || !IsAlpha(text[name.begin])))
      return false;
  }
  return !name.Empty();
}

Line DigestsGrammar::Feed(const Text& text, Range line, Out& out) {
  const auto r = Trim(text, line);
  if (r.Empty() || IsComment(text, r) || StartsWith(text, r, "//"))
    return Line::Aside;
  auto algorithm = Algorithm::Unknown;
  Digest digest;
  if (!DecodeToken(text, r, algorithm, digest) && !DecodeHexGroups(text, r, digest))
    return Line::Unfit;
  out.Emit({}, algorithm, digest);
  return Line::Part;
}

void SumsGrammar::ReadHint(const Text& text, Range comment) {
  const auto corz = text[comment.begin] == '#';
  const auto body = Trim(text, {comment.begin + (text[comment.begin] == '/' ? 2 : 1), comment.end});
  auto name = body;
  if (const auto end = Find(text, body, '#'); corz && end != body.end) {
    // corz checksum has a line like "#md5#name#2010.07.28@13.45:52" in front of each of its hashes
    name.end = end;
  } else {
    // "# SHA512 HASH" is how the digests of the Gentoo releases are told apart
    name.end = TokenEnd(text, body.begin, body.end);
    const auto rest = Trim(text, {name.end, body.end});
    if (!rest.Empty() && !IsDigestWord(text, rest))
      return;
  }
  if (const auto algorithm = FindAlgorithm(text, name); algorithm != Algorithm::Unknown) {
    _hint[0] = algorithm;
    _hints = 1;
  }
}

// "SHA256 (name) = digest" of the BSD tools and "SHA256(name)= digest" of openssl
bool SumsGrammar::Tagged(const Text& text, Range line, bool escaped, Out& out) {
  auto i = line.begin;
  while (i < line.end && IsTagChar(text[i]))
    ++i;
  const Range tag{line.begin, i};
  i = SkipBlanks(text, i, line.end);
  if (tag.Empty() || tag.Size() > 32 || i == line.end || text[i] != '(')
    return false;

  // The name may have parentheses in it, so it goes up to the last one that closes
  const auto name_begin = i + 1;
  auto close = line.end;
  while (close > name_begin && text[close - 1] != ')')
    --close;
  if (close == name_begin)
    return false;

  i = SkipBlanks(text, close, line.end);
  if (i == line.end || text[i] != '=')
    return false;
  const Range value{SkipBlanks(text, i + 1, line.end), line.end};
  Digest digest;
  // openssl dgst -c has a colon between the bytes
  if (!DecodeDigest(text, value, digest) && !DecodeHexGroups(text, value, digest))
    return false;

  auto algorithm = FindAlgorithm(text, tag);
  if (algorithm == Algorithm::Unknown && tag.Size() > 3 && EqualsNoCase(text, {tag.end - 3, tag.end}, "_le")) {
    // xxhsum --little-endian has the bytes of its digests the other way around, and says so
    algorithm = FindAlgorithm(text, {tag.begin, tag.end - 3});
    if (algorithm != Algorithm::Xxh32 && algorithm != Algorithm::Xxh64 && algorithm != Algorithm::Xxh3_64 && algorithm != Algorithm::Xxh3_128)
      algorithm = Algorithm::Unknown;
    else
      std::reverse(digest.bytes.begin(), digest.bytes.begin() + digest.size);
  }
  auto name = CleanName(text, {name_begin, close - 1});
  if (!Fits(algorithm, digest) || name.Empty() || (escaped && !HasValidEscapes(text, name)))
    return false;
  // What md5sum and openssl call their standard input
  if (EqualsNoCase(text, name, "-") || (text[tag.end] == '(' && EqualsNoCase(text, name, "stdin")))
    name = {};
  out.Emit(name, escaped ? Name::Escape::Backslash : Name::Escape::None, 0, algorithm, digest);
  return true;
}

// "digest  name" and "digest *name" of md5sum, "digest name" of md5 -r and fciv
bool SumsGrammar::Untagged(const Text& text, Range line, bool escaped, Out& out) {
  std::array<Digest, k_max_digests> digests;
  std::array<Algorithm, k_max_digests> algorithms{};
  auto i = TokenEnd(text, line.begin, line.end);

  // md5deep -z has the size of the file in front. That may look like a short digest, but not with a long one
  // and then a name after it. A table of Get-FileHash without its header has the algorithm there.
  auto leading = Algorithm::Unknown;
  if (const auto named = FindAlgorithm(text, {line.begin, i}); named != Algorithm::Unknown || IsNumber(text, {line.begin, i})) {
    const auto next = SkipBlanks(text, i, line.end);
    const auto next_end = TokenEnd(text, next, line.end);
    if (next_end != line.end && DecodeToken(text, {next, next_end}, algorithms[0], digests[0]) && (named == Algorithm::Unknown ? digests[0].size >= 16 : Fits(named, digests[0]))) {
      line.begin = next;
      i = next_end;
      leading = named;
    }
  }

  if (!DecodeToken(text, {line.begin, i}, algorithms[0], digests[0]))
    return false;
  if (algorithms[0] == Algorithm::Unknown)
    algorithms[0] = leading;
  size_t count = 1;

  // fciv -both has a digest of each algorithm in front of the name, a blank apart. A name could start like that
  // as well, but hardly with as many digits as the digests that are told apart by their size.
  while (count < k_max_digests && i + 1 < line.end && !IsBlank(text[i + 1])) {
    const auto end = TokenEnd(text, i + 1, line.end);
    if (end == line.end || !DecodeToken(text, {i + 1, end}, algorithms[count], digests[count]) || digests[count].size < 16)
      break;
    ++count;
    i = end;
  }

  // md5sum has a blank and then either another one or an asterisk, the others just a blank. More of them are
  // taken for padding rather than for a name that starts with blanks.
  auto name_begin = SkipBlanks(text, i, line.end);
  if (name_begin == i || name_begin == line.end)
    return false;
  auto marked = Algorithm::Unknown;
  if (text[name_begin] == '*') {
    ++name_begin;
  } else if (text[name_begin] == '?') {
    // ExactFile names the algorithm of anything but MD5 like this: "digest ?SHA256*name"
    const Range mark{name_begin + 1, std::min(line.end, name_begin + 26)};
    if (const auto star = Find(text, mark, '*'); star != mark.end) {
      marked = FindAlgorithm(text, {mark.begin, star});
      if (marked == Algorithm::Unknown || count != 1 || !Fits(marked, digests[0]))
        return false;
      name_begin = star + 1;
    }
  }

  auto name = CleanName(text, {name_begin, line.end});
  if (name.Empty() || (escaped && !HasValidEscapes(text, name)))
    return false;
  // This is what md5sum calls its standard input. The table without its header still has its names cut off.
  if ((name.Size() == 1 && text[name.begin] == '-') || (leading != Algorithm::Unknown && IsTruncated(text, name)))
    name = {};

  for (size_t k = 0; k < count; ++k) {
    auto algorithm = algorithms[k];
    if (algorithm == Algorithm::Unknown)
      algorithm = marked;
    if (algorithm == Algorithm::Unknown && _hints == count && Fits(_hint[k], digests[k]))
      algorithm = _hint[k];
    out.Emit(name, escaped ? Name::Escape::Backslash : Name::Escape::None, 0, algorithm, digests[k]);
  }
  return true;
}

// A line of nothing but algorithms, like the one fciv -both has above its two columns of digests
bool SumsGrammar::Heading(const Text& text, Range line) {
  if (IsRule(text, line))
    return true;
  std::array<Algorithm, k_max_digests> algorithms{};
  size_t count = 0;
  for (auto i = line.begin; i < line.end;) {
    const auto end = TokenEnd(text, i, line.end);
    const auto algorithm = FindAlgorithm(text, {i, text[end - 1] == ':' ? end - 1 : end});
    if (algorithm == Algorithm::Unknown || count == k_max_digests)
      return false;
    algorithms[count++] = algorithm;
    i = SkipBlanks(text, end, line.end);
  }
  _hint = algorithms;
  _hints = count;
  return true;
}

Line SumsGrammar::Feed(const Text& text, Range line, Out& out) {
  auto r = Trim(text, line);
  if (r.Empty())
    return Line::Aside;
  if (IsComment(text, r) || StartsWith(text, r, "//")) {
    ReadHint(text, r);
    return Line::Aside;
  }
  // md5sum starts the line with a backslash if it had to escape something in the name
  const auto escaped = text[r.begin] == '\\';
  if (escaped)
    ++r.begin;
  if (Tagged(text, r, escaped, out) || Untagged(text, r, escaped, out))
    return Line::Part;
  return !escaped && Heading(text, r) ? Line::Aside : Line::Unfit;
}

Line SfvGrammar::Feed(const Text& text, Range line, Out& out) {
  const auto r = Trim(text, line);
  // SFV has a semicolon in front of its comments. A number sign is taken for the same, but only with a blank
  // after it, as it may also be what a name like "#1.mp3" starts with.
  if (r.Empty() || text[r.begin] == ';' || (text[r.begin] == '#' && (r.Size() == 1 || IsBlank(text[r.begin + 1]))))
    return Line::Aside;
  // The name may have blanks in it, so the line is read from its end. rhash has a digest of each algorithm
  // there. A name may end in what could be a short digest as well, so those are only taken for one next to a
  // digest of a size that tells it is one.
  std::array<Digest, k_max_digests> digests;
  std::array<Algorithm, k_max_digests> algorithms{};
  size_t count = 0;
  auto end = r.end;
  while (count < k_max_digests) {
    const auto token = TokenBegin(text, r.begin, end);
    if (token == r.begin || !DecodeToken(text, {token, end}, algorithms[count], digests[count]))
      break;
    if (count != 0 && digests[count].size < 16 && digests[0].size < 16)
      break;
    ++count;
    end = SkipBlanksBack(text, r.begin, token);
  }
  const auto name = CleanName(text, {r.begin, end});
  // A digest after an equals sign is how the tagged lines of sums end
  if (count == 0 || !IsFileName(text, name) || text[name.end - 1] == '=')
    return Line::Unfit;
  while (count-- != 0)
    out.Emit(name, algorithms[count], digests[count]);
  return Line::Part;
}

bool ListingGrammar::Close(Out& out) {
  if (!_open)
    return true;
  _open = false;
  Digest digest;
  if (!_digits.Finish(digest) || !Fits(_algorithm, digest))
    return false;
  out.Emit(_name, _algorithm, digest);
  return true;
}

Line ListingGrammar::Feed(const Text& text, Range line, Out& out) {
  const auto r = Trim(text, line);
  // gpg breaks a long digest into lines. After a long name, the digest is in lines of its own altogether.
  if (_open && IsHexGroups(text, r)) {
    _digits.Append(text, r);
    return Line::Part;
  }
  // If what was before the line turns out to be no entry, the line is still read, as it is not what is wrong
  const auto closed = Close(out);
  const auto made = r.Empty() || IsComment(text, r) ? Line::Aside : Open(text, r);
  return closed ? made : Line::Unfit;
}

Line ListingGrammar::Open(const Text& text, Range r) {
  // The name can have a colon in it, so the line is read from its end: digits in groups, and the colon in front
  auto digits = r.end;
  while (digits > r.begin && (IsHex(text[digits - 1]) || IsBlank(text[digits - 1])))
    --digits;
  if (digits == r.begin)
    return Line::Unfit;
  auto name_end = digits - 1;
  auto algorithm = Algorithm::Unknown;
  if (text[name_end] == '=') {
    // gpg --print-mds has the algorithm in between: "name:    MD5 = ..."
    const auto tag_end = SkipBlanksBack(text, r.begin, name_end);
    auto tag_begin = tag_end;
    while (tag_begin > r.begin && IsTagChar(text[tag_begin - 1]))
      --tag_begin;
    algorithm = FindAlgorithm(text, {tag_begin, tag_end});
    name_end = SkipBlanksBack(text, r.begin, tag_begin);
    if (algorithm == Algorithm::Unknown || name_end == r.begin)
      return Line::Unfit;
    --name_end;
  }
  if (text[name_end] != ':')
    return Line::Unfit;
  const auto name = CleanName(text, {r.begin, name_end});
  // What is named like a property is one, and not a file
  if (!IsFileName(text, name) || ClassifyField(text, name).field != Field::Other)
    return Line::Unfit;

  _digits = {};
  _digits.Append(text, {digits, r.end});
  _name = name;
  _algorithm = algorithm;
  _open = true;
  return digits == r.end ? Line::Aside : Line::Part;
}

// ed2k://|file|name|size|hash|/, with more fields like h=<AICH> after the hash
bool LinksGrammar::Ed2k(const Text& text, Range link, Out& out) {
  const auto name_end = Find(text, link, '|');
  const auto size_end = name_end == link.end ? link.end : Find(text, {name_end + 1, link.end}, '|');
  const auto hash_end = size_end == link.end ? link.end : Find(text, {size_end + 1, link.end}, '|');
  if (hash_end == link.end)
    return false;
  const Range name{link.begin, name_end};
  const Range size{name_end + 1, size_end};
  Digest digest;
  if (name.Empty() || size.Empty() || !DecodeHex(text, {size_end + 1, hash_end}, digest) || digest.size != 16)
    return false;
  for (auto i = size.begin; i < size.end; ++i)
    if (!IsDigit(text[i]))
      return false;

  const auto escape = Find(text, name, '%') == name.end ? Name::Escape::None : Name::Escape::Percent;
  out.Emit(name, escape, 0, Algorithm::Ed2k, digest);
  for (auto i = hash_end + 1; i < link.end;) {
    const auto end = Find(text, {i, link.end}, '|');
    if (StartsWithNoCase(text, {i, end}, "h=") && DecodeBase32(text, {i + 2, end}, digest) && digest.size == 20)
      out.Emit(name, escape, 0, Algorithm::Aich, digest);
    i = end == link.end ? end : end + 1;
  }
  return true;
}

// magnet:?dn=name&xt=urn:kind:digest, with any number of xt, and other parameters
bool LinksGrammar::Magnet(const Text& text, Range link, Out& out) {
  std::array<Digest, k_max_digests> digests;
  std::array<Algorithm, k_max_digests> algorithms{};
  size_t count = 0;
  Range name{};
  const auto add = [&](Algorithm algorithm, Range digits) {
    if (count == k_max_digests || !DecodeDigest(text, digits, digests[count]) || !Fits(algorithm, digests[count]))
      return false;
    algorithms[count++] = algorithm;
    return true;
  };

  for (auto i = link.begin; i < link.end;) {
    const auto end = Find(text, {i, link.end}, '&');
    const auto equals = Find(text, {i, end}, '=');
    const Range key{i, equals};
    const Range value{equals == end ? end : equals + 1, end};
    i = end == link.end ? end : end + 1;

    if (EqualsNoCase(text, key, "dn")) {
      name = value;
      continue;
    }
    // More than one is told apart by a number, as in xt.1
    if (!StartsWithNoCase(text, key, "xt") || !StartsWithNoCase(text, value, "urn:"))
      continue;
    // The kind may have a colon of its own, as tree:tiger has, so the digest is what is after the last one
    auto colon = value.end;
    while (colon > value.begin + 4 && text[colon - 1] != ':')
      --colon;
    if (colon == value.begin + 4)
      continue;
    const Range kind{value.begin + 4, colon - 1};
    const Range digits{colon, value.end};
    if (EqualsNoCase(text, kind, "bitprint")) {
      // SHA-1 and Tiger tree hash with a dot in between
      const auto dot = Find(text, digits, '.');
      if (dot == digits.end || !add(Algorithm::Sha1, {digits.begin, dot}) || !add(Algorithm::Tth, {dot + 1, digits.end}))
        return false;
      continue;
    }
    const auto algorithm = EqualsNoCase(text, kind, "tree:tiger") ? Algorithm::Tth : FindAlgorithm(text, kind);
    // That of a torrent is not of the file
    if (algorithm != Algorithm::Unknown && algorithm != Algorithm::Btih && !add(algorithm, digits))
      return false;
  }
  if (count == 0)
    return false;

  const auto escaped = Find(text, name, '%') != name.end || Find(text, name, '+') != name.end;
  for (size_t k = 0; k < count; ++k)
    out.Emit(name, escaped ? Name::Escape::PercentPlus : Name::Escape::None, 0, algorithms[k], digests[k]);
  return true;
}

Line LinksGrammar::Feed(const Text& text, Range line, Out& out) {
  static constexpr std::string_view k_ed2k = "ed2k://|file|";
  static constexpr std::string_view k_magnet = "magnet:?";

  const auto r = Trim(text, line);
  if (r.Empty() || text[r.begin] == '#')
    return Line::Aside;
  auto fits = false;
  if (StartsWithNoCase(text, r, k_ed2k))
    fits = Ed2k(text, {r.begin + k_ed2k.size(), r.end}, out);
  else if (StartsWithNoCase(text, r, k_magnet))
    fits = Magnet(text, {r.begin + k_magnet.size(), r.end}, out);
  return fits ? Line::Part : Line::Unfit;
}
