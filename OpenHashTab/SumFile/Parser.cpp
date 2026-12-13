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
#include <cassert>

using namespace sumfile;
using namespace sumfile::detail;

namespace {
  constexpr Format k_formats[] = {
    Format::CertUtil,
    Format::Table,
    Format::Delimited,
    Format::Properties,
    Format::Links,
    Format::Digests,
    Format::Sums,
    Format::Listing,
    Format::Sfv,
  };

  constexpr size_t k_format_count = std::size(k_formats);

  constexpr size_t Index(Format format) {
    return static_cast<size_t>(format) - 1;
  }

  constexpr bool IsControl(uint32_t c) {
    return (c < 0x20 && !IsBlank(c)) || c == 0x7F;
  }

  // Detects UTF-16 via BOM or alternating NUL bytes in ASCII text; rejects NULs in 8-bit input.
  bool DetectEncoding(std::span<const uint8_t> data, Encoding& encoding) {
    if (data.size() >= 2 && data[0] == 0xFF && data[1] == 0xFE) {
      encoding = Encoding::Utf16LE;
      return true;
    }
    if (data.size() >= 2 && data[0] == 0xFE && data[1] == 0xFF) {
      encoding = Encoding::Utf16BE;
      return true;
    }
    size_t zeros[2]{};
    for (size_t i = 0; i < std::min(data.size(), 256uz); ++i)
      if (data[i] == 0)
        ++zeros[i % 2];
    if (zeros[0] == zeros[1]) {
      encoding = Encoding::Bytes;
      return zeros[0] == 0;
    }
    encoding = zeros[1] > zeros[0] ? Encoding::Utf16LE : Encoding::Utf16BE;
    return true;
  }

  // Strips PGP clearsign/armor wrappers and signify headers around checksum text.
  class Envelope {
    enum class State : uint8_t {
      Text,
      Headers,
      Armor,
      SkipLine,
    };

    State _state{};
    bool _signed{};

  public:
    // Returns false for envelope lines; removes PGP dash-escaping ("- ") from signed body lines.
    bool Filter(const Text& text, Range& line) {
      const auto r = Trim(text, line);
      switch (_state) {
      case State::Headers:
        if (r.Empty())
          _state = State::Text;
        return false;
      case State::Armor:
        if (StartsWith(text, r, "-----END "))
          _state = State::Text;
        return false;
      case State::SkipLine:
        _state = State::Text;
        return false;
      case State::Text:
        break;
      }

      if (StartsWith(text, r, "-----BEGIN ") && EndsWith(text, r, "-----")) {
        // Only SIGNED MESSAGE has body text; other armor blocks are skipped until END.
        _signed = EndsWith(text, r, " SIGNED MESSAGE-----");
        _state = _signed ? State::Headers : State::Armor;
        return false;
      }
      // signify header: skip this comment and the signature line after it.
      if (StartsWith(text, r, "untrusted comment:")) {
        _state = State::SkipLine;
        return false;
      }
      if (_signed && StartsWith(text, line, "- "))
        line.begin += 2;
      return true;
    }
  };

  struct Grammars {
    CertUtilGrammar certutil;
    TableGrammar table;
    DelimitedGrammar delimited;
    PropertiesGrammar properties;
    LinksGrammar links;
    DigestsGrammar digests;
    SumsGrammar sums;
    ListingGrammar listing;
    SfvGrammar sfv;

    template <typename Fn>
    auto Visit(Format format, Fn&& fn) -> decltype(fn(sums)) {
      switch (format) {
      case Format::CertUtil:
        return fn(certutil);
      case Format::Table:
        return fn(table);
      case Format::Delimited:
        return fn(delimited);
      case Format::Properties:
        return fn(properties);
      case Format::Links:
        return fn(links);
      case Format::Digests:
        return fn(digests);
      case Format::Sums:
        return fn(sums);
      case Format::Listing:
        return fn(listing);
      case Format::Sfv:
        return fn(sfv);
      case Format::None:
        break;
      }
      return {};
    }
  };

  struct Tally {
    size_t entries{};
    size_t parts{};
    size_t unfit{};
    bool alive{};
    bool overflowed{};
  };

  using Tallies = std::array<Tally, k_format_count>;

