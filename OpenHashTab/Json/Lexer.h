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
#include "Automata.h"

#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace sj {
  struct parse_options {
    std::size_t max_depth{256};
  };

  namespace detail {
    inline constexpr std::size_t k_hard_max_skip_depth = 512;

    [[nodiscard]] constexpr bool is_json_ws(char c) noexcept {
      return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    }

    [[nodiscard]] constexpr bool is_digit(char c) noexcept {
      return c >= '0' && c <= '9';
    }

    enum class value_kind : std::uint8_t {
      null_v,
      bool_v,
      number_v,
      string_v,
      array_v,
      object_v,
    };

    struct cursor {
      std::string_view input;
      std::size_t pos{};
      std::size_t depth{};
      std::size_t max_depth{256};

      constexpr void skip_ws() noexcept {
        while (pos < input.size() && is_json_ws(input[pos]))
          ++pos;
      }
    };

    class depth_guard {
      cursor& _c;
      bool _entered{};

    public:
      explicit constexpr depth_guard(cursor& c) noexcept
          : _c(c) {
        if (_c.depth < _c.max_depth) {
          ++_c.depth;
          _entered = true;
        }
      }

      constexpr ~depth_guard() noexcept {
        if (_entered)
          --_c.depth;
      }

      depth_guard(const depth_guard&) = delete;
      depth_guard& operator=(const depth_guard&) = delete;

      [[nodiscard]] constexpr bool ok() const noexcept { return _entered; }
    };

    // Skip whitespace and check what kind of value starts next.
    [[nodiscard]] constexpr std::optional<value_kind> peek_value_kind(cursor& c) noexcept {
      c.skip_ws();
      if (c.pos >= c.input.size())
        return std::nullopt;
      switch (c.input[c.pos]) {
      case 'n':
        return value_kind::null_v;
      case 't':
      case 'f':
        return value_kind::bool_v;
      case '"':
        return value_kind::string_v;
      case '[':
        return value_kind::array_v;
      case '{':
        return value_kind::object_v;
      case '-':
      case '0':
      case '1':
      case '2':
      case '3':
      case '4':
      case '5':
      case '6':
      case '7':
      case '8':
      case '9':
        return value_kind::number_v;
      default:
        return std::nullopt;
      }
    }

    [[nodiscard]] constexpr bool parse_null_token(cursor& c) noexcept {
      c.skip_ws();
      if (!c.input.substr(c.pos).starts_with("null"))
        return false;
      c.pos += 4;
      return true;
    }

    [[nodiscard]] constexpr std::optional<bool> parse_bool_token(cursor& c) noexcept {
      c.skip_ws();
      const auto rem = c.input.substr(c.pos);
      if (rem.starts_with("true")) {
        c.pos += 4;
        return true;
      }
      if (rem.starts_with("false")) {
        c.pos += 5;
        return false;
      }
      return std::nullopt;
    }

    [[nodiscard]] constexpr int hex_value(char c) noexcept {
      if (c >= '0' && c <= '9')
        return c - '0';
      if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
      if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
      return -1;
    }

    [[nodiscard]] constexpr int parse_hex4(std::string_view s, std::size_t pos) noexcept {
      if (pos + 4 > s.size())
        return -1;
      int val = 0;
      for (std::size_t i = 0; i < 4; ++i) {
        const int h = hex_value(s[pos + i]);
        if (h < 0)
          return -1;
        val = (val << 4) | h;
      }
      return val;
    }

    template <typename ByteSink>
    constexpr void emit_utf8(char32_t cp, ByteSink& sink) {
      if (cp <= 0x7F) {
        sink(static_cast<std::uint8_t>(cp));
      } else if (cp <= 0x7FF) {
        sink(static_cast<std::uint8_t>(0xC0u | (cp >> 6)));
        sink(static_cast<std::uint8_t>(0x80u | (cp & 0x3Fu)));
      } else if (cp <= 0xFFFF) {
        sink(static_cast<std::uint8_t>(0xE0u | (cp >> 12)));
        sink(static_cast<std::uint8_t>(0x80u | ((cp >> 6) & 0x3Fu)));
        sink(static_cast<std::uint8_t>(0x80u | (cp & 0x3Fu)));
      } else {
        sink(static_cast<std::uint8_t>(0xF0u | (cp >> 18)));
        sink(static_cast<std::uint8_t>(0x80u | ((cp >> 12) & 0x3Fu)));
        sink(static_cast<std::uint8_t>(0x80u | ((cp >> 6) & 0x3Fu)));
        sink(static_cast<std::uint8_t>(0x80u | (cp & 0x3Fu)));
      }
    }

    // Validates well-formed UTF-8 sequences per Unicode Table 3-7.
    [[nodiscard]] constexpr std::size_t valid_utf8_len(std::string_view s, std::size_t pos) noexcept {
      const auto b0 = static_cast<std::uint8_t>(s[pos]);
      if (b0 < 0x80)
        return 1;
      const auto cont = [&](std::size_t off) noexcept {
        return pos + off < s.size() && (static_cast<std::uint8_t>(s[pos + off]) & 0xC0u) == 0x80u;
      };
      if (b0 >= 0xC2 && b0 <= 0xDF)
        return cont(1) ? 2 : 0;
      if (b0 == 0xE0) {
        if (pos + 2 >= s.size())
          return 0;
        const auto b1 = static_cast<std::uint8_t>(s[pos + 1]);
        return (b1 >= 0xA0 && b1 <= 0xBF && cont(2)) ? 3 : 0;
      }
      if ((b0 >= 0xE1 && b0 <= 0xEC) || (b0 >= 0xEE && b0 <= 0xEF))
        return (cont(1) && cont(2)) ? 3 : 0;
      if (b0 == 0xED) {
        if (pos + 2 >= s.size())
          return 0;
        const auto b1 = static_cast<std::uint8_t>(s[pos + 1]);
        return (b1 >= 0x80 && b1 <= 0x9F && cont(2)) ? 3 : 0;
      }
      if (b0 == 0xF0) {
        if (pos + 3 >= s.size())
          return 0;
        const auto b1 = static_cast<std::uint8_t>(s[pos + 1]);
        return (b1 >= 0x90 && b1 <= 0xBF && cont(2) && cont(3)) ? 4 : 0;
      }
      if (b0 >= 0xF1 && b0 <= 0xF3)
        return (cont(1) && cont(2) && cont(3)) ? 4 : 0;
      if (b0 == 0xF4) {
        if (pos + 3 >= s.size())
          return 0;
        const auto b1 = static_cast<std::uint8_t>(s[pos + 1]);
        return (b1 >= 0x80 && b1 <= 0x8F && cont(2) && cont(3)) ? 4 : 0;
      }
      return 0;
    }

    struct scanned_string {
      std::string_view raw_inner;
      std::size_t codepoints{};
      bool has_escapes{};
    };

    // Validation-only scans share this type so they share one scan_string_at instantiation. Each
    // distinct lambda type would otherwise get its own copy, typically inlined into its one caller.
    struct noop_byte_sink {
      constexpr void operator()(std::uint8_t) const noexcept {}
    };

    // Scans a JSON string literal starting at '"', validating UTF-8 and escapes while streaming
    // decoded UTF-8 bytes into sink. The sink is invoked from many places, so a non-trivial one is
    // inlined many times over.
    template <typename ByteSink>
    [[nodiscard]] constexpr std::optional<scanned_string> scan_string_at(cursor& c, ByteSink&& sink) {
      if (c.pos >= c.input.size() || c.input[c.pos] != '"')
        return std::nullopt;

      ++c.pos;
      const std::size_t inner_start = c.pos;
      std::size_t codepoints = 0;
      bool has_escapes = false;

      while (c.pos < c.input.size()) {
        const auto ch = static_cast<std::uint8_t>(c.input[c.pos]);
        if (ch == '"') {
          const std::string_view raw_inner = c.input.substr(inner_start, c.pos - inner_start);
          ++c.pos;
          return scanned_string{
            .raw_inner = raw_inner,
            .codepoints = codepoints,
            .has_escapes = has_escapes,
          };
        }
        if (ch == '\\') {
          has_escapes = true;
          ++c.pos;
          if (c.pos >= c.input.size())
            return std::nullopt;
          const char esc = c.input[c.pos++];
          switch (esc) {
          case '"':
            sink(std::uint8_t{'"'});
            ++codepoints;
            break;
          case '\\':
            sink(std::uint8_t{'\\'});
            ++codepoints;
            break;
          case '/':
            sink(std::uint8_t{'/'});
            ++codepoints;
            break;
          case 'b':
            sink(std::uint8_t{'\b'});
            ++codepoints;
            break;
          case 'f':
            sink(std::uint8_t{'\f'});
            ++codepoints;
            break;
          case 'n':
            sink(std::uint8_t{'\n'});
            ++codepoints;
            break;
          case 'r':
            sink(std::uint8_t{'\r'});
            ++codepoints;
            break;
          case 't':
            sink(std::uint8_t{'\t'});
            ++codepoints;
            break;
          case 'u': {
            const int u1 = parse_hex4(c.input, c.pos);
            if (u1 < 0)
              return std::nullopt;
            c.pos += 4;

            // Reject unpaired low surrogates.
            if (u1 >= 0xDC00 && u1 <= 0xDFFF)
              return std::nullopt;

            char32_t cp = static_cast<char32_t>(u1);
            if (u1 >= 0xD800 && u1 <= 0xDBFF) {
              if (c.pos + 6 > c.input.size() || c.input[c.pos] != '\\' || c.input[c.pos + 1] != 'u')
                return std::nullopt;
              const int u2 = parse_hex4(c.input, c.pos + 2);
              if (u2 < 0xDC00 || u2 > 0xDFFF)
                return std::nullopt;
              c.pos += 6;
              cp = 0x10000u + (static_cast<char32_t>(u1 - 0xD800) << 10) + static_cast<char32_t>(u2 - 0xDC00);
            }
            emit_utf8(cp, sink);
            ++codepoints;
            break;
          }
          default:
            return std::nullopt;
          }
          continue;
        }

        if (ch < 0x20)
          return std::nullopt;

        if (ch < 0x80) {
          sink(ch);
          ++c.pos;
          ++codepoints;
          continue;
        }

        const std::size_t ulen = valid_utf8_len(c.input, c.pos);
        if (ulen == 0)
          return std::nullopt;
        for (std::size_t i = 0; i < ulen; ++i)
          sink(static_cast<std::uint8_t>(c.input[c.pos + i]));
        c.pos += ulen;
        ++codepoints;
      }

      return std::nullopt;
    }

    // Unescapes the inner slice of an already validated JSON string literal.
    [[nodiscard]] constexpr std::string unescape_valid_inner(std::string_view inner) {
      std::string out;
      out.reserve(inner.size());
      auto sink = [&](std::uint8_t b) { out.push_back(static_cast<char>(b)); };

      std::size_t i = 0;
      while (i < inner.size()) {
        if (inner[i] != '\\') {
          out.push_back(inner[i++]);
          continue;
        }
        ++i;
        const char esc = inner[i++];
        switch (esc) {
        case '"':
          out.push_back('"');
          break;
        case '\\':
          out.push_back('\\');
          break;
        case '/':
          out.push_back('/');
          break;
        case 'b':
          out.push_back('\b');
          break;
        case 'f':
          out.push_back('\f');
          break;
        case 'n':
          out.push_back('\n');
          break;
        case 'r':
          out.push_back('\r');
          break;
        case 't':
          out.push_back('\t');
          break;
        case 'u': {
          const int u1 = parse_hex4(inner, i);
          i += 4;
          char32_t cp = static_cast<char32_t>(u1);
          if (u1 >= 0xD800 && u1 <= 0xDBFF) {
            i += 2; // skip \u
            const int u2 = parse_hex4(inner, i);
            i += 4;
            cp = 0x10000u + (static_cast<char32_t>(u1 - 0xD800) << 10) + static_cast<char32_t>(u2 - 0xDC00);
          }
          emit_utf8(cp, sink);
          break;
        }
        default:
          break;
        }
      }
      return out;
    }

    struct number_token {
      std::string_view raw;
      std::string_view int_digits;
      std::string_view frac_digits;
      std::string_view exp_digits;
      bool neg{};
      bool exp_neg{};
      bool has_frac{};
      bool has_exp{};
    };

    // Validates RFC 8259 number syntax and splits its components without numeric conversion.
    [[nodiscard]] constexpr std::optional<number_token> scan_number(cursor& c) noexcept {
      if (peek_value_kind(c) != value_kind::number_v)
        return std::nullopt;

      const std::size_t start = c.pos;
      number_token tok{};

      if (c.input[c.pos] == '-') {
        tok.neg = true;
        ++c.pos;
        if (c.pos >= c.input.size() || !is_digit(c.input[c.pos]))
          return std::nullopt;
      }

      const std::size_t int_start = c.pos;
      if (c.input[c.pos] == '0') {
        ++c.pos;
        if (c.pos < c.input.size() && is_digit(c.input[c.pos]))
          return std::nullopt;
      } else {
        while (c.pos < c.input.size() && is_digit(c.input[c.pos]))
          ++c.pos;
      }
      tok.int_digits = c.input.substr(int_start, c.pos - int_start);

      if (c.pos < c.input.size() && c.input[c.pos] == '.') {
        tok.has_frac = true;
        ++c.pos;
        const std::size_t frac_start = c.pos;
        if (c.pos >= c.input.size() || !is_digit(c.input[c.pos]))
          return std::nullopt;
        while (c.pos < c.input.size() && is_digit(c.input[c.pos]))
          ++c.pos;
        tok.frac_digits = c.input.substr(frac_start, c.pos - frac_start);
      }

      if (c.pos < c.input.size() && (c.input[c.pos] == 'e' || c.input[c.pos] == 'E')) {
        tok.has_exp = true;
        ++c.pos;
        if (c.pos < c.input.size() && (c.input[c.pos] == '+' || c.input[c.pos] == '-')) {
          tok.exp_neg = c.input[c.pos] == '-';
          ++c.pos;
        }
        const std::size_t exp_start = c.pos;
        if (c.pos >= c.input.size() || !is_digit(c.input[c.pos]))
          return std::nullopt;
        while (c.pos < c.input.size() && is_digit(c.input[c.pos]))
          ++c.pos;
        tok.exp_digits = c.input.substr(exp_start, c.pos - exp_start);
      }

      tok.raw = c.input.substr(start, c.pos - start);
      return tok;
    }

    template <std::integral Int>
      requires(!std::same_as<Int, bool>)
    [[nodiscard]] constexpr std::uint64_t max_abs_for(bool neg) noexcept {
      if constexpr (std::unsigned_integral<Int>) {
        return neg ? 0u : static_cast<std::uint64_t>(std::numeric_limits<Int>::max());
      } else {
        const auto pos_max = static_cast<std::uint64_t>(std::numeric_limits<Int>::max());
        return neg ? pos_max + 1u : pos_max;
      }
    }

    template <std::integral Int>
      requires(!std::same_as<Int, bool>)
    [[nodiscard]] constexpr Int finalize_int(std::uint64_t mag, bool neg) noexcept {
      if constexpr (std::unsigned_integral<Int>) {
        return static_cast<Int>(mag);
      } else {
        if (!neg || mag == 0)
          return static_cast<Int>(mag);
        const auto pos_max = static_cast<std::uint64_t>(std::numeric_limits<Int>::max());
        if (mag == pos_max + 1u)
          return std::numeric_limits<Int>::min();
        return static_cast<Int>(-static_cast<std::int64_t>(mag));
      }
    }

    // Parses any JSON number whose mathematical value is an exact integer (e.g. 42, -0, 1.5e2)
    // into Int without floating-point rounding or signed overflow.
    template <std::integral Int>
      requires(!std::same_as<Int, bool>)
    [[nodiscard]] constexpr std::optional<Int> convert_integer(const number_token& tok) noexcept {
      const std::uint64_t limit = max_abs_for<Int>(tok.neg);

      if (!tok.has_frac && !tok.has_exp) {
        std::uint64_t mag = 0;
        for (const char ch : tok.int_digits) {
          const auto d = static_cast<std::uint64_t>(ch - '0');
          if (mag > limit / 10u || (mag == limit / 10u && d > limit % 10u))
            return std::nullopt;
          mag = mag * 10u + d;
        }
        return finalize_int<Int>(mag, tok.neg);
      }

      const std::size_t total_digits = tok.int_digits.size() + tok.frac_digits.size();
      const auto digit_at = [&](std::size_t idx) noexcept -> char {
        return idx < tok.int_digits.size()
                 ? tok.int_digits[idx]
                 : tok.frac_digits[idx - tok.int_digits.size()];
      };

      std::size_t first_nz = total_digits;
      std::size_t last_nz = 0;
      for (std::size_t i = 0; i < total_digits; ++i) {
        if (digit_at(i) != '0') {
          if (first_nz == total_digits)
            first_nz = i;
          last_nz = i;
        }
      }

      // Zero value (including -0.0 or 0e999999999).
      if (first_nz == total_digits)
        return Int{0};

      std::int64_t exp10 = 0;
      if (tok.has_exp) {
        constexpr std::int64_t k_exp_cap = 1'000'000'000LL;
        for (const char ch : tok.exp_digits) {
          if (exp10 < k_exp_cap)
            exp10 = exp10 * 10 + (ch - '0');
        }
        if (tok.exp_neg)
          exp10 = -exp10;
      }

      const std::int64_t trailing_zeros =
        static_cast<std::int64_t>(tok.int_digits.size()) - 1 - static_cast<std::int64_t>(last_nz) + exp10;
      if (trailing_zeros < 0)
        return std::nullopt;

      std::uint64_t mag = 0;
      for (std::size_t i = first_nz; i <= last_nz; ++i) {
        const auto d = static_cast<std::uint64_t>(digit_at(i) - '0');
        if (mag > limit / 10u || (mag == limit / 10u && d > limit % 10u))
          return std::nullopt;
        mag = mag * 10u + d;
      }
      for (std::int64_t z = 0; z < trailing_zeros; ++z) {
        if (mag > limit / 10u)
          return std::nullopt;
        mag *= 10u;
      }
      return finalize_int<Int>(mag, tok.neg);
    }

    template <std::floating_point Float>
    [[nodiscard]] constexpr std::optional<Float> convert_float_consteval(const number_token& tok) noexcept {
      std::uint64_t mant = 0;
      std::int64_t scale10 = 0;
      std::size_t sig = 0;

      for (const char ch : tok.int_digits) {
        if (ch == '0' && sig == 0)
          continue;
        if (sig < 19) {
          mant = mant * 10u + static_cast<std::uint64_t>(ch - '0');
          ++sig;
        } else {
          ++scale10;
        }
      }
      for (const char ch : tok.frac_digits) {
        if (ch == '0' && sig == 0) {
          --scale10;
          continue;
        }
        if (sig < 19) {
          mant = mant * 10u + static_cast<std::uint64_t>(ch - '0');
          ++sig;
          --scale10;
        }
      }

      if (mant == 0)
        return tok.neg ? static_cast<Float>(-0.0) : static_cast<Float>(0.0);

      if (tok.has_exp) {
        std::int64_t exp10 = 0;
        for (const char ch : tok.exp_digits) {
          if (exp10 < 100000)
            exp10 = exp10 * 10 + (ch - '0');
        }
        scale10 += tok.exp_neg ? -exp10 : exp10;
      }

      double val = static_cast<double>(mant);
      if (scale10 > 0) {
        while (scale10 >= 10) {
          val *= 1e10;
          scale10 -= 10;
          if (val > std::numeric_limits<double>::max())
            return std::nullopt;
        }
        while (scale10 > 0) {
          val *= 10.0;
          --scale10;
        }
      } else if (scale10 < 0) {
        while (scale10 <= -10) {
          val /= 1e10;
          scale10 += 10;
        }
        while (scale10 < 0) {
          val /= 10.0;
          ++scale10;
        }
      }

      if (val > static_cast<double>(std::numeric_limits<Float>::max()))
        return std::nullopt;

      return static_cast<Float>(tok.neg ? -val : val);
    }

    template <std::floating_point Float>
    [[nodiscard]] constexpr bool is_finite_fp(Float v) noexcept {
      constexpr Float k_max = std::numeric_limits<Float>::max();
      return v >= -k_max && v <= k_max;
    }

    template <std::floating_point Float>
    [[nodiscard]] constexpr std::optional<Float> convert_float(const number_token& tok) noexcept {
      if consteval {
        return convert_float_consteval<Float>(tok);
      } else {
        Float val{};
        const auto [ptr, ec] = std::from_chars(tok.raw.data(), tok.raw.data() + tok.raw.size(), val);
        if (ec == std::errc::result_out_of_range) {
          // Underflow to zero is a valid JSON number; overflow to infinity is not.
          if (tok.exp_neg || (val >= static_cast<Float>(-1.0) && val <= static_cast<Float>(1.0) && is_finite_fp(val)))
            return tok.neg ? static_cast<Float>(-0.0) : static_cast<Float>(0.0);
          return std::nullopt;
        }
        if (ec != std::errc{} || ptr != tok.raw.data() + tok.raw.size() || !is_finite_fp(val))
          return std::nullopt;
        return val;
      }
    }

    // Iterative, bounded-depth JSON value validator and slicer. Uses a fixed bit-stack instead
    // of C++ recursion so deeply nested untrusted input cannot overflow the call stack.
    [[nodiscard]] constexpr std::optional<std::string_view> skip_value(cursor& c) {
      const auto kind = peek_value_kind(c);
      if (!kind)
        return std::nullopt;

      const std::size_t root_start = c.pos;
      switch (*kind) {
      case value_kind::null_v:
        if (!parse_null_token(c))
          return std::nullopt;
        return c.input.substr(root_start, c.pos - root_start);
      case value_kind::bool_v:
        if (!parse_bool_token(c))
          return std::nullopt;
        return c.input.substr(root_start, c.pos - root_start);
      case value_kind::number_v:
        if (!scan_number(c))
          return std::nullopt;
        return c.input.substr(root_start, c.pos - root_start);
      case value_kind::string_v:
        if (!scan_string_at(c, noop_byte_sink{}))
          return std::nullopt;
        return c.input.substr(root_start, c.pos - root_start);
      case value_kind::array_v:
      case value_kind::object_v:
        break;
      }

      const std::size_t allowed_local =
        c.depth >= c.max_depth ? 0 : std::min(c.max_depth - c.depth, k_hard_max_skip_depth);

      // Bit i is 1 when level i is an object, 0 when it is an array.
      bit_set<k_hard_max_skip_depth> is_obj{};
      std::size_t local_depth = 0;

      // Returns true if non-empty, false if empty, or nullopt on error.
      const auto enter_container = [&](bool obj) -> std::optional<bool> {
        if (local_depth >= allowed_local)
          return std::nullopt;
        if (obj)
          is_obj.set(local_depth);
        else
          is_obj.words[local_depth / 64] &= ~(std::uint64_t{1} << (local_depth % 64));
        ++local_depth;
        ++c.pos;
        c.skip_ws();
        if (c.pos >= c.input.size())
          return std::nullopt;
        const char close_ch = obj ? '}' : ']';
        if (c.input[c.pos] == close_ch) {
          ++c.pos;
          --local_depth;
          return false; // closed immediately
        }
        return true; // needs first element or member
      };

      const auto read_member_header = [&]() -> bool {
        if (!scan_string_at(c, noop_byte_sink{}))
          return false;
        c.skip_ws();
        if (c.pos >= c.input.size() || c.input[c.pos] != ':')
          return false;
        ++c.pos;
        return true;
      };

      const auto entered = enter_container(*kind == value_kind::object_v);
      if (!entered)
        return std::nullopt;
      bool expect_value = *entered;
      if (expect_value && *kind == value_kind::object_v && !read_member_header())
        return std::nullopt;

      while (local_depth > 0) {
        if (expect_value) {
          const auto vk = peek_value_kind(c);
          if (!vk)
            return std::nullopt;
          switch (*vk) {
          case value_kind::null_v:
            if (!parse_null_token(c))
              return std::nullopt;
            expect_value = false;
            break;
          case value_kind::bool_v:
            if (!parse_bool_token(c))
              return std::nullopt;
            expect_value = false;
            break;
          case value_kind::number_v:
            if (!scan_number(c))
              return std::nullopt;
            expect_value = false;
            break;
          case value_kind::string_v:
            if (!scan_string_at(c, noop_byte_sink{}))
              return std::nullopt;
            expect_value = false;
            break;
          case value_kind::array_v: {
            const auto sub = enter_container(false);
            if (!sub)
              return std::nullopt;
            expect_value = *sub;
            break;
          }
          case value_kind::object_v: {
            const auto sub = enter_container(true);
            if (!sub)
              return std::nullopt;
            expect_value = *sub;
            if (expect_value && !read_member_header())
              return std::nullopt;
            break;
          }
          }
          continue;
        }

        c.skip_ws();
        if (c.pos >= c.input.size())
          return std::nullopt;
        const bool obj = is_obj.test(local_depth - 1);
        const char ch = c.input[c.pos];
        if (ch == ',') {
          ++c.pos;
          c.skip_ws();
          if (obj && !read_member_header())
            return std::nullopt;
          expect_value = true;
        } else if (ch == (obj ? '}' : ']')) {
          ++c.pos;
          --local_depth;
        } else {
          return std::nullopt;
        }
      }

      return c.input.substr(root_start, c.pos - root_start);
    }

    // Decodes one byte at a time from an already validated JSON string literal (starting at '"').
    struct string_byte_reader {
      std::string_view s;
      std::size_t pos{1}; // skip opening '"'
      std::array<std::uint8_t, 4> pending{};
      std::uint8_t pending_pos{};
      std::uint8_t pending_len{};

      [[nodiscard]] constexpr bool next(std::uint8_t& out) noexcept {
        if (pending_pos < pending_len) {
          out = pending[pending_pos++];
          return true;
        }
        if (pos >= s.size() || s[pos] == '"')
          return false;
        if (s[pos] != '\\') {
          out = static_cast<std::uint8_t>(s[pos++]);
          return true;
        }
        ++pos;
        const char esc = s[pos++];
        switch (esc) {
        case '"':
          out = '"';
          return true;
        case '\\':
          out = '\\';
          return true;
        case '/':
          out = '/';
          return true;
        case 'b':
          out = '\b';
          return true;
        case 'f':
          out = '\f';
          return true;
        case 'n':
          out = '\n';
          return true;
        case 'r':
          out = '\r';
          return true;
        case 't':
          out = '\t';
          return true;
        case 'u': {
          const int u1 = parse_hex4(s, pos);
          pos += 4;
          char32_t cp = static_cast<char32_t>(u1);
          if (u1 >= 0xD800 && u1 <= 0xDBFF) {
            pos += 2;
            const int u2 = parse_hex4(s, pos);
            pos += 4;
            cp = 0x10000u + (static_cast<char32_t>(u1 - 0xD800) << 10) + static_cast<char32_t>(u2 - 0xDC00);
          }
          pending_pos = 0;
          pending_len = 0;
          auto sink = [&](std::uint8_t b) noexcept { pending[pending_len++] = b; };
          emit_utf8(cp, sink);
          out = pending[pending_pos++];
          return true;
        }
        default:
          return false;
        }
      }
    };

    // Runs trie over the decoded bytes of an already scanned string literal and returns the
    // accepted id, or -1.
    template <std::size_t MaxNodes, std::size_t MaxEdges>
    [[nodiscard]] constexpr std::int16_t match_trie(
      const byte_trie<MaxNodes, MaxEdges>& trie,
      const scanned_string& str
    ) noexcept {
      std::int32_t state = 0;
      if (!str.has_escapes) {
        for (const char ch : str.raw_inner)
          state = trie.step(state, static_cast<std::uint8_t>(ch));
      } else {
        string_byte_reader reader{.s = str.raw_inner, .pos = 0};
        std::uint8_t b = 0;
        while (reader.next(b))
          state = trie.step(state, b);
      }
      return trie.accept_of(state);
    }

    [[nodiscard]] constexpr bool json_strings_equal(std::string_view a, std::string_view b) noexcept {
      string_byte_reader ra{.s = a};
      string_byte_reader rb{.s = b};
      std::uint8_t ba = 0;
      std::uint8_t bb = 0;
      while (true) {
        const bool ha = ra.next(ba);
        const bool hb = rb.next(bb);
        if (ha != hb)
          return false;
        if (!ha)
          return true;
        if (ba != bb)
          return false;
      }
    }

    // Exact mathematical equality on validated JSON number tokens (e.g. 1 == 1.0 == 10e-1, -0 == 0.0).
    [[nodiscard]] constexpr bool json_numbers_equal(std::string_view a, std::string_view b) noexcept {
      cursor ca{a};
      cursor cb{b};
      const auto ta = scan_number(ca);
      const auto tb = scan_number(cb);
      if (!ta || !tb)
        return false;

      const auto norm = [](const number_token& t) noexcept {
        struct info {
          std::size_t first_nz{};
          std::size_t last_nz{};
          std::size_t sig_len{};
          std::int64_t top_exp{};
          bool zero{true};
        };
        const std::size_t total = t.int_digits.size() + t.frac_digits.size();
        const auto at = [&](std::size_t i) noexcept {
          return i < t.int_digits.size() ? t.int_digits[i] : t.frac_digits[i - t.int_digits.size()];
        };
        info res{};
        res.first_nz = total;
        for (std::size_t i = 0; i < total; ++i) {
          if (at(i) != '0') {
            if (res.zero) {
              res.first_nz = i;
              res.zero = false;
            }
            res.last_nz = i;
          }
        }
        if (res.zero)
          return res;
        res.sig_len = res.last_nz - res.first_nz + 1;
        std::int64_t exp10 = 0;
        if (t.has_exp) {
          constexpr std::int64_t k_exp_cap = 1'000'000'000'000'000LL;
          for (const char ch : t.exp_digits) {
            if (exp10 < k_exp_cap)
              exp10 = exp10 * 10 + (ch - '0');
          }
          if (t.exp_neg)
            exp10 = -exp10;
        }
        res.top_exp = static_cast<std::int64_t>(t.int_digits.size()) - 1 - static_cast<std::int64_t>(res.first_nz) + exp10;
        return res;
      };

      const auto na = norm(*ta);
      const auto nb = norm(*tb);
      if (na.zero && nb.zero)
        return true;
      if (na.zero != nb.zero || ta->neg != tb->neg || na.top_exp != nb.top_exp || na.sig_len != nb.sig_len)
        return false;

      const auto at = [](const number_token& t, std::size_t i) noexcept {
        return i < t.int_digits.size() ? t.int_digits[i] : t.frac_digits[i - t.int_digits.size()];
      };
      for (std::size_t i = 0; i < na.sig_len; ++i) {
        if (at(*ta, na.first_nz + i) != at(*tb, nb.first_nz + i))
          return false;
      }
      return true;
    }

    // Semantic JSON equality across all types (for JSON Schema uniqueItems).
    [[nodiscard]] constexpr bool json_equal(std::string_view a, std::string_view b) {
      cursor ca{a, 0, 0, k_hard_max_skip_depth};
      cursor cb{b, 0, 0, k_hard_max_skip_depth};
      const auto ka = peek_value_kind(ca);
      const auto kb = peek_value_kind(cb);
      if (!ka || !kb || *ka != *kb)
        return false;

      switch (*ka) {
      case value_kind::null_v:
        return true;
      case value_kind::bool_v:
        return ca.input[ca.pos] == cb.input[cb.pos];
      case value_kind::string_v:
        return json_strings_equal(ca.input.substr(ca.pos), cb.input.substr(cb.pos));
      case value_kind::number_v:
        return json_numbers_equal(ca.input.substr(ca.pos), cb.input.substr(cb.pos));
      case value_kind::array_v: {
        ++ca.pos;
        ++cb.pos;
        ca.skip_ws();
        cb.skip_ws();
        const bool ea = ca.input[ca.pos] == ']';
        const bool eb = cb.input[cb.pos] == ']';
        if (ea != eb)
          return false;
        if (ea)
          return true;
        while (true) {
          const auto va = skip_value(ca);
          const auto vb = skip_value(cb);
          if (!va || !vb || !json_equal(*va, *vb))
            return false;
          ca.skip_ws();
          cb.skip_ws();
          if (ca.input[ca.pos] != cb.input[cb.pos])
            return false;
          if (ca.input[ca.pos] == ']')
            return true;
          ++ca.pos;
          ++cb.pos;
        }
      }
      case value_kind::object_v: {
        struct kv {
          std::string_view key;
          std::string_view val;
        };

        const auto collect = [&](cursor& c) {
          std::vector<kv> out;
          ++c.pos;
          c.skip_ws();
          if (c.input[c.pos] == '}')
            return out;
          while (true) {
            c.skip_ws();
            const std::size_t ks = c.pos;
            (void)scan_string_at(c, noop_byte_sink{});
            const std::string_view key_lit = c.input.substr(ks, c.pos - ks);
            c.skip_ws();
            ++c.pos; // ':'
            const auto val = *skip_value(c);
            // Last duplicate key wins if an untrusted object contains duplicate keys.
            bool updated = false;
            for (auto& existing : out) {
              if (json_strings_equal(existing.key, key_lit)) {
                existing.val = val;
                updated = true;
                break;
              }
            }
            if (!updated)
              out.push_back({.key = key_lit, .val = val});
            c.skip_ws();
            if (c.input[c.pos] == '}')
              break;
            ++c.pos; // ','
          }
          return out;
        };
        const auto ma = collect(ca);
        const auto mb = collect(cb);
        if (ma.size() != mb.size())
          return false;
        for (const auto& [ka_lit, va_lit] : ma) {
          bool found = false;
          for (const auto& [kb_lit, vb_lit] : mb) {
            if (json_strings_equal(ka_lit, kb_lit)) {
              found = json_equal(va_lit, vb_lit);
              break;
            }
          }
          if (!found)
            return false;
        }
        return true;
      }
      }
    }
  } // namespace detail
} // namespace sj
