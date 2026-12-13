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
#include "Digest.h"

// Fixed-size line-by-line state machines for each checksum format.
// Finish() flushes any trailing record and returns false if it is incomplete or invalid.
namespace sumfile::detail {
  enum class Line : uint8_t {
    Unfit, // rejected line (or line following an invalid buffered record)
    Aside, // valid non-entry line (blank, comment, header, etc.)
    Part,  // line contributing to a digest entry
  };

  // Counts entries and forwards them to the optional callback up to the entry limit.
  class Out {
    const Text* _text;
    EntryCallback* _callback;
    void* _context;
    size_t _limit;
    size_t _count{};

  public:
    Out(const Text& text, size_t limit, EntryCallback* callback, void* context)
        : _text(&text)
        , _callback(callback)
        , _context(context)
        , _limit(limit) {}

    [[nodiscard]] size_t Count() const { return _count; }

    [[nodiscard]] bool Overflowed() const { return _count > _limit; }

    void Emit(Range name, Name::Escape escape, size_t indent, Algorithm algorithm, const Digest& digest);

    void Emit(Range name, Algorithm algorithm, const Digest& digest) {
      Emit(name, Name::Escape::None, 0, algorithm, digest);
    }
  };

  // Max digests per file/row (7z h -scrc* outputs 10).
  inline constexpr size_t k_max_digests = 16;

  constexpr bool IsTagChar(uint32_t c) {
    return IsAlnum(c) || c == '-' || c == '_' || c == '/' || c == '.';
  }

  // Expects a trimmed, non-empty line.
  inline bool IsComment(const Text& text, Range line) {
    return text[line.begin] == '#' || text[line.begin] == ';';
  }

  // True for visual separator lines (e.g. "----", "====").
  bool IsRule(const Text& text, Range line);

  // Trims whitespace and one pair of surrounding quotes.
  Range CleanName(const Text& text, Range name);

  // Validates Windows filename characters so loose formats don't swallow malformed lines.
  bool IsFileName(const Text& text, Range name);

  // True if name ends with "..." or U+2026 (PowerShell Format-Table truncation).
  bool IsTruncated(const Text& text, Range name);

  class DigestsGrammar {
  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out&) { return true; }
  };

  class SumsGrammar {
    // Algorithm hints from preceding comments or column headings.
    std::array<Algorithm, k_max_digests> _hint{};
    size_t _hints{};

    void ReadHint(const Text& text, Range comment);
    bool Tagged(const Text& text, Range line, bool escaped, Out& out);
    bool Untagged(const Text& text, Range line, bool escaped, Out& out);
    bool Heading(const Text& text, Range line);

  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out&) { return true; }
  };

  class SfvGrammar {
  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out&) { return true; }
  };

  class ListingGrammar {
    Range _name{};
    Algorithm _algorithm{};
    HexGroups _digits;
    bool _open{};

    Line Open(const Text& text, Range line);
    bool Close(Out& out);

  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out& out) { return Close(out); }
  };

  class LinksGrammar {
    bool Ed2k(const Text& text, Range link, Out& out);
    bool Magnet(const Text& text, Range link, Out& out);

  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out&) { return true; }
  };

  class CertUtilGrammar {
    Range _name{};
    Pos _name_after_file{}; // offset past leading "file " for Win7 spaced-byte output, or 0
    Algorithm _algorithm{};
    bool _announced{};

    void Announce(const Text& text, Range line);

  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out&) { return true; }
  };

  class PropertiesGrammar {
    struct Value {
      Range range;
      Algorithm algorithm;
      bool generic; // uses the record's Algorithm property
      bool wrapped;
    };

    enum class Last : uint8_t {
      None,
      Name,
      Digest,
      Other,
    };

    std::array<Value, k_max_digests> _digests{};
    size_t _count{};
    Range _name{};
    uint8_t _name_rank{}; // 2 for Path, 1 for Name (higher wins)
    bool _name_wrapped{};
    size_t _name_column{};
    Algorithm _algorithm{};
    bool _has_algorithm{};
    Last _last{};
    size_t _column{}; // value start column for wrapped continuation lines

    bool Flush(const Text& text, Out& out);

  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text& text, Out& out) { return Flush(text, out); }
  };

  // Buffered digest cells for one table or delimited row.
  struct Cells {
    std::array<Digest, k_max_digests> digests;
    std::array<Algorithm, k_max_digests> algorithms{};
    std::array<uint16_t, k_max_digests> digits{}; // hex digit counts (0 means already decoded as non-hex)
    std::array<size_t, k_max_digests> columns{};
    size_t count{};
    Algorithm algorithm{};

    bool Add(const Text& text, FieldKind kind, size_t column, Range cell);

    // Appends wrapped hex digits to an in-progress cell in column.
    bool Continue(const Text& text, size_t column, Range cell);

    bool Emit(Out& out, Range name, Name::Escape escape);
  };

  class TableGrammar {
    static constexpr size_t k_max_columns = 24;
    static constexpr size_t k_max_outside = 40; // max non-table lines (e.g. 7z banner/footer)

    enum class Stage : uint8_t {
      Outside,
      Rows,
      Closed, // past 7z's closing rule; trailing summary lines are ignored
    };

    struct Column {
      size_t begin; // offset from line start
      FieldKind kind;
    };

    Stage _stage{};
    Range _previous{}; // last non-blank line, candidate header titles
    bool _has_previous{};
    std::array<Column, k_max_columns> _columns{};
    size_t _count{};
    size_t _name{}; // name column index, or _count if absent
    size_t _outside{};
    bool _wraps{}; // Format-Table -Wrap mode (blank col 0 means continuation, not a 7z folder)
    Cells _row;
    Range _row_name{};
    bool _has_row{};

    bool ReadHeader(const Text& text, Range titles, Range rule);
    Line Row(const Text& text, Range line, Out& out);
    Line Continue(const Text& text, Range line);
    bool Flush(Out& out);

  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out& out) { return Flush(out); }
  };

  class DelimitedGrammar {
    static constexpr size_t k_max_columns = 32;

    std::array<FieldKind, k_max_columns> _columns{};
    size_t _count{};
    size_t _name{};
    uint32_t _delimiter{}; // 0 until header is parsed
    bool _plain{};         // hashdeep mode: no quoting, trailing name may contain delimiters

    bool ReadHeader(const Text& text, Range line);
    Line Row(const Text& text, Range line, Out& out);

  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out&) { return true; }
  };
} // namespace sumfile::detail
