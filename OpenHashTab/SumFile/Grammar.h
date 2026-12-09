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

// The formats, each as a state machine that is fed the input a line at a time. Finish, at the end of the input, is
// false for a record that was left in a state that is no record. What they keep between lines is of a fixed size:
// positions in the input, and counters.
namespace sumfile::detail {
  // What a format makes of a line
  enum class Line : uint8_t {
    // It has no place for it. This is also what the line after a record that turned out to be none gets.
    Unfit,
    // A blank line, a comment, or anything else that is fine to have but is not of an entry
    Aside,
    // It has digits of a digest
    Part,
  };

  // Takes the entries, counts them, and hands them on if anyone wants them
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

    // Whether there were more entries than the limit. Those are not handed on.
    [[nodiscard]] bool Overflowed() const { return _count > _limit; }

    void Emit(Range name, Name::Escape escape, size_t indent, Algorithm algorithm, const Digest& digest);

    void Emit(Range name, Algorithm algorithm, const Digest& digest) {
      Emit(name, Name::Escape::None, 0, algorithm, digest);
    }
  };

  // The most digests that a line or a record may have for a file. 7z h can be asked for ten.
  inline constexpr size_t k_max_digests = 16;

  constexpr bool IsTagChar(uint32_t c) {
    return IsAlnum(c) || c == '-' || c == '_' || c == '/' || c == '.';
  }

  // For a line without the blanks around it
  inline bool IsComment(const Text& text, Range line) {
    return text[line.begin] == '#' || text[line.begin] == ';';
  }

  // Whether the line is one that is drawn to separate things
  bool IsRule(const Text& text, Range line);

  // The name without the blanks and the quotes around it
  Range CleanName(const Text& text, Range name);

  // Whether it can be the name of a file on Windows. The formats that take whatever is next to a digest for a
  // name need this to not take lines of the other formats that are not quite right.
  bool IsFileName(const Text& text, Range name);

  // Whether the name ends in an ellipsis, which is how Format-Table marks that it cut off what did not fit the
  // width it writes for
  bool IsTruncated(const Text& text, Range name);

  class DigestsGrammar {
  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out&) { return true; }
  };

  class SumsGrammar {
    // Algorithms that a comment or a heading gave for the digests of the lines after it, in their order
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
    // The entry that the lines after it may still add digits to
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
    // Where the name starts if this is the output of Windows 7, which has "file " in front of it. 0 if it can not be.
    Pos _name_after_file{};
    Algorithm _algorithm{};
    // Whether the line before was the one that says which file the digest in this one is of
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
      // Of the algorithm that another property names
      bool generic;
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
    // How much of where the file is the name tells, the property that tells the most is the one taken
    uint8_t _name_rank{};
    bool _name_wrapped{};
    // Where the value of the name starts in its line
    size_t _name_column{};
    Algorithm _algorithm{};
    bool _has_algorithm{};
    // What a line that continues the value of the previous one adds to
    Last _last{};
    // Where the value of the previous line starts in it, which is how far a line that continues it is indented
    size_t _column{};

    bool Flush(const Text& text, Out& out);

  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text& text, Out& out) { return Flush(text, out); }
  };

  // The digests of a row of a table or of a delimited file, and the algorithm that it names for them
  struct Cells {
    std::array<Digest, k_max_digests> digests;
    std::array<Algorithm, k_max_digests> algorithms{};
    // How many hex digits there are of each so far. More may follow in the lines after the row, so whether they
    // are a digest shows at the end. 0 for a digest that is not in hex, and so is complete.
    std::array<uint16_t, k_max_digests> digits{};
    // The column that each is in
    std::array<size_t, k_max_digests> columns{};
    size_t count{};
    // What the column that names the algorithm has
    Algorithm algorithm{};

    // False if the column is one of digests and the cell has none
    bool Add(const Text& text, FieldKind kind, size_t column, Range cell);

    // More of the digest that a cell of the column started. False if it started none, or this is not more of it.
    bool Continue(const Text& text, size_t column, Range cell);

    // False if what was put together is no digest, or not one of the algorithm it is said to be of
    bool Emit(Out& out, Range name, Name::Escape escape);
  };

  class TableGrammar {
    static constexpr size_t k_max_columns = 24;
    // Lines that are not part of a table, as 7z has them around its own
    static constexpr size_t k_max_outside = 40;

    enum class Stage : uint8_t {
      Outside,
      Rows,
      // After the rule that 7z closes its table with, the sums that follow it are not of files
      Closed,
    };

    struct Column {
      // Relative to the begin of the line
      size_t begin;
      FieldKind kind;
    };

    Stage _stage{};
    // The last line that was not blank, it has the titles if the next one is the rule under them
    Range _previous{};
    bool _has_previous{};
    std::array<Column, k_max_columns> _columns{};
    size_t _count{};
    // Index of the column with the names, _count if there is none
    size_t _name{};
    size_t _outside{};
    // Whether a cell may go on in the lines after its row, as Format-Table -Wrap has it. Those lines have nothing
    // in the first column, which is what the rows of folders look like in the table of 7z.
    bool _wraps{};
    // The row that was read last. It is complete once another one starts.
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
    // 0 until the header was read
    uint32_t _delimiter{};
    // hashdeep quotes nothing, and has the name last so that it can have the delimiter in it
    bool _plain{};

    bool ReadHeader(const Text& text, Range line);
    Line Row(const Text& text, Range line, Out& out);

  public:
    Line Feed(const Text& text, Range line, Out& out);

    bool Finish(const Text&, Out&) { return true; }
  };
} // namespace sumfile::detail