  // Feeds each line to all active formats in the bitmask, dropping any that reject a line or exceed limits.
  Tallies Run(const Text& text, const Options& options, unsigned formats, EntryCallback* callback, void* context) {
    struct Candidate {
      Out out;
      size_t gap{};
    };

    const Out out{text, options.limits.max_entries, callback, context};
    std::array<Candidate, k_format_count> candidates{
      {{out}, {out}, {out}, {out}, {out}, {out}, {out}, {out}, {out}}
    };
    Tallies tallies{};
    Grammars grammars;
    Envelope envelope;

    const auto drop = [&](Format format) {
      formats &= ~(1u << Index(format));
      tallies[Index(format)].overflowed = candidates[Index(format)].out.Overflowed();
    };

    const auto size = text.Size();
    for (Pos pos = 0; pos < size && formats;) {
      auto end = pos;
      for (; end < size; ++end) {
        const auto c = text[end];
        if (c == '\n' || c == '\r')
          break;
        // Allow trailing DOS EOF (^Z).
        if (c == 0x1A && end + 1 == size)
          break;
        if (IsControl(c) || end - pos == options.limits.max_line_length)
          return tallies;
      }
      auto next = end;
      if (next < size) {
        ++next;
        if (text[end] == '\r' && next < size && text[next] == '\n')
          ++next;
      }
      Range line{pos, end};
      const auto length = next - pos;
      pos = next;

      // Strip BOM at line start (handles concatenated files).
      if (text.IsWide() ? !line.Empty() && text[line.begin] == 0xFEFF : StartsWith(text, line, "\xEF\xBB\xBF"))
        line.begin += text.IsWide() ? 1 : 3;

      const auto is_text = envelope.Filter(text, line);
      for (const auto format : k_formats) {
        if (!(formats & 1u << Index(format)))
          continue;
        auto& candidate = candidates[Index(format)];
        const auto before = candidate.out.Count();
        const auto made = !is_text ? Line::Aside : grammars.Visit(format, [&](auto& grammar) {
          return grammar.Feed(text, line, candidate.out);
        });
        auto& tally = tallies[Index(format)];
        tally.parts += made == Line::Part;
        tally.unfit += made == Line::Unfit;
        candidate.gap = candidate.out.Count() == before ? candidate.gap + length : 0;
        const auto fits = made != Line::Unfit || options.lenient;
        if (!fits || candidate.gap > options.limits.max_gap || candidate.out.Overflowed())
          drop(format);
      }
    }

    for (const auto format : k_formats) {
      if (!(formats & 1u << Index(format)))
        continue;
      auto& candidate = candidates[Index(format)];
      auto& tally = tallies[Index(format)];
      const auto fits = grammars.Visit(format, [&](auto& grammar) { return grammar.Finish(text, candidate.out); });
      tally.unfit += !fits;
      if ((!fits && !options.lenient) || candidate.out.Overflowed()) {
        drop(format);
        continue;
      }
      tally.alive = true;
      tally.entries = candidate.out.Count();
    }
    return tallies;
  }

  void AppendEscaped(std::string& out, std::string_view bytes) {
    out += bytes;
  }

  // Decodes percent-escaped UTF-8 bytes into UTF-16.
  void AppendEscaped(std::u16string& out, std::string_view bytes) {
    for (size_t i = 0; i < bytes.size();) {
      const auto lead = static_cast<uint8_t>(bytes[i]);
      const size_t length = lead < 0x80 ? 1 : lead < 0xC2 ? 0
                                            : lead < 0xE0 ? 2
                                            : lead < 0xF0 ? 3
                                            : lead < 0xF5 ? 4
                                                          : 0;
      auto valid = length != 0 && bytes.size() - i >= length;
      uint32_t c = length == 1 ? lead : lead & (0x7Fu >> length);
      for (size_t k = 1; valid && k < length; ++k) {
        const auto trail = static_cast<uint8_t>(bytes[i + k]);
        valid = (trail & 0xC0) == 0x80;
        c = c << 6 | (trail & 0x3F);
      }
      // Reject overlong encodings, surrogates, and out-of-range code points.
      if (length == 3)
        valid = valid && c >= 0x800 && (c < 0xD800 || c > 0xDFFF);
      if (length == 4)
        valid = valid && c >= 0x10000 && c <= 0x10FFFF;

      if (!valid) {
        out.push_back(u'\xFFFD');
        ++i;
      } else if (c >= 0x10000) {
        out.push_back(static_cast<char16_t>(0xD800 + ((c - 0x10000) >> 10)));
        out.push_back(static_cast<char16_t>(0xDC00 + ((c - 0x10000) & 0x3FF)));
        i += length;
      } else {
        out.push_back(static_cast<char16_t>(c));
        i += length;
      }
    }
  }

