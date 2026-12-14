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
#include <Json.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace {
  TEST(Syntax, LiteralsAndWhitespace) {
    constexpr auto any_shape = sj::any();
    EXPECT_TRUE(sj::parse("null", any_shape));
    EXPECT_TRUE(sj::parse("true", any_shape));
    EXPECT_TRUE(sj::parse("false", any_shape));
    EXPECT_TRUE(sj::parse(" \t\r\n null \t\r\n ", any_shape));

    EXPECT_FALSE(sj::parse("", any_shape));
    EXPECT_FALSE(sj::parse("   ", any_shape));
    EXPECT_FALSE(sj::parse("Null", any_shape));
    EXPECT_FALSE(sj::parse("TRUE", any_shape));
    EXPECT_FALSE(sj::parse("nul", any_shape));
    EXPECT_FALSE(sj::parse("truX", any_shape));
    EXPECT_FALSE(sj::parse("fals", any_shape));
    EXPECT_FALSE(sj::parse("null true", any_shape));
    EXPECT_FALSE(sj::parse("\vnull", any_shape));
    EXPECT_FALSE(sj::parse("\fnull", any_shape));
    EXPECT_FALSE(sj::parse("\xEF\xBB\xBF{}", any_shape));
  }

  TEST(Syntax, Numbers) {
    std::int64_t iv = -1;
    const auto int_shape = sj::integer([&](std::int64_t v) { iv = v; });

    EXPECT_TRUE(sj::parse("0", int_shape));
    EXPECT_EQ(iv, 0);
    EXPECT_TRUE(sj::parse("-0", int_shape));
    EXPECT_EQ(iv, 0);
    EXPECT_TRUE(sj::parse("-0.0e10", int_shape));
    EXPECT_EQ(iv, 0);
    EXPECT_TRUE(sj::parse("9223372036854775807", int_shape));
    EXPECT_EQ(iv, std::numeric_limits<std::int64_t>::max());
    EXPECT_TRUE(sj::parse("-9223372036854775808", int_shape));
    EXPECT_EQ(iv, std::numeric_limits<std::int64_t>::min());
    EXPECT_TRUE(sj::parse("1.5e2", int_shape));
    EXPECT_EQ(iv, 150);
    EXPECT_TRUE(sj::parse("42.000", int_shape));
    EXPECT_EQ(iv, 42);
    EXPECT_TRUE(sj::parse("1500e-2", int_shape));
    EXPECT_EQ(iv, 15);

    EXPECT_FALSE(sj::parse("1.5", int_shape));
    EXPECT_FALSE(sj::parse("15e-2", int_shape));
    EXPECT_FALSE(sj::parse("9223372036854775808", int_shape));
    EXPECT_FALSE(sj::parse("-9223372036854775809", int_shape));
    EXPECT_FALSE(sj::parse("1e30", int_shape));

    std::uint64_t uv = 1;
    const auto uint_shape = sj::integer<std::uint64_t>([&](std::uint64_t v) { uv = v; });
    EXPECT_TRUE(sj::parse("-0", uint_shape));
    EXPECT_EQ(uv, 0u);
    EXPECT_TRUE(sj::parse("18446744073709551615", uint_shape));
    EXPECT_EQ(uv, std::numeric_limits<std::uint64_t>::max());
    EXPECT_FALSE(sj::parse("-1", uint_shape));
    EXPECT_FALSE(sj::parse("18446744073709551616", uint_shape));

    double dv = 1.0;
    const auto num_shape = sj::number([&](double v) { dv = v; });
    EXPECT_TRUE(sj::parse("-12.34e+2", num_shape));
    EXPECT_DOUBLE_EQ(dv, -1234.0);
    EXPECT_TRUE(sj::parse("1e-400", num_shape));
    EXPECT_DOUBLE_EQ(dv, 0.0);
    EXPECT_FALSE(sj::parse("1e400", num_shape));

    // Invalid RFC 8259 number formats.
    for (const std::string_view bad : {"01", "-01", "00", "-", "-.5", "1.", "1.e2", "1e", "1e+", "1e-"}) {
      EXPECT_FALSE(sj::parse(bad, num_shape)) << bad;
    }
    for (const std::string_view bad_tok : {"+1", ".5", "NaN", "Infinity", "-Infinity", "0x10"}) {
      EXPECT_FALSE(sj::parse(bad_tok, num_shape)) << bad_tok;
    }
  }

  TEST(Syntax, StringsAndUtf8) {
    std::string out;
    const auto str_shape = sj::string([&](std::string_view s) { out = s; });

    EXPECT_TRUE(sj::parse(R"("hello")", str_shape));
    EXPECT_EQ(out, "hello");

    EXPECT_TRUE(sj::parse(R"("\"\\\/\b\f\n\r\t")", str_shape));
    EXPECT_EQ(out, "\"\\/\b\f\n\r\t");

    // Embedded NUL via \u0000.
    EXPECT_TRUE(sj::parse(R"("a\u0000b")", str_shape));
    EXPECT_EQ(out, (std::string{"a\0b", 3}));

    // Surrogate pair U+1F600 (grinning face).
    EXPECT_TRUE(sj::parse(R"("\uD83D\uDE00")", str_shape));
    EXPECT_EQ(out, "\xF0\x9F\x98\x80");

    // Direct multi-byte UTF-8.
    EXPECT_TRUE(sj::parse("\"\xC2\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80\"", str_shape));
    EXPECT_EQ(out, "\xC2\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80");

    // Unterminated strings and unescaped control characters.
    EXPECT_FALSE(sj::parse("\"abc", str_shape));
    EXPECT_FALSE(sj::parse("\"a\nb\"", str_shape));
    EXPECT_FALSE(sj::parse("\"a\tb\"", str_shape));
    EXPECT_FALSE(sj::parse(std::string_view{"\"a\0b\"", 5}, str_shape));

    // Bad escapes and unpaired surrogates.
    EXPECT_FALSE(sj::parse(R"("\a")", str_shape));
    EXPECT_FALSE(sj::parse(R"("\'")", str_shape));
    EXPECT_FALSE(sj::parse(R"("\x41")", str_shape));
    EXPECT_FALSE(sj::parse(R"("\u123")", str_shape));
    EXPECT_FALSE(sj::parse(R"("\u123G")", str_shape));
    EXPECT_FALSE(sj::parse(R"("\uD83D")", str_shape));
    EXPECT_FALSE(sj::parse(R"("\uD83Dx")", str_shape));
    EXPECT_FALSE(sj::parse(R"("\uD83D\u0041")", str_shape));
    EXPECT_FALSE(sj::parse(R"("\uDE00")", str_shape));

    // Ill-formed UTF-8 sequences.
    const std::string_view bad_utf8[] = {
      "\"\x80\"",             // lone continuation
      "\"\xC0\xAF\"",         // 2-byte overlong
      "\"\xC1\xBF\"",         // 2-byte overlong
      "\"\xE0\x9F\x80\"",     // 3-byte overlong
      "\"\xED\xA0\x80\"",     // UTF-8 encoded surrogate U+D800
      "\"\xF0\x8F\x80\x80\"", // 4-byte overlong
      "\"\xF4\x90\x80\x80\"", // > U+10FFFF
      "\"\xF5\x80\x80\x80\"", // invalid lead byte
      "\"\xE2\x82\"",         // truncated 3-byte
    };
    for (const auto s : bad_utf8) {
      EXPECT_FALSE(sj::parse(s, str_shape));
    }
  }

  TEST(Syntax, ContainersAndDepthLimits) {
    constexpr auto any_shape = sj::any();
    EXPECT_TRUE(sj::parse("[]", any_shape));
    EXPECT_TRUE(sj::parse("{}", any_shape));
    EXPECT_TRUE(sj::parse(R"({"a": [1, true, null, {"b": "c"}]})", any_shape));

    // Malformed arrays and objects (tested both through sj::any skipper and typed schemas).
    const std::string_view malformed[] = {
      "[",
      "[1",
      "[1,]",
      "[,1]",
      "[1,,2]",
      "[1 2]",
      "[1}",
      "{",
      R"({"a"})",
      R"({"a":})",
      R"({"a":1,})",
      R"({,"a":1})",
      R"({1:2})",
      R"({'a':1})",
      R"({"a":1])",
      R"({"a":[1,2}})",
    };
    for (const auto bad : malformed) {
      EXPECT_FALSE(sj::parse(bad, any_shape)) << bad;
      EXPECT_FALSE(sj::parse(bad, sj::object())) << bad;
      EXPECT_FALSE(sj::parse(bad, sj::array())) << bad;
    }

    // Depth limit enforcement on skipped structures.
    std::string deep(300, '[');
    deep += '0';
    deep.append(300, ']');
    EXPECT_FALSE(sj::parse(deep, any_shape));

    std::string ok_deep(32, '[');
    ok_deep += '0';
    ok_deep.append(32, ']');
    EXPECT_TRUE(sj::parse(ok_deep, any_shape, {.max_depth = 32}));
    EXPECT_FALSE(sj::parse(ok_deep, any_shape, {.max_depth = 31}));

    // Depth limit enforcement on schema-matched structures.
    constexpr auto nested_obj = sj::object(sj::member<"a">(sj::object(sj::member<"b">(sj::integer()))));
    EXPECT_TRUE(sj::parse(R"({"a":{"b":1}})", nested_obj, {.max_depth = 2}));
    EXPECT_FALSE(sj::parse(R"({"a":{"b":1}})", nested_obj, {.max_depth = 1}));
  }
} // namespace
