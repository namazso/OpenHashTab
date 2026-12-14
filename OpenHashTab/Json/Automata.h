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
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace sj {
  // Structural string literal wrapper for non-type template parameters.
  template <std::size_t N>
  struct fixed_string {
    std::array<char, N> data{};

    // NOLINTNEXTLINE(google-explicit-constructor)
    constexpr fixed_string(const char (&str)[N]) noexcept {
      for (std::size_t i = 0; i < N; ++i)
        data[i] = str[i];
    }

    [[nodiscard]] constexpr std::size_t size() const noexcept { return N - 1; }

    [[nodiscard]] constexpr std::string_view view() const noexcept { return {data.data(), N - 1}; }

    template <std::size_t M>
    constexpr bool operator==(const fixed_string<M>& other) const noexcept {
      return view() == other.view();
    }

    constexpr bool operator==(std::string_view sv) const noexcept { return view() == sv; }
  };

  namespace detail {
    template <std::size_t Bits>
    struct bit_set {
      static constexpr std::size_t k_words = Bits == 0 ? 1 : (Bits + 63) / 64;
      std::array<std::uint64_t, k_words> words{};

      constexpr void set(std::size_t bit) noexcept { words[bit / 64] |= std::uint64_t{1} << (bit % 64); }

      [[nodiscard]] constexpr bool test(std::size_t bit) const noexcept {
        return (words[bit / 64] & (std::uint64_t{1} << (bit % 64))) != 0;
      }

      [[nodiscard]] constexpr bool any() const noexcept {
        for (const auto w : words)
          if (w != 0)
            return true;
        return false;
      }

      [[nodiscard]] constexpr bool contains_all(const bit_set& mask) const noexcept {
        for (std::size_t i = 0; i < k_words; ++i)
          if ((words[i] & mask.words[i]) != mask.words[i])
            return false;
        return true;
      }
    };

    // Compact compile-time deterministic byte trie for matching object keys and string enums
    // directly from a decoded UTF-8 byte stream without buffering.
    template <std::size_t MaxNodes, std::size_t MaxEdges>
    struct byte_trie {
      struct node {
        std::uint16_t first_edge{};
        std::uint16_t edge_count{};
        std::int16_t accept{-1};
      };

      struct edge {
        std::uint8_t byte{};
        std::uint16_t target{};
      };

      std::array<node, MaxNodes> nodes{};
      std::array<edge, MaxEdges> edges{};
      std::uint16_t node_count{1};

      [[nodiscard]] constexpr std::int32_t step(std::int32_t state, std::uint8_t b) const noexcept {
        if (state < 0)
          return -1;
        const auto& n = nodes[static_cast<std::size_t>(state)];
        for (std::uint16_t i = 0; i < n.edge_count; ++i) {
          const auto& e = edges[static_cast<std::size_t>(n.first_edge) + i];
          if (e.byte == b)
            return static_cast<std::int32_t>(e.target);
        }
        return -1;
      }

      [[nodiscard]] constexpr std::int16_t accept_of(std::int32_t state) const noexcept {
        if (state < 0)
          return -1;
        return nodes[static_cast<std::size_t>(state)].accept;
      }
    };

    struct trie_entry {
      std::string_view key;
      std::int16_t id{};
    };

    template <std::size_t MaxNodes, std::size_t MaxEdges, std::size_t EntryCount>
    consteval byte_trie<MaxNodes, MaxEdges> make_byte_trie(
      const std::array<trie_entry, EntryCount>& entries,
      std::size_t active_count = EntryCount
    ) {
      std::array<std::uint16_t, MaxNodes> parent{};
      std::array<std::uint8_t, MaxNodes> incoming{};
      std::array<std::int16_t, MaxNodes> accept{};
      accept.fill(-1);

      std::uint16_t count = 1;
      for (std::size_t idx = 0; idx < active_count; ++idx) {
        const auto& entry = entries[idx];
        std::uint16_t cur = 0;
        for (const char ch : entry.key) {
          const auto b = static_cast<std::uint8_t>(ch);
          std::uint16_t found = 0;
          for (std::uint16_t v = 1; v < count; ++v) {
            if (parent[v] == cur && incoming[v] == b) {
              found = v;
              break;
            }
          }
          if (found == 0) {
            found = count++;
            parent[found] = cur;
            incoming[found] = b;
          }
          cur = found;
        }
        if (accept[cur] != -1 && accept[cur] != entry.id)
          throw "duplicate key in byte_trie";
        accept[cur] = entry.id;
      }

      byte_trie<MaxNodes, MaxEdges> trie{};
      trie.node_count = count;
      std::uint16_t edge_pos = 0;
      for (std::uint16_t u = 0; u < count; ++u) {
        trie.nodes[u].first_edge = edge_pos;
        trie.nodes[u].accept = accept[u];
        for (std::uint16_t v = 1; v < count; ++v) {
          if (parent[v] == u) {
            trie.edges[edge_pos++] = {.byte = incoming[v], .target = v};
          }
        }
        trie.nodes[u].edge_count = static_cast<std::uint16_t>(edge_pos - trie.nodes[u].first_edge);
      }
      return trie;
    }

    // Decodes one UTF-8 scalar value from an already validated UTF-8 string.
    constexpr char32_t next_utf8_codepoint(std::string_view s, std::size_t& pos) noexcept {
      const auto b0 = static_cast<std::uint8_t>(s[pos++]);
      if (b0 < 0x80)
        return b0;
      if (b0 < 0xE0) {
        const auto b1 = static_cast<std::uint8_t>(s[pos++]) & 0x3Fu;
        return (static_cast<char32_t>(b0 & 0x1Fu) << 6) | b1;
      }
      if (b0 < 0xF0) {
        const auto b1 = static_cast<std::uint8_t>(s[pos++]) & 0x3Fu;
        const auto b2 = static_cast<std::uint8_t>(s[pos++]) & 0x3Fu;
        return (static_cast<char32_t>(b0 & 0x0Fu) << 12) | (static_cast<char32_t>(b1) << 6) | b2;
      }
      const auto b1 = static_cast<std::uint8_t>(s[pos++]) & 0x3Fu;
      const auto b2 = static_cast<std::uint8_t>(s[pos++]) & 0x3Fu;
      const auto b3 = static_cast<std::uint8_t>(s[pos++]) & 0x3Fu;
      return (static_cast<char32_t>(b0 & 0x07u) << 18) | (static_cast<char32_t>(b1) << 12) | (static_cast<char32_t>(b2) << 6) | b3;
    }

    // Compile-time Thompson NFA for JSON Schema 'pattern' and 'patternProperties'.
    // Runs in O(N) time with fixed stack memory, avoiding std::regex bloat and backtracking DoS.
    enum class nfa_op : std::uint8_t {
      match,
      jump,
      split,
      assert_start,
      assert_end,
      any_no_nl,
      literal,
      char_class,
    };

    struct char_range {
      char32_t lo{};
      char32_t hi{};
    };

    struct nfa_inst {
      nfa_op op{nfa_op::match};
      bool negated{};
      std::uint16_t out1{};
      std::uint16_t out2{};
      char32_t cp{};
      std::uint16_t range_offset{};
      std::uint16_t range_count{};
    };

    inline constexpr std::size_t k_max_nfa_states = 512;
    inline constexpr std::size_t k_max_nfa_ranges = 512;

    struct compiled_regex {
      std::array<nfa_inst, k_max_nfa_states> insts{};
      std::array<char_range, k_max_nfa_ranges> ranges{};
      std::uint16_t inst_count{};
      std::uint16_t range_count{};
      std::uint16_t start{};
      std::uint16_t match_state{};

      constexpr void add_state(
        bit_set<k_max_nfa_states>& set,
        std::uint16_t initial,
        bool at_start,
        bool at_end
      ) const noexcept {
        std::array<std::uint16_t, k_max_nfa_states> stack{};
        std::size_t sp = 0;
        stack[sp++] = initial;
        while (sp > 0) {
          const auto s = stack[--sp];
          if (set.test(s))
            continue;
          set.set(s);
          const auto& in = insts[s];
          switch (in.op) {
          case nfa_op::jump:
            stack[sp++] = in.out1;
            break;
          case nfa_op::split:
            stack[sp++] = in.out2;
            stack[sp++] = in.out1;
            break;
          case nfa_op::assert_start:
            if (at_start)
              stack[sp++] = in.out1;
            break;
          case nfa_op::assert_end:
            if (at_end)
              stack[sp++] = in.out1;
            break;
          case nfa_op::match:
          case nfa_op::any_no_nl:
          case nfa_op::literal:
          case nfa_op::char_class:
            break;
          }
        }
      }

      [[nodiscard]] constexpr bool step_matches(const nfa_inst& in, char32_t cp) const noexcept {
        switch (in.op) {
        case nfa_op::any_no_nl:
          return cp != U'\n' && cp != U'\r';
        case nfa_op::literal:
          return cp == in.cp;
        case nfa_op::char_class: {
          bool hit = false;
          for (std::uint16_t i = 0; i < in.range_count; ++i) {
            const auto& r = ranges[static_cast<std::size_t>(in.range_offset) + i];
            if (cp >= r.lo && cp <= r.hi) {
              hit = true;
              break;
            }
          }
          return in.negated ? !hit : hit;
        }
        case nfa_op::match:
        case nfa_op::jump:
        case nfa_op::split:
        case nfa_op::assert_start:
        case nfa_op::assert_end:
          return false;
        }
      }

      [[nodiscard]] constexpr bool match(std::string_view utf8) const noexcept {
        bit_set<k_max_nfa_states> curr{};
        std::size_t pos = 0;
        while (pos < utf8.size()) {
          add_state(curr, start, pos == 0, false);
          if (curr.test(match_state))
            return true;

          std::size_t next_pos = pos;
          const char32_t cp = next_utf8_codepoint(utf8, next_pos);
          const bool next_at_end = next_pos == utf8.size();

          bit_set<k_max_nfa_states> next{};
          for (std::uint16_t s = 0; s < inst_count; ++s) {
            if (curr.test(s) && step_matches(insts[s], cp))
              add_state(next, insts[s].out1, false, next_at_end);
          }
          curr = next;
          pos = next_pos;
          if (curr.test(match_state))
            return true;
        }

        add_state(curr, start, utf8.empty(), true);
        return curr.test(match_state);
      }
    };

    class regex_compiler {
      std::string_view _pat;
      std::size_t _pos{};
      compiled_regex _out{};

      struct frag {
        std::uint16_t start{};
        std::uint16_t end{};
      };

      consteval std::uint16_t emit(nfa_inst in) {
        if (_out.inst_count >= k_max_nfa_states)
          throw "regex exceeds max NFA states";
        const auto id = _out.inst_count++;
        _out.insts[id] = in;
        return id;
      }

      consteval void push_range(char32_t lo, char32_t hi) {
        if (_out.range_count >= k_max_nfa_ranges)
          throw "regex exceeds max character class ranges";
        _out.ranges[_out.range_count++] = {.lo = lo, .hi = hi};
      }

      static consteval std::uint32_t hex_digit(char c) {
        if (c >= '0' && c <= '9')
          return static_cast<std::uint32_t>(c - '0');
        if (c >= 'a' && c <= 'f')
          return static_cast<std::uint32_t>(c - 'a' + 10);
        if (c >= 'A' && c <= 'F')
          return static_cast<std::uint32_t>(c - 'A' + 10);
        throw "invalid hex digit in regex escape";
      }

      consteval char32_t read_hex(std::size_t digits) {
        if (_pos + digits > _pat.size())
          throw "truncated hex escape in regex";
        std::uint32_t v = 0;
        for (std::size_t i = 0; i < digits; ++i)
          v = (v << 4) | hex_digit(_pat[_pos++]);
        return static_cast<char32_t>(v);
      }

      consteval void push_shorthand_ranges(char kind) {
        switch (kind) {
        case 'd':
          push_range(U'0', U'9');
          break;
        case 'D':
          push_range(0, U'0' - 1);
          push_range(U'9' + 1, 0x10FFFF);
          break;
        case 'w':
          push_range(U'0', U'9');
          push_range(U'A', U'Z');
          push_range(U'a', U'z');
          push_range(U'_', U'_');
          break;
        case 'W':
          push_range(0, U'0' - 1);
          push_range(U'9' + 1, U'A' - 1);
          push_range(U'Z' + 1, U'_' - 1);
          push_range(U'_' + 1, U'a' - 1);
          push_range(U'z' + 1, 0x10FFFF);
          break;
        case 's':
          push_range(U'\t', U'\r');
          push_range(U' ', U' ');
          break;
        case 'S':
          push_range(0, U'\t' - 1);
          push_range(U'\r' + 1, U' ' - 1);
          push_range(U' ' + 1, 0x10FFFF);
          break;
        default:
          throw "unknown shorthand class";
        }
      }

      consteval char32_t parse_escaped_char() {
        if (_pos >= _pat.size())
          throw "trailing backslash in regex";
        const char c = _pat[_pos++];
        switch (c) {
        case 'n':
          return U'\n';
        case 'r':
          return U'\r';
        case 't':
          return U'\t';
        case 'f':
          return U'\f';
        case 'v':
          return U'\v';
        case '0':
          return U'\0';
        case 'x':
          return read_hex(2);
        case 'u':
          return read_hex(4);
        default:
          return static_cast<char32_t>(static_cast<std::uint8_t>(c));
        }
      }

      consteval frag make_shorthand_class(char c) {
        const bool neg = c == 'D' || c == 'W' || c == 'S';
        const char base = neg ? static_cast<char>(c - 'A' + 'a') : c;
        const auto off = _out.range_count;
        push_shorthand_ranges(base);
        const auto cnt = static_cast<std::uint16_t>(_out.range_count - off);
        const auto out = emit({.op = nfa_op::jump});
        const auto s = emit({
          .op = nfa_op::char_class,
          .negated = neg,
          .out1 = out,
          .range_offset = off,
          .range_count = cnt,
        });
        return {s, out};
      }

      consteval frag parse_bracket_class() {
        bool neg = false;
        if (_pos < _pat.size() && _pat[_pos] == '^') {
          neg = true;
          ++_pos;
        }
        const auto read_endpoint = [&]() -> char32_t {
          if (_pat[_pos] == '\\') {
            ++_pos;
            return parse_escaped_char();
          }
          return next_utf8_codepoint(_pat, _pos);
        };
        const auto off = _out.range_count;
        bool first = true;
        while (_pos < _pat.size() && (_pat[_pos] != ']' || first)) {
          first = false;
          if (_pat[_pos] == '\\') {
            if (_pos + 1 >= _pat.size())
              throw "unterminated escape in character class";
            const char pk = _pat[_pos + 1];
            if (pk == 'd' || pk == 'D' || pk == 'w' || pk == 'W' || pk == 's' || pk == 'S') {
              _pos += 2;
              push_shorthand_ranges(pk);
              continue;
            }
          }
          const char32_t lo = read_endpoint();
          if (_pos + 1 < _pat.size() && _pat[_pos] == '-' && _pat[_pos + 1] != ']') {
            ++_pos;
            const char32_t hi = read_endpoint();
            if (hi < lo)
              throw "inverted character range in regex";
            push_range(lo, hi);
          } else {
            push_range(lo, lo);
          }
        }
        if (_pos >= _pat.size() || _pat[_pos] != ']')
          throw "unterminated character class in regex";
        ++_pos;

        const auto cnt = static_cast<std::uint16_t>(_out.range_count - off);
        const auto out = emit({.op = nfa_op::jump});
        const auto s = emit({
          .op = nfa_op::char_class,
          .negated = neg,
          .out1 = out,
          .range_offset = off,
          .range_count = cnt,
        });
        return {s, out};
      }

      consteval frag parse_atom() {
        if (_pos >= _pat.size())
          throw "unexpected end of regex";
        const char c = _pat[_pos];
        if (c == '(') {
          ++_pos;
          if (_pos + 1 < _pat.size() && _pat[_pos] == '?' && _pat[_pos + 1] == ':')
            _pos += 2;
          const auto inner = parse_alt();
          if (_pos >= _pat.size() || _pat[_pos] != ')')
            throw "unclosed group in regex";
          ++_pos;
          return inner;
        }
        if (c == '[') {
          ++_pos;
          return parse_bracket_class();
        }
        if (c == '^') {
          ++_pos;
          const auto out = emit({.op = nfa_op::jump});
          const auto s = emit({.op = nfa_op::assert_start, .out1 = out});
          return {s, out};
        }
        if (c == '$') {
          ++_pos;
          const auto out = emit({.op = nfa_op::jump});
          const auto s = emit({.op = nfa_op::assert_end, .out1 = out});
          return {s, out};
        }
        if (c == '.') {
          ++_pos;
          const auto out = emit({.op = nfa_op::jump});
          const auto s = emit({.op = nfa_op::any_no_nl, .out1 = out});
          return {s, out};
        }
        if (c == '\\') {
          ++_pos;
          if (_pos >= _pat.size())
            throw "trailing backslash in regex";
          const char pk = _pat[_pos];
          if (pk == 'd' || pk == 'D' || pk == 'w' || pk == 'W' || pk == 's' || pk == 'S') {
            ++_pos;
            return make_shorthand_class(pk);
          }
          const char32_t cp = parse_escaped_char();
          const auto out = emit({.op = nfa_op::jump});
          const auto s = emit({.op = nfa_op::literal, .out1 = out, .cp = cp});
          return {s, out};
        }
        if (c == '*' || c == '+' || c == '?' || c == '{' || c == ')' || c == '|')
          throw "unexpected metacharacter in regex";

        const char32_t cp = next_utf8_codepoint(_pat, _pos);
        const auto out = emit({.op = nfa_op::jump});
        const auto s = emit({.op = nfa_op::literal, .out1 = out, .cp = cp});
        return {s, out};
      }

      consteval std::uint32_t parse_uint() {
        if (_pos >= _pat.size() || _pat[_pos] < '0' || _pat[_pos] > '9')
          throw "expected number in regex quantifier";
        std::uint32_t val = 0;
        while (_pos < _pat.size() && _pat[_pos] >= '0' && _pat[_pos] <= '9') {
          val = val * 10 + static_cast<std::uint32_t>(_pat[_pos++] - '0');
          if (val > k_max_nfa_states)
            throw "regex quantifier too large";
        }
        return val;
      }

      static consteval frag apply_star(regex_compiler& self, frag a) {
        const auto out = self.emit({.op = nfa_op::jump});
        const auto s = self.emit({.op = nfa_op::split, .out1 = a.start, .out2 = out});
        self._out.insts[a.end].out1 = s;
        return {s, out};
      }

      static consteval frag apply_plus(regex_compiler& self, frag a) {
        const auto out = self.emit({.op = nfa_op::jump});
        const auto s = self.emit({.op = nfa_op::split, .out1 = a.start, .out2 = out});
        self._out.insts[a.end].out1 = s;
        return {a.start, out};
      }

      static consteval frag apply_opt(regex_compiler& self, frag a) {
        const auto out = self.emit({.op = nfa_op::jump});
        const auto s = self.emit({.op = nfa_op::split, .out1 = a.start, .out2 = out});
        self._out.insts[a.end].out1 = out;
        return {s, out};
      }

      consteval frag reparse_atom(std::size_t atom_pos) {
        const auto saved = _pos;
        _pos = atom_pos;
        const auto f = parse_atom();
        _pos = saved;
        return f;
      }

      consteval frag parse_quantified() {
        const auto atom_pos = _pos;
        auto a = parse_atom();
        if (_pos >= _pat.size())
          return a;

        const char q = _pat[_pos];
        if (q == '*') {
          ++_pos;
          a = apply_star(*this, a);
        } else if (q == '+') {
          ++_pos;
          a = apply_plus(*this, a);
        } else if (q == '?') {
          ++_pos;
          a = apply_opt(*this, a);
        } else if (q == '{') {
          ++_pos;
          const auto lo = parse_uint();
          bool unbounded = false;
          std::uint32_t hi = lo;
          if (_pos < _pat.size() && _pat[_pos] == ',') {
            ++_pos;
            if (_pos < _pat.size() && _pat[_pos] == '}')
              unbounded = true;
            else
              hi = parse_uint();
          }
          if (_pos >= _pat.size() || _pat[_pos] != '}')
            throw "unclosed '{' quantifier in regex";
          ++_pos;
          if (!unbounded && hi < lo)
            throw "invalid {m,n} bounds in regex";

          frag res{};
          if (lo == 0) {
            const auto j = emit({.op = nfa_op::jump});
            res = {j, j};
          } else {
            res = a;
            for (std::uint32_t i = 1; i < lo; ++i) {
              const auto next = reparse_atom(atom_pos);
              _out.insts[res.end].out1 = next.start;
              res.end = next.end;
            }
          }

          if (unbounded) {
            const auto tail = apply_star(*this, lo == 0 ? a : reparse_atom(atom_pos));
            _out.insts[res.end].out1 = tail.start;
            res.end = tail.end;
          } else {
            for (std::uint32_t i = lo; i < hi; ++i) {
              const auto opt = apply_opt(*this, (lo == 0 && i == 0) ? a : reparse_atom(atom_pos));
              _out.insts[res.end].out1 = opt.start;
              res.end = opt.end;
            }
          }
          a = res;
        } else {
          return a;
        }

        if (_pos < _pat.size() && _pat[_pos] == '?')
          ++_pos;
        return a;
      }

      consteval frag parse_concat() {
        if (_pos >= _pat.size() || _pat[_pos] == ')' || _pat[_pos] == '|') {
          const auto j = emit({.op = nfa_op::jump});
          return {j, j};
        }
        auto cur = parse_quantified();
        while (_pos < _pat.size() && _pat[_pos] != ')' && _pat[_pos] != '|') {
          const auto next = parse_quantified();
          _out.insts[cur.end].out1 = next.start;
          cur.end = next.end;
        }
        return cur;
      }

      consteval frag parse_alt() {
        auto lhs = parse_concat();
        while (_pos < _pat.size() && _pat[_pos] == '|') {
          ++_pos;
          const auto rhs = parse_concat();
          const auto join = emit({.op = nfa_op::jump});
          const auto s = emit({.op = nfa_op::split, .out1 = lhs.start, .out2 = rhs.start});
          _out.insts[lhs.end].out1 = join;
          _out.insts[rhs.end].out1 = join;
          lhs = {s, join};
        }
        return lhs;
      }

    public:
      explicit consteval regex_compiler(std::string_view pat)
          : _pat(pat) {}

      consteval compiled_regex compile() {
        const auto root = parse_alt();
        if (_pos != _pat.size())
          throw "unexpected trailing characters in regex";
        const auto m = emit({.op = nfa_op::match});
        _out.insts[root.end].out1 = m;
        _out.start = root.start;
        _out.match_state = m;
        return _out;
      }
    };

    template <fixed_string Pat>
    inline constexpr compiled_regex k_compiled_regex = regex_compiler{Pat.view()}.compile();

    template <fixed_string Pat>
    [[nodiscard]] constexpr bool regex_match(std::string_view utf8) noexcept {
      return k_compiled_regex<Pat>.match(utf8);
    }
  } // namespace detail
} // namespace sj