  template <typename String>
  String Decode(const Name& name) {
    using Escape = Name::Escape;
    using Char = typename String::value_type;

    const Text text{name.raw, name.encoding};
    const auto size = text.Size();
    String out;
    out.reserve(size);
    std::string escaped;
    for (Pos i = 0; i < size; ++i) {
      auto c = text[i];
      switch (name.escape) {
      case Escape::None:
        break;
      case Escape::Backslash:
        if (c == '\\' && i + 1 < size) {
          c = text[++i];
          c = c == 'n' ? '\n' : c == 'r' ? '\r'
                                         : c;
        }
        break;
      case Escape::Quote:
        if (c == '"' && i + 1 < size && text[i + 1] == '"')
          ++i;
        break;
      case Escape::Wrap:
        if (c == '\r' || c == '\n') {
          while (i + 1 < size && (text[i + 1] == '\r' || text[i + 1] == '\n'))
            ++i;
          for (size_t blanks = 0; blanks < name.indent && i + 1 < size && IsBlank(text[i + 1]); ++blanks)
            ++i;
          continue;
        }
        break;
      case Escape::PercentPlus:
        if (c == '+')
          c = ' ';
        [[fallthrough]];
      case Escape::Percent:
        escaped.clear();
        while (size - i >= 3 && text[i] == '%' && IsHex(text[i + 1]) && IsHex(text[i + 2])) {
          escaped.push_back(static_cast<char>(HexValue(text[i + 1]) << 4 | HexValue(text[i + 2])));
          i += 3;
        }
        if (!escaped.empty()) {
          AppendEscaped(out, escaped);
          --i; // compensate for loop increment
          continue;
        }
        break;
      }
      out.push_back(static_cast<Char>(c));
    }
    return out;
  }
} // namespace

std::string Name::Bytes() const {
  assert(encoding == Encoding::Bytes);
  return Decode<std::string>(*this);
}

std::u16string Name::Utf16() const {
  assert(encoding != Encoding::Bytes);
  return Decode<std::u16string>(*this);
}

Result sumfile::Parse(std::span<const uint8_t> data, const Options& options, EntryCallback* callback, void* context) {
  Result result;
  if (!DetectEncoding(data, result.encoding))
    return result;
  const Text text{data, result.encoding};

  // Pass 1: score all formats without emitting. Rank by entry lines (not entry count) so
  // multi-line formats aren't penalized against single-line ones. Pass 2 emits the winner.
  const auto tallies = Run(text, options, (1u << k_format_count) - 1, nullptr, nullptr);
  const auto better = [](const Tally& a, const Tally& b) {
    // Always prefer an exact match (no skipped lines) over a lenient one.
    if ((a.unfit == 0) != (b.unfit == 0))
      return a.unfit == 0;
    return a.parts != b.parts ? a.parts > b.parts : a.unfit < b.unfit;
  };
  const Tally* best = nullptr;
  auto format = Format::None;
  for (const auto candidate : k_formats) {
    const auto& tally = tallies[Index(candidate)];
    // If any format hit max_entries, report overflow rather than falling back to another format.
    if (tally.overflowed) {
      result.status = Status::TooManyEntries;
      return result;
    }
    if (tally.alive && tally.entries != 0 && (!best || better(tally, *best))) {
      best = &tally;
      format = candidate;
    }
  }
  if (!best)
    return result;

  result.status = Status::Ok;
  result.format = format;
  result.entries = best->entries;
  if (callback) {
    [[maybe_unused]] const auto again = Run(text, options, 1u << Index(result.format), callback, context);
    assert(again[Index(result.format)].alive && again[Index(result.format)].entries == result.entries);
  }
  return result;
}
