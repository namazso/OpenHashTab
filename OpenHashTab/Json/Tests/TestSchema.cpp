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
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
  TEST(Schema, BasicObjectArrayExample) {
    std::vector<std::int64_t> values;
    const auto shape = sj::object(
      sj::member<"bleh">(
        sj::array(
          sj::integer([&](std::int64_t v) { values.push_back(v); })
        )
      )
    );

    ASSERT_TRUE(sj::parse(R"({"extra": {"x": [1, 2]}, "bleh": [10, -20, 30]})", shape));
    EXPECT_EQ(values, (std::vector<std::int64_t>{10, -20, 30}));

    // Escaped key matching the same member via the compile-time byte trie.
    values.clear();
    ASSERT_TRUE(sj::parse(R"({"\u0062leh": [7, 8]})", shape));
    EXPECT_EQ(values, (std::vector<std::int64_t>{7, 8}));
  }

  struct ConstexprTarget {
    std::int64_t id{};
    std::string_view tag;
    bool active{};
  };

  constexpr bool test_constexpr_parse() {
    constexpr auto shape = sj::strict_object(
      sj::member<"id">(sj::integer(sj::minimum(1), sj::bind<&ConstexprTarget::id>())),
      sj::member<"tag">(sj::string(sj::pattern<"^v[0-9]+\\.[0-9]+$">(), sj::bind<&ConstexprTarget::tag>())),
      sj::member<"active">(sj::boolean(sj::bind<&ConstexprTarget::active>()))
    );

    ConstexprTarget out{};
    const bool ok = sj::parse(R"({"id": 42, "tag": "v2.5", "active": true})", shape, out);
    if (!ok || out.id != 42 || out.tag != "v2.5" || !out.active)
      return false;

    return !sj::parse(R"({"id": 0, "tag": "v2.5", "active": true})", shape, out);
  }

  static_assert(test_constexpr_parse());

  TEST(Schema, NumericConstraintsAndNarrowDeduction) {
    int narrow = 0;
    const auto narrow_shape = sj::integer(
      sj::minimum(-10),
      sj::maximum(100),
      sj::exclusive_minimum(-10),
      sj::exclusive_maximum(100),
      sj::multiple_of(5),
      [&](int v) { narrow = v; }
    );

    EXPECT_TRUE(sj::parse("95", narrow_shape));
    EXPECT_EQ(narrow, 95);
    EXPECT_TRUE(sj::parse("-5", narrow_shape));
    EXPECT_EQ(narrow, -5);

    EXPECT_FALSE(sj::parse("-10", narrow_shape));
    EXPECT_FALSE(sj::parse("100", narrow_shape));
    EXPECT_FALSE(sj::parse("12", narrow_shape));
    EXPECT_FALSE(sj::parse("5000000000", sj::integer([&](int v) { narrow = v; })));

    // INT64_MIN with multiple_of must not trigger signed overflow.
    EXPECT_TRUE(sj::parse("-9223372036854775808", sj::integer(sj::multiple_of(2))));
    EXPECT_FALSE(sj::parse("-9223372036854775807", sj::integer(sj::multiple_of(2))));

    // Floating-point multiple_of.
    const auto dec_shape = sj::number(sj::minimum(0.0), sj::maximum(1.0), sj::multiple_of(0.1));
    EXPECT_TRUE(sj::parse("0.3", dec_shape));
    EXPECT_TRUE(sj::parse("0.7", dec_shape));
    EXPECT_TRUE(sj::parse("1.0", dec_shape));
    EXPECT_FALSE(sj::parse("0.35", dec_shape));
    EXPECT_FALSE(sj::parse("1.0000000001", sj::number(sj::multiple_of(1.0))));
  }

  TEST(Schema, StringCodepointLengthsAndRegexPatterns) {
    // minLength / maxLength count Unicode scalar values, not UTF-8 bytes.
    const auto len2 = sj::string(sj::min_length(2), sj::max_length(2));
    EXPECT_TRUE(sj::parse(R"("ab")", len2));
    EXPECT_TRUE(sj::parse("\"\xE2\x82\xAC\xF0\x9F\x98\x80\"", len2)); // "€😀" = 7 UTF-8 bytes, 2 code points
    EXPECT_TRUE(sj::parse(R"("\u20AC\uD83D\uDE00")", len2));
    EXPECT_FALSE(sj::parse("\"\xF0\x9F\x98\x80\"", len2));
    EXPECT_FALSE(sj::parse(R"("abc")", len2));

    // Unanchored vs anchored patterns, quantifiers, character classes, and escapes.
    const auto sha256_hex = sj::string(sj::pattern<"^[0-9a-fA-F]{64}$">());
    EXPECT_TRUE(sj::parse(R"("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")", sha256_hex));
    EXPECT_FALSE(sj::parse(R"("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b85")", sha256_hex));
    EXPECT_FALSE(sj::parse(R"("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b85g")", sha256_hex));

    const auto semver = sj::string(sj::pattern<"^v?(?:0|[1-9]\\d*)\\.(?:0|[1-9]\\d*)\\.(?:0|[1-9]\\d*)(?:-[\\w.]+)?$">());
    EXPECT_TRUE(sj::parse(R"("v3.1.0")", semver));
    EXPECT_TRUE(sj::parse(R"("1.0.2-rc.1")", semver));
    EXPECT_FALSE(sj::parse(R"("v01.2.3")", semver));

    // Unanchored substring match (JSON Schema default) and escaped JSON input.
    const auto sub_pat = sj::string(sj::pattern<"foo|bar">());
    EXPECT_TRUE(sj::parse(R"("xxfooyy")", sub_pat));
    EXPECT_TRUE(sj::parse(R"("xx\u0062aryy")", sub_pat));
    EXPECT_FALSE(sj::parse(R"("baz")", sub_pat));

    // Negated bracket classes and bounded quantifiers {m,n} and {m,}.
    const auto cls_pat = sj::string(sj::pattern<"^[^0-9]{2,4}\\d{2,}$">());
    EXPECT_TRUE(sj::parse(R"("ab12")", cls_pat));
    EXPECT_TRUE(sj::parse(R"("abcd12345")", cls_pat));
    EXPECT_FALSE(sj::parse(R"("a12")", cls_pat));
    EXPECT_FALSE(sj::parse(R"("abcde12")", cls_pat));
    EXPECT_FALSE(sj::parse(R"("ab1")", cls_pat));
  }

  TEST(Schema, ConstAndEnums) {
    EXPECT_TRUE(sj::parse("null", sj::const_<nullptr>()));
    EXPECT_TRUE(sj::parse("true", sj::const_<true>()));
    EXPECT_FALSE(sj::parse("false", sj::const_<true>()));
    EXPECT_TRUE(sj::parse("42", sj::const_<42>()));
    EXPECT_TRUE(sj::parse("42.0", sj::const_<42>()));
    EXPECT_FALSE(sj::parse("true", sj::const_<1>()));
    EXPECT_TRUE(sj::parse("3.5", sj::const_<3.5>()));
    EXPECT_TRUE(sj::parse(R"("ok")", sj::const_<"ok">()));
    EXPECT_TRUE(sj::parse(R"("\u006fk")", sj::const_<"ok">()));

    std::string_view color;
    const auto color_enum = sj::enum_<"red", "green", "blue">([&](std::string_view c) { color = c; });
    ASSERT_TRUE(sj::parse(R"("\u0067reen")", color_enum));
    EXPECT_EQ(color, "green");
    EXPECT_FALSE(sj::parse(R"("yellow")", color_enum));

    std::int64_t code = 0;
    const auto num_enum = sj::enum_<200, 204, 404>([&](std::int64_t c) { code = c; });
    ASSERT_TRUE(sj::parse("204.0", num_enum));
    EXPECT_EQ(code, 204);
    EXPECT_FALSE(sj::parse("500", num_enum));

    // Heterogeneous enum: string | integer | boolean | null.
    std::string_view matched_raw;
    const auto mixed = sj::enum_<"auto", 0, false, nullptr>([&](std::string_view raw) { matched_raw = raw; });
    EXPECT_TRUE(sj::parse(R"("auto")", mixed));
    EXPECT_EQ(matched_raw, R"("auto")");
    EXPECT_TRUE(sj::parse("0.0", mixed));
    EXPECT_TRUE(sj::parse("false", mixed));
    EXPECT_TRUE(sj::parse("null", mixed));
    EXPECT_FALSE(sj::parse("1", mixed));
    EXPECT_FALSE(sj::parse("true", mixed));
  }

  TEST(Schema, ArraysTuplesContainsAndUniqueItems) {
    std::size_t reported_len = 0;
    const auto arr = sj::array(
      sj::integer(),
      sj::min_items(2),
      sj::max_items(4),
      sj::unique_items,
      sj::contains(sj::integer(sj::minimum(10)), 1, 2),
      [&](std::size_t n) { reported_len = n; }
    );

    ASSERT_TRUE(sj::parse("[1, 10, 20]", arr));
    EXPECT_EQ(reported_len, 3u);
    EXPECT_FALSE(sj::parse("[10]", arr));
    EXPECT_FALSE(sj::parse("[1, 2, 3, 4, 10]", arr));
    EXPECT_FALSE(sj::parse("[1, 2, 3]", arr));
    EXPECT_FALSE(sj::parse("[10, 20, 30]", arr));
    EXPECT_FALSE(sj::parse("[1, 10, 1.0]", arr));

    // Semantic uniqueness across strings, numbers, arrays, and key-reordered objects.
    const auto uniq_any = sj::array(sj::unique_items);
    EXPECT_FALSE(sj::parse(R"(["a", "\u0061"])", uniq_any));
    EXPECT_FALSE(sj::parse("[-0, 0.0e5]", uniq_any));
    EXPECT_FALSE(sj::parse(R"([{"a": 1, "b": 2}, {"b": 2.0, "a": 1}])", uniq_any));
    EXPECT_TRUE(sj::parse(R"([1, "1", true, null, {"a": 1, "b": 2}, {"a": 1, "b": 3}])", uniq_any));

    // Tuple and prefixItems + tail items.
    std::int64_t a = 0;
    std::string b;
    bool c = false;
    const auto tup = sj::tuple(
      sj::integer(sj::into(a)),
      sj::string(sj::into(b)),
      sj::boolean(sj::into(c))
    );
    ASSERT_TRUE(sj::parse(R"([7, "hi", true])", tup));
    EXPECT_EQ(a, 7);
    EXPECT_EQ(b, "hi");
    EXPECT_TRUE(c);
    EXPECT_FALSE(sj::parse(R"([7, "hi"])", tup));
    EXPECT_FALSE(sj::parse(R"([7, "hi", true, null])", tup));

    std::vector<std::int64_t> tail;
    std::string head;
    const auto pref = sj::array(
      sj::integer([&](std::int64_t v) { tail.push_back(v); }),
      sj::prefix_items(sj::string(sj::into(head)))
    );
    ASSERT_TRUE(sj::parse(R"(["header", 1, 2, 3])", pref));
    EXPECT_EQ(head, "header");
    EXPECT_EQ(tail, (std::vector<std::int64_t>{1, 2, 3}));
  }

  TEST(Schema, ObjectFeatures) {
    // Required, optional, duplicate member rejection, patternProperties, additionalProperties,
    // propertyNames, min/maxProperties, dependentRequired, and dependentSchemas.
    int id = 0;
    std::string opt_note = "unset";
    std::map<std::string, std::int64_t> x_fields;
    std::map<std::string, std::string> extras;
    std::string cur_key;

    const auto obj = sj::object(
      sj::member<"id">(sj::integer(sj::into(id))),
      sj::optional_member<"note">(sj::string(sj::into(opt_note))),
      sj::pattern_member<"^x_">(sj::integer([&](std::int64_t v) { x_fields["last"] = v; })),
      sj::additional_properties(
        sj::string([&](std::string_view v) { extras[cur_key] = v; }),
        [&](std::string_view k) { cur_key = k; }
      ),
      sj::property_names(sj::string(sj::max_length(16), sj::pattern<"^[a-z_]+$">())),
      sj::min_properties(2),
      sj::max_properties(6),
      sj::dependent_required<"billing", "card">(),
      sj::dependent_schema<"vip">(sj::object(sj::member<"tier">(sj::integer(sj::minimum(1)))))
    );

    ASSERT_TRUE(sj::parse(R"({"id": 5, "x_rate": 99, "tag": "alpha"})", obj));
    EXPECT_EQ(id, 5);
    EXPECT_EQ(opt_note, "unset");
    EXPECT_EQ(x_fields["last"], 99);
    EXPECT_EQ(extras["tag"], "alpha");

    // Duplicate known key rejected.
    EXPECT_FALSE(sj::parse(R"({"id": 1, "id": 2})", obj));

    // Missing required key.
    EXPECT_FALSE(sj::parse(R"({"note": "hi", "tag": "a"})", obj));

    // min_properties violation.
    EXPECT_FALSE(sj::parse(R"({"id": 1})", obj));

    // property_names violation.
    EXPECT_FALSE(sj::parse(R"({"id": 1, "BAD": "x"})", obj));

    // dependent_required violation and satisfaction.
    EXPECT_FALSE(sj::parse(R"({"id": 1, "billing": "addr"})", obj));
    EXPECT_TRUE(sj::parse(R"({"id": 1, "billing": "addr", "card": "4111"})", obj));

    // dependent_schema violation and satisfaction.
    EXPECT_FALSE(sj::parse(R"({"id": 1, "vip": "yes"})", obj));
    const auto dep_obj = sj::object(
      sj::member<"id">(sj::integer()),
      sj::dependent_schema<"vip">(sj::object(sj::member<"tier">(sj::integer(sj::minimum(1)))))
    );
    EXPECT_TRUE(sj::parse(R"({"id": 1, "vip": true, "tier": 2})", dep_obj));
    EXPECT_FALSE(sj::parse(R"({"id": 1, "vip": true, "tier": 0})", dep_obj));

    // strict_object / no_additional_properties.
    const auto strict = sj::strict_object(sj::member<"a">(sj::integer()));
    EXPECT_TRUE(sj::parse(R"({"a": 1})", strict));
    EXPECT_FALSE(sj::parse(R"({"a": 1, "b": 2})", strict));

    // sj::map shorthand.
    std::map<std::string, int> counts;
    std::string kbuf;
    const auto map_shape = sj::map(
      sj::integer([&](int v) { counts[kbuf] = v; }),
      [&](std::string_view k) { kbuf = k; }
    );
    ASSERT_TRUE(sj::parse(R"({"apples": 3, "oranges": 5})", map_shape));
    EXPECT_EQ(counts["apples"], 3);
    EXPECT_EQ(counts["oranges"], 5);
  }

  TEST(Schema, CombinatorsAndSinglePassCallbacks) {
    // nullable with a separate callback for null.
    int nulls = 0;
    std::int64_t maybe = 0;
    const auto maybe_int = sj::nullable(sj::integer(sj::into(maybe)), [&] { ++nulls; });
    EXPECT_TRUE(sj::parse("7", maybe_int));
    EXPECT_EQ(maybe, 7);
    EXPECT_EQ(nulls, 0);
    EXPECT_TRUE(sj::parse(" null ", maybe_int));
    EXPECT_EQ(maybe, 7);
    EXPECT_EQ(nulls, 1);
    EXPECT_FALSE(sj::parse("nul", maybe_int));
    EXPECT_FALSE(sj::parse(R"("7")", maybe_int));
    EXPECT_FALSE(sj::parse("", maybe_int));
    EXPECT_EQ(nulls, 1);
    EXPECT_TRUE(sj::parse("[1, null, 3]", sj::array(sj::nullable(sj::integer()))));

    // all_of: requires all branches and invokes callbacks in order.
    std::vector<int> trace;
    const auto all = sj::all_of(
      sj::integer(sj::minimum(0), [&](int v) { trace.push_back(v); }),
      sj::integer(sj::maximum(10), [&](int v) { trace.push_back(v * 10); })
    );
    ASSERT_TRUE(sj::parse("4", all));
    EXPECT_EQ(trace, (std::vector<int>{4, 40}));
    EXPECT_FALSE(sj::parse("20", all));
    EXPECT_FALSE(sj::parse("-1", all));

    // not_: rejects matching values, suppresses callbacks, and still rejects broken JSON syntax.
    bool not_cb = false;
    const auto not_int = sj::not_(sj::integer([&](std::int64_t) { not_cb = true; }));
    EXPECT_TRUE(sj::parse(R"("hello")", not_int));
    EXPECT_TRUE(sj::parse("[1, 2, 3]", not_int));
    EXPECT_FALSE(sj::parse("42", not_int));
    EXPECT_FALSE(sj::parse("[1, 2, ]", not_int));
    EXPECT_FALSE(not_cb);

    // if_then_else doesn't run callbacks on the condition.
    int chosen = 0;
    bool cond_cb = false;
    const auto cond = sj::if_then_else(
      sj::object(sj::member<"kind">(sj::const_<"num">([&] { cond_cb = true; }))),
      sj::object(sj::member<"val">(sj::integer([&](int v) { chosen = v; }))),
      sj::object(sj::member<"val">(sj::string([&](std::string_view s) { chosen = static_cast<int>(s.size()); })))
    );
    ASSERT_TRUE(sj::parse(R"({"kind": "num", "val": 77})", cond));
    EXPECT_EQ(chosen, 77);
    ASSERT_TRUE(sj::parse(R"({"kind": "str", "val": "abcd"})", cond));
    EXPECT_EQ(chosen, 4);
    EXPECT_FALSE(sj::parse(R"({"kind": "num", "val": "oops"})", cond));
    EXPECT_FALSE(cond_cb);

    // Earlier callbacks still run if parsing fails later.
    std::vector<int> items;
    const auto doc = sj::object(
      sj::member<"list">(sj::array(sj::integer([&](int v) { items.push_back(v); }))),
      sj::member<"must_exist">(sj::boolean())
    );
    EXPECT_FALSE(sj::parse(R"({"list": [1, 2, 3]})", doc));
    EXPECT_EQ(items, (std::vector<int>{1, 2, 3}));
    items.clear();
    EXPECT_FALSE(sj::parse(R"({"list": [4, 5], "must_exist": true} garbage)", doc));
    EXPECT_EQ(items, (std::vector<int>{4, 5}));
    items.clear();
    EXPECT_FALSE(sj::parse(R"({"list": [6, "x", 7], "must_exist": true})", doc));
    EXPECT_EQ(items, (std::vector<int>{6}));

    // Fluent hooks .before(), .then(), .where().
    std::vector<std::string> events;
    const auto hooked = sj::integer([&](int v) { events.push_back(std::to_string(v)); })
                          .before([&] { events.push_back("before"); })
                          .then([&](std::string_view raw) { events.push_back(std::string{"after:"} + std::string{raw}); })
                          .where([](std::string_view raw) { return raw != "13"; });
    ASSERT_TRUE(sj::parse("42", hooked));
    EXPECT_EQ(events, (std::vector<std::string>{"before", "42", "after:42"}));
    EXPECT_FALSE(sj::parse("13", hooked));
  }

  TEST(Schema, RealWorldGitHubAndVirusTotalPayloads) {
    // GitHub release response shape.
    std::string tag;
    const auto gh_shape = sj::object(
      sj::member<"tag_name">(sj::string(sj::into(tag)))
    );
    ASSERT_TRUE(sj::parse(R"({"url":"https://api.github.com/repos/namazso/OpenHashTab/releases/1","assets":[{"id":1,"name":"OpenHashTab_setup.exe"}],"tag_name":"v3.1.0","draft":false})", gh_shape));
    EXPECT_EQ(tag, "v3.1.0");
    EXPECT_FALSE(sj::parse(R"({"message":"API rate limit exceeded"})", gh_shape));

    // VirusTotal Sysinternals file-reports response shape.
    struct Report {
      std::string permalink;
      int positives{};
      int total{};
      bool found{};
    };

    std::map<std::string, Report> reports;
    std::string hash;
    Report cur{};

    const auto item = sj::object(
      sj::member<"found">(sj::boolean(sj::into(cur.found))),
      sj::member<"hash">(sj::string(sj::into(hash))),
      sj::optional_member<"permalink">(sj::nullable(sj::string(sj::into(cur.permalink)))),
      sj::optional_member<"positives">(sj::nullable(sj::integer(sj::into(cur.positives)))),
      sj::optional_member<"total">(sj::nullable(sj::integer(sj::into(cur.total)))),
      [&] { reports.insert_or_assign(std::move(hash), std::exchange(cur, {})); }
    );

    const auto vt_shape = sj::object(
      sj::member<"data">(sj::array(item))
    );

    constexpr std::string_view vt_reply = R"({
      "result": 1,
      "data": [
        {
          "positives": 2,
          "total": 72,
          "permalink": "https://www.virustotal.com/gui/file/abc",
          "found": true,
          "hash": "aaa111"
        },
        {
          "hash": "bbb222",
          "found": false,
          "permalink": "",
          "positives": null,
          "msg": "Hash Not Found"
        }
      ]
    })";

    ASSERT_TRUE(sj::parse(vt_reply, vt_shape));
    ASSERT_EQ(reports.size(), 2u);
    EXPECT_TRUE(reports["aaa111"].found);
    EXPECT_EQ(reports["aaa111"].positives, 2);
    EXPECT_EQ(reports["aaa111"].total, 72);
    EXPECT_EQ(reports["aaa111"].permalink, "https://www.virustotal.com/gui/file/abc");
    EXPECT_FALSE(reports["bbb222"].found);
    EXPECT_EQ(reports["bbb222"].positives, 0);
    EXPECT_TRUE(reports["bbb222"].permalink.empty());
  }
} // namespace
