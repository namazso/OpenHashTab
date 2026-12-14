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
#include "Lexer.h"

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

// Schema-driven, non-allocating C++23 JSON validator and SAX-style parser.
// Callbacks run as values are parsed, even if parsing fails later.
namespace sj {
  namespace detail {
    struct schema_tag {};

    struct rule_base {};

    struct number_rule_tag : rule_base {};

    struct string_rule_tag : rule_base {};

    struct bool_rule_tag : rule_base {};

    struct array_rule_tag : rule_base {};

    struct object_rule_tag : rule_base {};

    struct predicate_rule_tag : number_rule_tag
        , string_rule_tag
        , bool_rule_tag {};

    struct noop_cb {};

    struct no_context {};

    template <typename T>
    inline constexpr bool is_noop_v = std::same_as<std::remove_cvref_t<T>, noop_cb>;

    template <typename T>
    concept schema_type = std::derived_from<std::remove_cvref_t<T>, schema_tag>;

    template <typename T>
    concept callback_arg =
      !std::derived_from<std::remove_cvref_t<T>, schema_tag>
      && !std::derived_from<std::remove_cvref_t<T>, rule_base>
      && (std::is_class_v<std::remove_cvref_t<T>> || std::is_function_v<std::remove_pointer_t<std::remove_cvref_t<T>>>);

    template <typename T>
    struct is_number_rule : std::bool_constant<std::derived_from<std::remove_cvref_t<T>, number_rule_tag>> {};

    template <typename T>
    struct is_string_rule : std::bool_constant<std::derived_from<std::remove_cvref_t<T>, string_rule_tag>> {};

    template <typename T>
    struct is_bool_rule : std::bool_constant<std::derived_from<std::remove_cvref_t<T>, bool_rule_tag>> {};

    template <typename T>
    struct is_array_rule : std::bool_constant<std::derived_from<std::remove_cvref_t<T>, array_rule_tag>> {};

    template <typename T>
    struct is_object_rule : std::bool_constant<std::derived_from<std::remove_cvref_t<T>, object_rule_tag>> {};

    template <template <typename> class IsRule, typename... Args>
    consteval bool check_rule_cb_pack() noexcept {
      if constexpr (sizeof...(Args) == 0) {
        return true;
      } else {
        constexpr std::array<bool, sizeof...(Args)> is_r{IsRule<Args>::value...};
        constexpr std::array<bool, sizeof...(Args)> is_cb{callback_arg<Args>...};
        for (std::size_t i = 0; i + 1 < sizeof...(Args); ++i) {
          if (!is_r[i])
            return false;
        }
        return is_r.back() || is_cb.back();
      }
    }

    template <template <typename> class IsRule, typename... Args>
    consteval bool pack_has_trailing_cb() noexcept {
      if constexpr (sizeof...(Args) == 0) {
        return false;
      } else {
        using Last = std::tuple_element_t<sizeof...(Args) - 1, std::tuple<Args...>>;
        return !IsRule<Last>::value && callback_arg<Last>;
      }
    }

    template <template <typename> class IsRule, typename... Args>
    constexpr auto split_rules_and_cb(Args&&... args) {
      if constexpr (!pack_has_trailing_cb<IsRule, Args...>()) {
        return std::pair{
          std::tuple<std::decay_t<Args>...>{std::forward<Args>(args)...},
          noop_cb{},
        };
      } else {
        auto all = std::forward_as_tuple(std::forward<Args>(args)...);
        return [&]<std::size_t... Is>(std::index_sequence<Is...>) {
          return std::pair{
            std::tuple<std::decay_t<std::tuple_element_t<Is, decltype(all)>>...>{
                                                                                 std::get<Is>(std::move(all))...,
                                                                                 },
            std::decay_t<std::tuple_element_t<sizeof...(Args) - 1, decltype(all)>>{
                                                                                 std::get<sizeof...(Args) - 1>(std::move(all)),
                                                                                 },
          };
        }(std::make_index_sequence<sizeof...(Args) - 1>{});
      }
    }

    template <typename Cb, typename Ctx, typename... Vals>
    constexpr void invoke_cb(const Cb& cb, Ctx& ctx, Vals&&... vals) {
      if constexpr (is_noop_v<Cb>) {
        return;
      } else if constexpr (std::same_as<std::remove_cvref_t<Ctx>, no_context>) {
        if constexpr (std::invocable<const Cb&, Vals...>) {
          cb(std::forward<Vals>(vals)...);
        } else if constexpr (std::invocable<const Cb&>) {
          cb();
        } else {
          static_assert(std::invocable<const Cb&, Vals...>, "callback signature does not match schema value");
        }
      } else {
        if constexpr (std::invocable<const Cb&, Ctx&, Vals...>) {
          cb(ctx, std::forward<Vals>(vals)...);
        } else if constexpr (std::invocable<const Cb&, Vals...>) {
          cb(std::forward<Vals>(vals)...);
        } else if constexpr (std::invocable<const Cb&, Ctx&>) {
          cb(ctx);
        } else if constexpr (std::invocable<const Cb&>) {
          cb();
        } else {
          static_assert(std::invocable<const Cb&, Ctx&, Vals...>, "callback signature does not match context/value");
        }
      }
    }

    // Extracts a narrow integral or float parameter from a monomorphic callable so sj::integer(cb)
    // validates the callback's own integer range without implicit narrowing warnings.
    template <typename Default, template <typename> class Accept, typename Sig>
    struct callable_arg_from_sig {
      using type = Default;
    };

    template <typename Default, template <typename> class Accept, typename R, typename Arg>
      requires Accept<std::remove_cvref_t<Arg>>::value
    struct callable_arg_from_sig<Default, Accept, R (*)(Arg)> {
      using type = std::remove_cvref_t<Arg>;
    };

    template <typename Default, template <typename> class Accept, typename R, typename Arg>
      requires Accept<std::remove_cvref_t<Arg>>::value
    struct callable_arg_from_sig<Default, Accept, R (*)(Arg) noexcept> {
      using type = std::remove_cvref_t<Arg>;
    };

    template <typename Default, template <typename> class Accept, typename C, typename R, typename Arg>
      requires Accept<std::remove_cvref_t<Arg>>::value
    struct callable_arg_from_sig<Default, Accept, R (C::*)(Arg) const> {
      using type = std::remove_cvref_t<Arg>;
    };

    template <typename Default, template <typename> class Accept, typename C, typename R, typename Arg>
      requires Accept<std::remove_cvref_t<Arg>>::value
    struct callable_arg_from_sig<Default, Accept, R (C::*)(Arg) const noexcept> {
      using type = std::remove_cvref_t<Arg>;
    };

    template <typename Default, template <typename> class Accept, typename C, typename R, typename Arg>
      requires Accept<std::remove_cvref_t<Arg>>::value
    struct callable_arg_from_sig<Default, Accept, R (C::*)(Arg)> {
      using type = std::remove_cvref_t<Arg>;
    };

    template <typename Default, template <typename> class Accept, typename C, typename R, typename Arg>
      requires Accept<std::remove_cvref_t<Arg>>::value
    struct callable_arg_from_sig<Default, Accept, R (C::*)(Arg) noexcept> {
      using type = std::remove_cvref_t<Arg>;
    };

    template <typename Default, template <typename> class Accept, typename C, typename R, typename Ctx, typename Arg>
      requires Accept<std::remove_cvref_t<Arg>>::value
    struct callable_arg_from_sig<Default, Accept, R (C::*)(Ctx, Arg) const> {
      using type = std::remove_cvref_t<Arg>;
    };

    template <typename Default, template <typename> class Accept, typename C, typename R, typename Ctx, typename Arg>
      requires Accept<std::remove_cvref_t<Arg>>::value
    struct callable_arg_from_sig<Default, Accept, R (C::*)(Ctx, Arg) const noexcept> {
      using type = std::remove_cvref_t<Arg>;
    };

    template <typename T>
    struct accept_non_bool_int : std::bool_constant<std::integral<T> && !std::same_as<T, bool>> {};

    template <typename T>
    struct accept_float : std::bool_constant<std::floating_point<T>> {};

    template <typename Default, template <typename> class Accept, typename Cb>
    consteval auto deduce_callable_arg() {
      using Clean = std::remove_cvref_t<Cb>;
      if constexpr (std::is_pointer_v<Clean>) {
        return std::type_identity<typename callable_arg_from_sig<Default, Accept, Clean>::type>{};
      } else if constexpr (requires { &Clean::operator(); }) {
        return std::type_identity<typename callable_arg_from_sig<Default, Accept, decltype(&Clean::operator())>::type>{};
      } else {
        return std::type_identity<Default>{};
      }
    }

    template <typename Cb>
    using deduce_int_t = typename decltype(deduce_callable_arg<std::int64_t, accept_non_bool_int, Cb>())::type;

    template <typename Cb>
    using deduce_float_t = typename decltype(deduce_callable_arg<double, accept_float, Cb>())::type;

    template <std::floating_point F>
    [[nodiscard]] constexpr bool fp_equal(F a, F b) noexcept {
      return !(a < b) && !(b < a);
    }

    template <typename Inner, typename BeforeCb, typename AfterCb, typename WherePred>
    struct hooked_schema;

    // Derived schemas implement run<Emit>(cursor&, ctx). Emit = false skips callbacks.
    struct schema_base : schema_tag {
      template <typename Self, callback_arg Fn>
      [[nodiscard]] constexpr auto then(this Self&& self, Fn&& fn);

      template <typename Self, callback_arg Fn>
      [[nodiscard]] constexpr auto before(this Self&& self, Fn&& fn);

      template <typename Self, callback_arg Pred>
      [[nodiscard]] constexpr auto where(this Self&& self, Pred&& pred);
    };

    template <typename Inner, typename BeforeCb, typename AfterCb, typename WherePred>
    struct hooked_schema : schema_base {
      Inner inner;
      BeforeCb on_before;
      AfterCb on_after;
      WherePred pred;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        c.skip_ws();
        const std::size_t start = c.pos;
        if constexpr (Emit && !is_noop_v<BeforeCb>)
          invoke_cb(on_before, ctx);
        if (!inner.template run<Emit>(c, ctx))
          return false;
        const std::string_view raw = c.input.substr(start, c.pos - start);
        if constexpr (!is_noop_v<WherePred>) {
          if (!pred(raw))
            return false;
        }
        if constexpr (Emit && !is_noop_v<AfterCb>)
          invoke_cb(on_after, ctx, raw);
        return true;
      }
    };

    template <typename Self, callback_arg Fn>
    constexpr auto schema_base::then(this Self&& self, Fn&& fn) {
      return hooked_schema<std::decay_t<Self>, noop_cb, std::decay_t<Fn>, noop_cb>{
        {},
        std::forward<Self>(self),
        noop_cb{},
        std::forward<Fn>(fn),
        noop_cb{},
      };
    }

    template <typename Self, callback_arg Fn>
    constexpr auto schema_base::before(this Self&& self, Fn&& fn) {
      return hooked_schema<std::decay_t<Self>, std::decay_t<Fn>, noop_cb, noop_cb>{
        {},
        std::forward<Self>(self),
        std::forward<Fn>(fn),
        noop_cb{},
        noop_cb{},
      };
    }

    template <typename Self, callback_arg Pred>
    constexpr auto schema_base::where(this Self&& self, Pred&& pred) {
      return hooked_schema<std::decay_t<Self>, noop_cb, noop_cb, std::decay_t<Pred>>{
        {},
        std::forward<Self>(self),
        noop_cb{},
        noop_cb{},
        std::forward<Pred>(pred),
      };
    }

    // --- Validation rules ---

    template <typename Pred>
    struct satisfies_rule : predicate_rule_tag {
      Pred pred;

      template <typename Val>
      [[nodiscard]] constexpr bool check(const Val& v) const {
        return static_cast<bool>(pred(v));
      }
    };

    template <typename Bound>
    struct minimum_rule : number_rule_tag {
      Bound bound;

      template <typename Val>
      [[nodiscard]] constexpr bool check(Val v) const noexcept {
        if constexpr (std::integral<Val> && std::integral<Bound>) {
          return std::cmp_greater_equal(v, bound);
        } else {
          return static_cast<double>(v) >= static_cast<double>(bound);
        }
      }
    };

    template <typename Bound>
    struct maximum_rule : number_rule_tag {
      Bound bound;

      template <typename Val>
      [[nodiscard]] constexpr bool check(Val v) const noexcept {
        if constexpr (std::integral<Val> && std::integral<Bound>) {
          return std::cmp_less_equal(v, bound);
        } else {
          return static_cast<double>(v) <= static_cast<double>(bound);
        }
      }
    };

    template <typename Bound>
    struct exclusive_minimum_rule : number_rule_tag {
      Bound bound;

      template <typename Val>
      [[nodiscard]] constexpr bool check(Val v) const noexcept {
        if constexpr (std::integral<Val> && std::integral<Bound>) {
          return std::cmp_greater(v, bound);
        } else {
          return static_cast<double>(v) > static_cast<double>(bound);
        }
      }
    };

    template <typename Bound>
    struct exclusive_maximum_rule : number_rule_tag {
      Bound bound;

      template <typename Val>
      [[nodiscard]] constexpr bool check(Val v) const noexcept {
        if constexpr (std::integral<Val> && std::integral<Bound>) {
          return std::cmp_less(v, bound);
        } else {
          return static_cast<double>(v) < static_cast<double>(bound);
        }
      }
    };

    template <typename Divisor>
    struct multiple_of_rule : number_rule_tag {
      Divisor divisor;

      template <typename Val>
      [[nodiscard]] constexpr bool check(Val v) const noexcept {
        if constexpr (std::integral<Val> && std::integral<Divisor>) {
          if (divisor <= 0)
            return false;
          std::uint64_t mag = 0;
          if constexpr (std::unsigned_integral<Val>) {
            mag = static_cast<std::uint64_t>(v);
          } else {
            if (v < 0) {
              const auto pos_max = static_cast<std::uint64_t>(std::numeric_limits<Val>::max());
              mag = v == std::numeric_limits<Val>::min() ? pos_max + 1u : static_cast<std::uint64_t>(-v);
            } else {
              mag = static_cast<std::uint64_t>(v);
            }
          }
          return (mag % static_cast<std::uint64_t>(divisor)) == 0;
        } else {
          const double d = static_cast<double>(divisor);
          if (!(d > 0.0))
            return false;
          const double q = static_cast<double>(v) / d;
          if (!is_finite_fp(q))
            return false;
          const double abs_q = q < 0.0 ? -q : q;
          double nearest = 0.0;
          if (abs_q < 9007199254740992.0) {
            const auto trunc = static_cast<std::int64_t>(q);
            const double diff = q - static_cast<double>(trunc);
            if (diff >= 0.5)
              nearest = static_cast<double>(trunc + 1);
            else if (diff <= -0.5)
              nearest = static_cast<double>(trunc - 1);
            else
              nearest = static_cast<double>(trunc);
          } else {
            nearest = q; // All IEEE-754 doubles >= 2^53 are already exact integers.
          }
          const double err = q < nearest ? nearest - q : q - nearest;
          const double abs_n = nearest < 0.0 ? -nearest : nearest;
          const double scale = abs_n > 1.0 ? abs_n : 1.0;
          return err <= 8.0 * std::numeric_limits<double>::epsilon() * scale;
        }
      }
    };

    struct min_length_rule : string_rule_tag {
      std::size_t min_cp{};
      static constexpr bool needs_unescaped = false;

      [[nodiscard]] constexpr bool check_len(std::size_t cp) const noexcept {
        return cp >= min_cp;
      }

      [[nodiscard]] static constexpr bool check(std::string_view) noexcept { return true; }
    };

    struct max_length_rule : string_rule_tag {
      std::size_t max_cp{};
      static constexpr bool needs_unescaped = false;

      [[nodiscard]] constexpr bool check_len(std::size_t cp) const noexcept {
        return cp <= max_cp;
      }

      [[nodiscard]] static constexpr bool check(std::string_view) noexcept { return true; }
    };

    template <fixed_string Pat>
    struct pattern_rule : string_rule_tag {
      static constexpr bool needs_unescaped = true;

      [[nodiscard]] static constexpr bool check_len(std::size_t) noexcept { return true; }

      [[nodiscard]] static constexpr bool check(std::string_view utf8) noexcept {
        return regex_match<Pat>(utf8);
      }
    };

    template <typename Rule>
    consteval bool string_rule_needs_unescaped() noexcept {
      if constexpr (requires { Rule::needs_unescaped; })
        return Rule::needs_unescaped;
      else
        return true; // satisfies_rule inspects the unescaped text
    }

    template <typename Val, typename... Rules>
    [[nodiscard]] constexpr bool check_all_value_rules(const Val& v, const std::tuple<Rules...>& rules) {
      return std::apply([&](const auto&... r) { return (r.check(v) && ...); }, rules);
    }

    // --- Primitive schemas ---

    template <typename Cb>
    struct null_schema : schema_base {
      Cb cb;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        if (!parse_null_token(c))
          return false;
        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, nullptr);
        return true;
      }
    };

    template <typename Cb, typename... Rules>
    struct boolean_schema : schema_base {
      std::tuple<Rules...> rules;
      Cb cb;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        const auto val = parse_bool_token(c);
        if (!val || !check_all_value_rules(*val, rules))
          return false;
        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, *val);
        return true;
      }
    };

    template <std::integral Int, typename Cb, typename... Rules>
    struct integer_schema : schema_base {
      std::tuple<Rules...> rules;
      Cb cb;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        const auto tok = scan_number(c);
        if (!tok)
          return false;
        const auto val = convert_integer<Int>(*tok);
        if (!val || !check_all_value_rules(*val, rules))
          return false;
        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, *val);
        return true;
      }
    };

    template <std::floating_point Float, typename Cb, typename... Rules>
    struct number_schema : schema_base {
      std::tuple<Rules...> rules;
      Cb cb;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        const auto tok = scan_number(c);
        if (!tok)
          return false;
        const auto val = convert_float<Float>(*tok);
        if (!val || !check_all_value_rules(*val, rules))
          return false;
        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, *val);
        return true;
      }
    };

    template <typename Cb, typename... Rules>
    struct string_schema : schema_base {
      static constexpr bool k_rules_need_unescaped = (false || ... || string_rule_needs_unescaped<Rules>());

      std::tuple<Rules...> rules;
      Cb cb;

      [[nodiscard]] constexpr bool check_lengths(std::size_t cp) const noexcept {
        const auto one = [&]<typename R>(const R& r) noexcept {
          if constexpr (requires { r.check_len(cp); })
            return r.check_len(cp);
          else
            return true;
        };
        return std::apply([&](const auto&... r) { return (one(r) && ...); }, rules);
      }

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        c.skip_ws();
        const auto scanned = scan_string_at(c, noop_byte_sink{});
        if (!scanned || !check_lengths(scanned->codepoints))
          return false;

        if constexpr (k_rules_need_unescaped || (Emit && !is_noop_v<Cb>)) {
          if (!scanned->has_escapes) {
            if constexpr (k_rules_need_unescaped) {
              if (!check_all_value_rules(scanned->raw_inner, rules))
                return false;
            }
            if constexpr (Emit && !is_noop_v<Cb>) {
              if constexpr (
                std::invocable<const Cb&, std::string_view>
                || (!std::same_as<std::remove_cvref_t<Ctx>, no_context> && std::invocable<const Cb&, Ctx&, std::string_view>)
                || std::invocable<const Cb&>
                || (!std::same_as<std::remove_cvref_t<Ctx>, no_context> && std::invocable<const Cb&, Ctx&>)
              ) {
                invoke_cb(cb, ctx, scanned->raw_inner);
              } else {
                invoke_cb(cb, ctx, std::string{scanned->raw_inner});
              }
            }
          } else {
            std::string unescaped = unescape_valid_inner(scanned->raw_inner);
            if constexpr (k_rules_need_unescaped) {
              if (!check_all_value_rules(std::string_view{unescaped}, rules))
                return false;
            }
            if constexpr (Emit && !is_noop_v<Cb>) {
              if constexpr (
                std::invocable<const Cb&, std::string&&>
                || (!std::same_as<std::remove_cvref_t<Ctx>, no_context> && std::invocable<const Cb&, Ctx&, std::string&&>)
              ) {
                invoke_cb(cb, ctx, std::move(unescaped));
              } else {
                invoke_cb(cb, ctx, std::string_view{unescaped});
              }
            }
          }
        }
        return true;
      }
    };

    template <typename Cb>
    struct any_schema : schema_base {
      Cb cb;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        const auto slice = skip_value(c);
        if (!slice)
          return false;
        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, *slice);
        return true;
      }
    };

    struct never_schema : schema_base {
      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor&, Ctx&) const {
        return false;
      }
    };

    // --- const_ and enum_ schemas ---

    template <typename T>
    concept primitive_nttp =
      std::same_as<T, std::nullptr_t>
      || std::same_as<T, bool>
      || (std::integral<T> && !std::same_as<T, bool>)
      || std::floating_point<T>;

    // Structural literal wrapper for mixed-type enums such as sj::enum_<"auto", 0, nullptr>().
    struct lit_val {
      enum class kind_t : std::uint8_t {
        null_k,
        bool_k,
        sint_k,
        uint_k,
        float_k,
        str_k,
      };

      kind_t kind{kind_t::null_k};
      bool b{};
      std::int64_t si{};
      std::uint64_t ui{};
      double fp{};
      std::array<char, 64> str{};
      std::size_t str_len{};

      // NOLINTBEGIN(google-explicit-constructor)
      constexpr lit_val(std::nullptr_t) noexcept
          : kind(kind_t::null_k) {}

      constexpr lit_val(bool v) noexcept
          : kind(kind_t::bool_k)
          , b(v) {}

      template <std::signed_integral I>
      constexpr lit_val(I v) noexcept
          : kind(kind_t::sint_k)
          , si(static_cast<std::int64_t>(v)) {}

      template <std::unsigned_integral U>
        requires(!std::same_as<U, bool>)
      constexpr lit_val(U v) noexcept
          : kind(kind_t::uint_k)
          , ui(static_cast<std::uint64_t>(v)) {}

      template <std::floating_point F>
      constexpr lit_val(F v) noexcept
          : kind(kind_t::float_k)
          , fp(static_cast<double>(v)) {}

      template <std::size_t N>
      consteval lit_val(const char (&s)[N])
          : kind(kind_t::str_k)
          , str_len(N - 1) {
        if (N - 1 > str.size())
          throw "mixed enum string literal exceeds 64 bytes";
        for (std::size_t i = 0; i < N - 1; ++i)
          str[i] = s[i];
      }

      // NOLINTEND(google-explicit-constructor)

      [[nodiscard]] constexpr std::string_view view() const noexcept { return {str.data(), str_len}; }
    };

    template <auto V>
    [[nodiscard]] constexpr bool match_primitive_const(cursor& c) noexcept {
      using T = decltype(V);
      if constexpr (std::same_as<T, std::nullptr_t>) {
        return parse_null_token(c);
      } else if constexpr (std::same_as<T, bool>) {
        return parse_bool_token(c) == V;
      } else {
        const auto tok = scan_number(c);
        if (!tok)
          return false;
        if constexpr (std::integral<T>) {
          return convert_integer<T>(*tok) == V;
        } else {
          const auto fv = convert_float<T>(*tok);
          return fv && fp_equal(*fv, V);
        }
      }
    }

    template <auto V, typename Cb>
    struct primitive_const_schema : schema_base {
      Cb cb;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        if (!match_primitive_const<V>(c))
          return false;
        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, V);
        return true;
      }
    };

    template <typename Cb, fixed_string... Strs>
    struct string_enum_schema : schema_base {
      static constexpr std::size_t k_total_chars = (std::size_t{0} + ... + Strs.size());
      static constexpr std::size_t k_max_nodes = k_total_chars + 1;
      static constexpr std::size_t k_max_edges = k_total_chars == 0 ? 1 : k_total_chars;

      static consteval auto build_enum_trie() {
        std::array<trie_entry, sizeof...(Strs)> entries{};
        std::int16_t idx = 0;
        ((entries[static_cast<std::size_t>(idx)] = trie_entry{.key = Strs.view(), .id = idx}, ++idx), ...);
        return make_byte_trie<k_max_nodes, k_max_edges>(entries);
      }

      static constexpr auto k_trie = build_enum_trie();
      static constexpr std::array<std::string_view, sizeof...(Strs)> k_values{Strs.view()...};

      Cb cb;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        c.skip_ws();
        const auto scanned = scan_string_at(c, noop_byte_sink{});
        if (!scanned)
          return false;

        const std::int16_t id = match_trie(k_trie, *scanned);
        if (id < 0)
          return false;

        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, k_values[static_cast<std::size_t>(id)]);
        return true;
      }
    };

    template <typename Cb, auto First, auto... Rest>
    struct primitive_enum_schema : schema_base {
      static constexpr bool k_homogeneous = (std::same_as<decltype(First), decltype(Rest)> && ...);
      Cb cb;

      template <bool Emit, typename Ctx, auto Candidate>
      [[nodiscard]] constexpr bool try_one(cursor& c, Ctx& ctx) const {
        cursor sub = c;
        if (!match_primitive_const<Candidate>(sub))
          return false;
        c = sub;
        if constexpr (Emit && !is_noop_v<Cb>) {
          if constexpr (k_homogeneous)
            invoke_cb(cb, ctx, Candidate);
          else
            invoke_cb(cb, ctx);
        }
        return true;
      }

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        return try_one<Emit, Ctx, First>(c, ctx) || (try_one<Emit, Ctx, Rest>(c, ctx) || ...);
      }
    };

    template <lit_val V>
    [[nodiscard]] constexpr bool match_lit_val(cursor& c) {
      if constexpr (V.kind == lit_val::kind_t::null_k) {
        return match_primitive_const<nullptr>(c);
      } else if constexpr (V.kind == lit_val::kind_t::bool_k) {
        return match_primitive_const<V.b>(c);
      } else if constexpr (V.kind == lit_val::kind_t::sint_k) {
        return match_primitive_const<V.si>(c);
      } else if constexpr (V.kind == lit_val::kind_t::uint_k) {
        return match_primitive_const<V.ui>(c);
      } else if constexpr (V.kind == lit_val::kind_t::float_k) {
        return match_primitive_const<V.fp>(c);
      } else {
        c.skip_ws();
        constexpr std::string_view target = V.view();
        std::size_t idx = 0;
        bool ok = true;
        const auto scanned = scan_string_at(c, [&](std::uint8_t b) noexcept {
          if (idx >= target.size() || static_cast<std::uint8_t>(target[idx]) != b)
            ok = false;
          ++idx;
        });
        return scanned && ok && idx == target.size();
      }
    }

    template <typename Cb, lit_val... Vals>
    struct mixed_enum_schema : schema_base {
      Cb cb;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        c.skip_ws();
        const std::size_t start = c.pos;

        const auto try_one = [&]<lit_val Cand>() {
          cursor sub = c;
          if (!match_lit_val<Cand>(sub))
            return false;
          c = sub;
          return true;
        };
        if (!(try_one.template operator()<Vals>() || ...))
          return false;

        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, c.input.substr(start, c.pos - start));
        return true;
      }
    };

    // --- Logical combinators ---

    template <typename... Schemas>
    struct all_of_schema : schema_base {
      std::tuple<Schemas...> schemas;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        if constexpr (sizeof...(Schemas) == 0) {
          return skip_value(c).has_value();
        } else {
          c.skip_ws();
          const std::size_t start = c.pos;
          // Rewind so every branch parses the same value.
          const auto one = [&](const auto& branch) {
            c.pos = start;
            return branch.template run<Emit>(c, ctx);
          };
          return std::apply([&](const auto&... branch) { return (one(branch) && ...); }, schemas);
        }
      }
    };

    template <typename NullCb, typename Sub>
    struct nullable_schema : schema_base {
      null_schema<NullCb> null_s;
      Sub sub;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        // Only null starts with 'n', so no need to backtrack.
        if (peek_value_kind(c) == value_kind::null_v)
          return null_s.template run<Emit>(c, ctx);
        return sub.template run<Emit>(c, ctx);
      }
    };

    template <typename Sub>
    struct not_schema : schema_base {
      Sub sub;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        cursor test = c;
        if (sub.template run<false>(test, ctx))
          return false;
        return skip_value(c).has_value();
      }
    };

    template <typename IfSchema, typename ThenSchema, typename ElseSchema>
    struct if_then_else_schema : schema_base {
      IfSchema cond_s;
      ThenSchema then_s;
      ElseSchema else_s;

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        // Check the condition without running its callbacks.
        cursor test = c;
        if (cond_s.template run<false>(test, ctx))
          return then_s.template run<Emit>(c, ctx);
        return else_s.template run<Emit>(c, ctx);
      }
    };

    // --- Array rules and schema ---

    struct min_items_rule : array_rule_tag {
      std::size_t min_count{};
    };

    struct max_items_rule : array_rule_tag {
      std::size_t max_count{};
    };

    struct unique_items_rule : array_rule_tag {
      [[nodiscard]] constexpr unique_items_rule operator()() const noexcept { return {}; }
    };

    template <typename Sub>
    struct contains_rule : array_rule_tag {
      Sub sub;
      std::size_t min_count{1};
      std::size_t max_count{std::numeric_limits<std::size_t>::max()};
    };

    template <typename... Prefixes>
    struct prefix_items_rule : array_rule_tag {
      std::tuple<Prefixes...> prefixes;
    };

    template <typename T>
    struct is_prefix_items_rule : std::false_type {};

    template <typename... Ps>
    struct is_prefix_items_rule<prefix_items_rule<Ps...>> : std::true_type {};

    template <typename T>
    struct is_contains_rule : std::false_type {};

    template <typename Sub>
    struct is_contains_rule<contains_rule<Sub>> : std::true_type {};

    template <typename ItemSchema, typename Cb, typename... Rules>
    struct array_schema : schema_base {
      static constexpr bool k_has_unique = (false || ... || std::same_as<Rules, unique_items_rule>);
      static constexpr std::size_t k_contains_count = (std::size_t{0} + ... + (is_contains_rule<Rules>::value ? 1 : 0));

      ItemSchema item;
      std::tuple<Rules...> rules;
      Cb cb;

      // Returns nullopt if elem_index isn't covered by prefix_items.
      template <bool Emit, typename Ctx, std::size_t... Is>
      [[nodiscard]] constexpr std::optional<bool> try_run_prefix(
        std::size_t elem_index,
        cursor& c,
        Ctx& ctx,
        std::index_sequence<Is...>
      ) const {
        std::optional<bool> res;

        const auto check_rule = [&]<std::size_t RIdx>() {
          using R = std::tuple_element_t<RIdx, std::tuple<Rules...>>;
          if constexpr (is_prefix_items_rule<R>::value) {
            const auto& pr = std::get<RIdx>(rules);
            constexpr std::size_t plen = std::tuple_size_v<decltype(pr.prefixes)>;
            if (!res && elem_index < plen) {
              [&]<std::size_t... PIs>(std::index_sequence<PIs...>) {
                const auto run_item = [&]<std::size_t PI>() -> bool {
                  if (elem_index != PI)
                    return false;
                  res = std::get<PI>(pr.prefixes).template run<Emit>(c, ctx);
                  return true;
                };
                [[maybe_unused]] const bool hit = (run_item.template operator()<PIs>() || ...);
              }(std::make_index_sequence<plen>{});
            }
          }
        };

        (check_rule.template operator()<Is>(), ...);
        return res;
      }

      template <typename Ctx, std::size_t... Is>
      constexpr void update_contains(
        const cursor& base_c,
        std::size_t elem_start,
        Ctx& ctx,
        std::array<std::size_t, k_contains_count == 0 ? 1 : k_contains_count>& hits,
        std::index_sequence<Is...>
      ) const {
        std::size_t slot = 0;
        const auto one = [&]<std::size_t RIdx>() {
          using R = std::tuple_element_t<RIdx, std::tuple<Rules...>>;
          if constexpr (is_contains_rule<R>::value) {
            cursor sub = base_c;
            sub.pos = elem_start;
            if (std::get<RIdx>(rules).sub.template run<false>(sub, ctx))
              ++hits[slot];
            ++slot;
          }
        };
        (one.template operator()<Is>(), ...);
      }

      template <std::size_t... Is>
      [[nodiscard]] constexpr bool check_post_rules(
        std::size_t count,
        const std::array<std::size_t, k_contains_count == 0 ? 1 : k_contains_count>& hits,
        std::index_sequence<Is...>
      ) const noexcept {
        std::size_t slot = 0;
        const auto one = [&]<std::size_t RIdx>() noexcept -> bool {
          using R = std::tuple_element_t<RIdx, std::tuple<Rules...>>;
          const auto& r = std::get<RIdx>(rules);
          if constexpr (std::same_as<R, min_items_rule>) {
            return count >= r.min_count;
          } else if constexpr (std::same_as<R, max_items_rule>) {
            return count <= r.max_count;
          } else if constexpr (is_contains_rule<R>::value) {
            const std::size_t h = hits[slot++];
            return h >= r.min_count && h <= r.max_count;
          } else {
            return true;
          }
        };
        return (one.template operator()<Is>() && ...);
      }

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        if (peek_value_kind(c) != value_kind::array_v)
          return false;

        depth_guard dg{c};
        if (!dg.ok())
          return false;

        ++c.pos;
        c.skip_ws();
        if (c.pos >= c.input.size())
          return false;

        std::size_t count = 0;
        std::array<std::size_t, k_contains_count == 0 ? 1 : k_contains_count> contains_hits{};
        [[maybe_unused]] std::vector<std::string_view> seen_slices;

        if (c.input[c.pos] == ']') {
          ++c.pos;
        } else {
          while (true) {
            c.skip_ws();
            const std::size_t elem_start = c.pos;

            const auto prefixed = try_run_prefix<Emit>(count, c, ctx, std::index_sequence_for<Rules...>{});
            if (!(prefixed ? *prefixed : item.template run<Emit>(c, ctx)))
              return false;
            const std::size_t elem_end = c.pos;

            if constexpr (k_contains_count > 0)
              update_contains(c, elem_start, ctx, contains_hits, std::index_sequence_for<Rules...>{});

            if constexpr (k_has_unique) {
              const std::string_view slice = c.input.substr(elem_start, elem_end - elem_start);
              for (const auto prev : seen_slices) {
                if (json_equal(prev, slice))
                  return false;
              }
              seen_slices.push_back(slice);
            }

            ++count;
            c.skip_ws();
            if (c.pos >= c.input.size())
              return false;
            if (c.input[c.pos] == ',') {
              ++c.pos;
              continue;
            }
            if (c.input[c.pos] == ']') {
              ++c.pos;
              break;
            }
            return false;
          }
        }

        if (!check_post_rules(count, contains_hits, std::index_sequence_for<Rules...>{}))
          return false;

        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, count);
        return true;
      }
    };

    // --- Object rules and schema ---

    template <fixed_string Name, bool Required, typename Sub>
    struct member_rule : object_rule_tag {
      static constexpr auto k_name = Name;
      static constexpr bool k_required = Required;
      Sub sub;

      [[nodiscard]] constexpr member_rule<Name, false, Sub> optional() const { return {{}, sub}; }
    };

    template <fixed_string Pat, typename Sub>
    struct pattern_member_rule : object_rule_tag {
      static constexpr auto k_pattern = Pat;
      Sub sub;
    };

    template <typename Sub, typename KeyCb>
    struct additional_properties_rule : object_rule_tag {
      Sub sub;
      KeyCb key_cb;
    };

    struct disallow_additional_rule : object_rule_tag {
      [[nodiscard]] constexpr disallow_additional_rule operator()() const noexcept { return {}; }
    };

    template <typename Sub>
    struct property_names_rule : object_rule_tag {
      Sub sub;
    };

    struct min_properties_rule : object_rule_tag {
      std::size_t min_count{};
    };

    struct max_properties_rule : object_rule_tag {
      std::size_t max_count{};
    };

    template <fixed_string Prop, fixed_string... Reqs>
    struct dependent_required_rule : object_rule_tag {};

    template <fixed_string Prop, typename Sub>
    struct dependent_schema_rule : object_rule_tag {
      static constexpr auto k_prop = Prop;
      Sub sub;
    };

    template <typename T>
    struct object_rule_traits {
      static constexpr std::size_t key_slots = 0;
      static constexpr std::size_t key_bytes = 0;
      static constexpr bool is_member = false;
      static constexpr bool is_pattern = false;
      static constexpr bool is_additional = false;
      static constexpr bool is_disallow_additional = false;
      static constexpr bool is_prop_names = false;
      static constexpr bool is_dep_req = false;
      static constexpr bool is_dep_schema = false;
    };

    template <fixed_string Name, bool Req, typename Sub>
    struct object_rule_traits<member_rule<Name, Req, Sub>> {
      static constexpr std::size_t key_slots = 1;
      static constexpr std::size_t key_bytes = Name.size();
      static constexpr bool is_member = true;
      static constexpr bool is_pattern = false;
      static constexpr bool is_additional = false;
      static constexpr bool is_disallow_additional = false;
      static constexpr bool is_prop_names = false;
      static constexpr bool is_dep_req = false;
      static constexpr bool is_dep_schema = false;
    };

    template <fixed_string Pat, typename Sub>
    struct object_rule_traits<pattern_member_rule<Pat, Sub>> {
      static constexpr std::size_t key_slots = 0;
      static constexpr std::size_t key_bytes = 0;
      static constexpr bool is_member = false;
      static constexpr bool is_pattern = true;
      static constexpr bool is_additional = false;
      static constexpr bool is_disallow_additional = false;
      static constexpr bool is_prop_names = false;
      static constexpr bool is_dep_req = false;
      static constexpr bool is_dep_schema = false;
    };

    template <typename Sub, typename KeyCb>
    struct object_rule_traits<additional_properties_rule<Sub, KeyCb>> {
      static constexpr std::size_t key_slots = 0;
      static constexpr std::size_t key_bytes = 0;
      static constexpr bool is_member = false;
      static constexpr bool is_pattern = false;
      static constexpr bool is_additional = true;
      static constexpr bool is_disallow_additional = false;
      static constexpr bool is_prop_names = false;
      static constexpr bool is_dep_req = false;
      static constexpr bool is_dep_schema = false;
    };

    template <>
    struct object_rule_traits<disallow_additional_rule> {
      static constexpr std::size_t key_slots = 0;
      static constexpr std::size_t key_bytes = 0;
      static constexpr bool is_member = false;
      static constexpr bool is_pattern = false;
      static constexpr bool is_additional = false;
      static constexpr bool is_disallow_additional = true;
      static constexpr bool is_prop_names = false;
      static constexpr bool is_dep_req = false;
      static constexpr bool is_dep_schema = false;
    };

    template <typename Sub>
    struct object_rule_traits<property_names_rule<Sub>> {
      static constexpr std::size_t key_slots = 0;
      static constexpr std::size_t key_bytes = 0;
      static constexpr bool is_member = false;
      static constexpr bool is_pattern = false;
      static constexpr bool is_additional = false;
      static constexpr bool is_disallow_additional = false;
      static constexpr bool is_prop_names = true;
      static constexpr bool is_dep_req = false;
      static constexpr bool is_dep_schema = false;
    };

    template <fixed_string Prop, fixed_string... Reqs>
    struct object_rule_traits<dependent_required_rule<Prop, Reqs...>> {
      static constexpr std::size_t key_slots = 1 + sizeof...(Reqs);
      static constexpr std::size_t key_bytes = Prop.size() + (std::size_t{0} + ... + Reqs.size());
      static constexpr bool is_member = false;
      static constexpr bool is_pattern = false;
      static constexpr bool is_additional = false;
      static constexpr bool is_disallow_additional = false;
      static constexpr bool is_prop_names = false;
      static constexpr bool is_dep_req = true;
      static constexpr bool is_dep_schema = false;
    };

    template <fixed_string Prop, typename Sub>
    struct object_rule_traits<dependent_schema_rule<Prop, Sub>> {
      static constexpr std::size_t key_slots = 1;
      static constexpr std::size_t key_bytes = Prop.size();
      static constexpr bool is_member = false;
      static constexpr bool is_pattern = false;
      static constexpr bool is_additional = false;
      static constexpr bool is_disallow_additional = false;
      static constexpr bool is_prop_names = false;
      static constexpr bool is_dep_req = false;
      static constexpr bool is_dep_schema = true;
    };

    template <typename Cb, typename... Rules>
    struct object_schema : schema_base {
      static constexpr std::size_t k_max_keys = (std::size_t{0} + ... + object_rule_traits<Rules>::key_slots);
      static constexpr std::size_t k_max_chars = (std::size_t{0} + ... + object_rule_traits<Rules>::key_bytes);
      static constexpr std::size_t k_key_cap = k_max_keys == 0 ? 1 : k_max_keys;
      static constexpr std::size_t k_trie_nodes = k_max_chars + 1;
      static constexpr std::size_t k_trie_edges = k_max_chars == 0 ? 1 : k_max_chars;

      static constexpr bool k_has_patterns = (false || ... || object_rule_traits<Rules>::is_pattern);
      static constexpr bool k_has_additional = (false || ... || object_rule_traits<Rules>::is_additional);
      static constexpr bool k_disallow_additional = (false || ... || object_rule_traits<Rules>::is_disallow_additional);
      static constexpr bool k_has_prop_names = (false || ... || object_rule_traits<Rules>::is_prop_names);
      static constexpr bool k_has_dep_req = (false || ... || object_rule_traits<Rules>::is_dep_req);
      static constexpr bool k_has_dep_schema = (false || ... || object_rule_traits<Rules>::is_dep_schema);

      struct dep_req_entry {
        std::int16_t trigger_key{-1};
        bit_set<k_key_cap> required_mask{};
      };

      struct compiled_meta {
        byte_trie<k_trie_nodes, k_trie_edges> trie{};
        std::array<std::int16_t, k_key_cap> key_to_member_rule{};
        bit_set<k_key_cap> required_mask{};
        std::array<dep_req_entry, sizeof...(Rules) == 0 ? 1 : sizeof...(Rules)> dep_reqs{};
        std::array<std::int16_t, sizeof...(Rules) == 0 ? 1 : sizeof...(Rules)> dep_schema_keys{};
      };

      static consteval compiled_meta build_meta() {
        compiled_meta m{};
        m.key_to_member_rule.fill(-1);
        m.dep_schema_keys.fill(-1);

        std::array<trie_entry, k_key_cap> entries{};
        std::size_t unique_count = 0;

        auto intern_key = [&](std::string_view name) -> std::int16_t {
          for (std::size_t i = 0; i < unique_count; ++i) {
            if (entries[i].key == name)
              return entries[i].id;
          }
          const auto id = static_cast<std::int16_t>(unique_count);
          entries[unique_count++] = trie_entry{.key = name, .id = id};
          return id;
        };

        auto register_rule = [&]<std::size_t RIdx>() {
          using R = std::tuple_element_t<RIdx, std::tuple<Rules...>>;
          if constexpr (object_rule_traits<R>::is_member) {
            const auto id = intern_key(R::k_name.view());
            if (m.key_to_member_rule[static_cast<std::size_t>(id)] != -1)
              throw "duplicate member name in sj::object";
            m.key_to_member_rule[static_cast<std::size_t>(id)] = static_cast<std::int16_t>(RIdx);
            if constexpr (R::k_required)
              m.required_mask.set(static_cast<std::size_t>(id));
          } else if constexpr (object_rule_traits<R>::is_dep_req) {
            [&]<fixed_string Prop, fixed_string... Reqs>(const dependent_required_rule<Prop, Reqs...>*) {
              dep_req_entry de{};
              de.trigger_key = intern_key(Prop.view());
              (de.required_mask.set(static_cast<std::size_t>(intern_key(Reqs.view()))), ...);
              m.dep_reqs[RIdx] = de;
            }(static_cast<const R*>(nullptr));
          } else if constexpr (object_rule_traits<R>::is_dep_schema) {
            m.dep_schema_keys[RIdx] = intern_key(R::k_prop.view());
          }
        };

        [&]<std::size_t... Is>(std::index_sequence<Is...>) {
          (register_rule.template operator()<Is>(), ...);
        }(std::make_index_sequence<sizeof...(Rules)>{});

        m.trie = make_byte_trie<k_trie_nodes, k_trie_edges>(entries, unique_count);
        return m;
      }

      static constexpr compiled_meta k_meta = build_meta();

      std::tuple<Rules...> rules;
      Cb cb;

      template <bool Emit, typename Ctx, std::size_t... Is>
      [[nodiscard]] constexpr bool dispatch_member(
        std::int16_t rule_idx,
        cursor& c,
        Ctx& ctx,
        std::index_sequence<Is...>
      ) const {
        bool res = true;
        const auto one = [&]<std::size_t I>() {
          if constexpr (object_rule_traits<std::tuple_element_t<I, std::tuple<Rules...>>>::is_member) {
            if (static_cast<std::int16_t>(I) == rule_idx)
              res = std::get<I>(rules).sub.template run<Emit>(c, ctx);
          }
        };
        (one.template operator()<Is>(), ...);
        return res;
      }

      template <bool Emit, typename Ctx, std::size_t... Is>
      [[nodiscard]] constexpr bool run_prop_names(
        const cursor& base_c,
        std::size_t key_start,
        Ctx& ctx,
        std::index_sequence<Is...>
      ) const {
        const auto one = [&]<std::size_t I>() -> bool {
          if constexpr (object_rule_traits<std::tuple_element_t<I, std::tuple<Rules...>>>::is_prop_names) {
            cursor kc = base_c;
            kc.pos = key_start;
            return std::get<I>(rules).sub.template run<Emit>(kc, ctx);
          } else {
            return true;
          }
        };
        return (one.template operator()<Is>() && ...);
      }

      // Run all pattern_member rules that match the key.
      template <bool Emit, typename Ctx, std::size_t... Is>
      [[nodiscard]] constexpr bool run_patterns(
        std::string_view unescaped_key,
        std::size_t val_start,
        cursor& c,
        Ctx& ctx,
        bool& matched,
        std::index_sequence<Is...>
      ) const {
        const auto one = [&]<std::size_t I>() -> bool {
          using R = std::tuple_element_t<I, std::tuple<Rules...>>;
          if constexpr (object_rule_traits<R>::is_pattern) {
            if (regex_match<R::k_pattern>(unescaped_key)) {
              matched = true;
              c.pos = val_start;
              return std::get<I>(rules).sub.template run<Emit>(c, ctx);
            }
          }
          return true;
        };
        return (one.template operator()<Is>() && ...);
      }

      template <bool Emit, typename Ctx, std::size_t... Is>
      [[nodiscard]] constexpr bool run_additional(
        std::string_view unescaped_key,
        std::size_t val_start,
        cursor& c,
        Ctx& ctx,
        std::index_sequence<Is...>
      ) const {
        const auto one = [&]<std::size_t I>() -> bool {
          using R = std::tuple_element_t<I, std::tuple<Rules...>>;
          if constexpr (object_rule_traits<R>::is_additional) {
            const auto& ar = std::get<I>(rules);
            if constexpr (Emit && !is_noop_v<decltype(ar.key_cb)>)
              invoke_cb(ar.key_cb, ctx, unescaped_key);
            c.pos = val_start;
            return ar.sub.template run<Emit>(c, ctx);
          } else {
            return true;
          }
        };
        return (one.template operator()<Is>() && ...);
      }

      template <std::size_t... Is>
      [[nodiscard]] constexpr bool check_prop_counts(
        std::size_t count,
        std::index_sequence<Is...>
      ) const noexcept {
        const auto one = [&]<std::size_t I>() noexcept -> bool {
          using R = std::tuple_element_t<I, std::tuple<Rules...>>;
          const auto& r = std::get<I>(rules);
          if constexpr (std::same_as<R, min_properties_rule>) {
            return count >= r.min_count;
          } else if constexpr (std::same_as<R, max_properties_rule>) {
            return count <= r.max_count;
          } else {
            return true;
          }
        };
        return (one.template operator()<Is>() && ...);
      }

      template <bool Emit, typename Ctx, std::size_t... Is>
      [[nodiscard]] constexpr bool run_dep_schemas(
        const bit_set<k_key_cap>& seen,
        std::size_t obj_start,
        const cursor& base_c,
        Ctx& ctx,
        std::index_sequence<Is...>
      ) const {
        const auto one = [&]<std::size_t I>() -> bool {
          using R = std::tuple_element_t<I, std::tuple<Rules...>>;
          if constexpr (object_rule_traits<R>::is_dep_schema) {
            const auto key_id = k_meta.dep_schema_keys[I];
            if (key_id >= 0 && seen.test(static_cast<std::size_t>(key_id))) {
              cursor dc = base_c;
              dc.pos = obj_start;
              --dc.depth; // re-entering this same object level
              return std::get<I>(rules).sub.template run<Emit>(dc, ctx);
            }
          }
          return true;
        };
        return (one.template operator()<Is>() && ...);
      }

      template <bool Emit, typename Ctx>
      [[nodiscard]] constexpr bool run(cursor& c, Ctx& ctx) const {
        if (peek_value_kind(c) != value_kind::object_v)
          return false;

        depth_guard dg{c};
        if (!dg.ok())
          return false;

        const std::size_t obj_start = c.pos++;
        c.skip_ws();
        if (c.pos >= c.input.size())
          return false;

        bit_set<k_key_cap> seen{};
        std::size_t prop_count = 0;

        if (c.input[c.pos] == '}') {
          ++c.pos;
        } else {
          while (true) {
            c.skip_ws();
            const std::size_t key_start = c.pos;
            const auto key_scan = scan_string_at(c, noop_byte_sink{});
            if (!key_scan)
              return false;

            if constexpr (k_has_prop_names) {
              if (!run_prop_names<Emit>(c, key_start, ctx, std::index_sequence_for<Rules...>{}))
                return false;
            }

            std::int16_t key_id = -1;
            if constexpr (k_max_keys > 0)
              key_id = match_trie(k_meta.trie, *key_scan);
            if (key_id >= 0) {
              if (seen.test(static_cast<std::size_t>(key_id)))
                return false;
              seen.set(static_cast<std::size_t>(key_id));
            }
            ++prop_count;

            c.skip_ws();
            if (c.pos >= c.input.size() || c.input[c.pos] != ':')
              return false;
            ++c.pos;
            c.skip_ws();
            const std::size_t val_start = c.pos;

            bool matched = false;
            if (key_id >= 0) {
              const std::int16_t member_rule_idx = k_meta.key_to_member_rule[static_cast<std::size_t>(key_id)];
              if (member_rule_idx >= 0) {
                if (!dispatch_member<Emit>(member_rule_idx, c, ctx, std::index_sequence_for<Rules...>{}))
                  return false;
                matched = true;
              }
            }

            [[maybe_unused]] std::string unescaped_key_buf;
            const auto get_unescaped_key = [&]() -> std::string_view {
              if (!key_scan->has_escapes)
                return key_scan->raw_inner;
              if (unescaped_key_buf.empty() && !key_scan->raw_inner.empty())
                unescaped_key_buf = unescape_valid_inner(key_scan->raw_inner);
              return unescaped_key_buf;
            };

            if constexpr (k_has_patterns) {
              if (!run_patterns<Emit>(get_unescaped_key(), val_start, c, ctx, matched, std::index_sequence_for<Rules...>{}))
                return false;
            }

            if (!matched) {
              if constexpr (k_disallow_additional) {
                return false;
              } else if constexpr (k_has_additional) {
                if (!run_additional<Emit>(get_unescaped_key(), val_start, c, ctx, std::index_sequence_for<Rules...>{}))
                  return false;
              } else {
                if (!skip_value(c))
                  return false;
              }
            }

            c.skip_ws();
            if (c.pos >= c.input.size())
              return false;
            if (c.input[c.pos] == ',') {
              ++c.pos;
              continue;
            }
            if (c.input[c.pos] == '}') {
              ++c.pos;
              break;
            }
            return false;
          }
        }

        if (!check_prop_counts(prop_count, std::index_sequence_for<Rules...>{}))
          return false;

        if constexpr (k_max_keys > 0) {
          if (!seen.contains_all(k_meta.required_mask))
            return false;
        }

        if constexpr (k_has_dep_req) {
          for (std::size_t i = 0; i < sizeof...(Rules); ++i) {
            const auto& dr = k_meta.dep_reqs[i];
            if (dr.trigger_key >= 0 && seen.test(static_cast<std::size_t>(dr.trigger_key))) {
              if (!seen.contains_all(dr.required_mask))
                return false;
            }
          }
        }

        if constexpr (k_has_dep_schema) {
          if (!run_dep_schemas<Emit>(seen, obj_start, c, ctx, std::index_sequence_for<Rules...>{}))
            return false;
        }

        if constexpr (Emit && !is_noop_v<Cb>)
          invoke_cb(cb, ctx, c.input.substr(obj_start, c.pos - obj_start));
        return true;
      }
    };
  } // namespace detail

  template <typename T>
  concept schema = detail::schema_type<T>;

  // --- Value binding helpers ---

  namespace detail {
    template <typename T>
    struct into_binder {
      T* target;

      template <typename V>
        requires std::assignable_from<T&, V>
      constexpr void operator()(V&& val) const {
        *target = std::forward<V>(val);
      }
    };

    template <typename T>
      requires(std::integral<T> || std::floating_point<T>)
    struct into_binder<T> {
      T* target;

      constexpr void operator()(T val) const noexcept { *target = val; }
    };

    template <typename MemberPtrT>
    struct member_ptr_traits;

    template <typename C, typename F>
    struct member_ptr_traits<F C::*> {
      using class_type = C;
      using field_type = F;
    };

    template <auto MemberPtr, typename F = typename member_ptr_traits<decltype(MemberPtr)>::field_type>
    struct member_binder {
      using C = typename member_ptr_traits<decltype(MemberPtr)>::class_type;

      template <typename V>
        requires std::assignable_from<F&, V>
      constexpr void operator()(C& obj, V&& val) const {
        obj.*MemberPtr = std::forward<V>(val);
      }
    };

    template <auto MemberPtr, typename F>
      requires(std::integral<F> || std::floating_point<F>)
    struct member_binder<MemberPtr, F> {
      using C = typename member_ptr_traits<decltype(MemberPtr)>::class_type;

      constexpr void operator()(C& obj, F val) const noexcept { obj.*MemberPtr = val; }
    };
  } // namespace detail

  template <typename T>
  [[nodiscard]] constexpr auto into(T& target) noexcept {
    return detail::into_binder<T>{&target};
  }

  template <auto MemberPtr>
  [[nodiscard]] constexpr auto bind() noexcept {
    return detail::member_binder<MemberPtr>{};
  }

  // --- Constraints and rules ---

  template <detail::callback_arg Pred>
  [[nodiscard]] constexpr auto satisfies(Pred&& pred) {
    return detail::satisfies_rule<std::decay_t<Pred>>{{}, std::forward<Pred>(pred)};
  }

  template <typename Bound>
    requires((std::integral<Bound> && !std::same_as<Bound, bool>) || std::floating_point<Bound>)
  [[nodiscard]] constexpr auto minimum(Bound bound) noexcept {
    return detail::minimum_rule<Bound>{{}, bound};
  }

  template <typename Bound>
    requires((std::integral<Bound> && !std::same_as<Bound, bool>) || std::floating_point<Bound>)
  [[nodiscard]] constexpr auto maximum(Bound bound) noexcept {
    return detail::maximum_rule<Bound>{{}, bound};
  }

  template <typename Bound>
    requires((std::integral<Bound> && !std::same_as<Bound, bool>) || std::floating_point<Bound>)
  [[nodiscard]] constexpr auto exclusive_minimum(Bound bound) noexcept {
    return detail::exclusive_minimum_rule<Bound>{{}, bound};
  }

  template <typename Bound>
    requires((std::integral<Bound> && !std::same_as<Bound, bool>) || std::floating_point<Bound>)
  [[nodiscard]] constexpr auto exclusive_maximum(Bound bound) noexcept {
    return detail::exclusive_maximum_rule<Bound>{{}, bound};
  }

  template <typename Divisor>
    requires((std::integral<Divisor> && !std::same_as<Divisor, bool>) || std::floating_point<Divisor>)
  [[nodiscard]] constexpr auto multiple_of(Divisor divisor) noexcept {
    return detail::multiple_of_rule<Divisor>{{}, divisor};
  }

  [[nodiscard]] constexpr auto min_length(std::size_t codepoints) noexcept {
    return detail::min_length_rule{{}, codepoints};
  }

  [[nodiscard]] constexpr auto max_length(std::size_t codepoints) noexcept {
    return detail::max_length_rule{{}, codepoints};
  }

  template <fixed_string Pat>
  [[nodiscard]] constexpr auto pattern() noexcept {
    (void)detail::k_compiled_regex<Pat>; // force compile-time regex validation even if unused
    return detail::pattern_rule<Pat>{};
  }

  [[nodiscard]] constexpr auto min_items(std::size_t count) noexcept {
    return detail::min_items_rule{{}, count};
  }

  [[nodiscard]] constexpr auto max_items(std::size_t count) noexcept {
    return detail::max_items_rule{{}, count};
  }

  inline constexpr detail::unique_items_rule unique_items{};

  template <schema Sub>
  [[nodiscard]] constexpr auto contains(
    Sub&& sub,
    std::size_t min_count = 1,
    std::size_t max_count = std::numeric_limits<std::size_t>::max()
  ) {
    return detail::contains_rule<std::decay_t<Sub>>{{}, std::forward<Sub>(sub), min_count, max_count};
  }

  template <schema... Prefixes>
  [[nodiscard]] constexpr auto prefix_items(Prefixes&&... prefixes) {
    return detail::prefix_items_rule<std::decay_t<Prefixes>...>{
      {},
      std::tuple<std::decay_t<Prefixes>...>{std::forward<Prefixes>(prefixes)...},
    };
  }

  template <fixed_string Name, schema Sub>
  [[nodiscard]] constexpr auto member(Sub&& sub) {
    return detail::member_rule<Name, true, std::decay_t<Sub>>{{}, std::forward<Sub>(sub)};
  }

  template <fixed_string Name, schema Sub>
  [[nodiscard]] constexpr auto optional_member(Sub&& sub) {
    return detail::member_rule<Name, false, std::decay_t<Sub>>{{}, std::forward<Sub>(sub)};
  }

  template <fixed_string Pat, schema Sub>
  [[nodiscard]] constexpr auto pattern_member(Sub&& sub) {
    (void)detail::k_compiled_regex<Pat>;
    return detail::pattern_member_rule<Pat, std::decay_t<Sub>>{{}, std::forward<Sub>(sub)};
  }

  template <schema Sub>
  [[nodiscard]] constexpr auto additional_properties(Sub&& sub) {
    return detail::additional_properties_rule<std::decay_t<Sub>, detail::noop_cb>{
      {},
      std::forward<Sub>(sub),
      detail::noop_cb{},
    };
  }

  template <schema Sub, detail::callback_arg KeyCb>
  [[nodiscard]] constexpr auto additional_properties(Sub&& sub, KeyCb&& on_key) {
    return detail::additional_properties_rule<std::decay_t<Sub>, std::decay_t<KeyCb>>{
      {},
      std::forward<Sub>(sub),
      std::forward<KeyCb>(on_key),
    };
  }

  inline constexpr detail::disallow_additional_rule no_additional_properties{};

  template <schema Sub>
  [[nodiscard]] constexpr auto property_names(Sub&& sub) {
    return detail::property_names_rule<std::decay_t<Sub>>{{}, std::forward<Sub>(sub)};
  }

  [[nodiscard]] constexpr auto min_properties(std::size_t count) noexcept {
    return detail::min_properties_rule{{}, count};
  }

  [[nodiscard]] constexpr auto max_properties(std::size_t count) noexcept {
    return detail::max_properties_rule{{}, count};
  }

  template <fixed_string Prop, fixed_string... Reqs>
  [[nodiscard]] constexpr auto dependent_required() noexcept {
    return detail::dependent_required_rule<Prop, Reqs...>{};
  }

  template <fixed_string Prop, schema Sub>
  [[nodiscard]] constexpr auto dependent_schema(Sub&& sub) {
    return detail::dependent_schema_rule<Prop, std::decay_t<Sub>>{{}, std::forward<Sub>(sub)};
  }

  // --- Schema builders ---

  [[nodiscard]] constexpr auto null() noexcept {
    return detail::null_schema<detail::noop_cb>{{}, detail::noop_cb{}};
  }

  template <detail::callback_arg Cb>
  [[nodiscard]] constexpr auto null(Cb&& cb) {
    return detail::null_schema<std::decay_t<Cb>>{{}, std::forward<Cb>(cb)};
  }

  template <typename... Args>
    requires(detail::check_rule_cb_pack<detail::is_bool_rule, Args...>())
  [[nodiscard]] constexpr auto boolean(Args&&... args) {
    auto [rules, cb] = detail::split_rules_and_cb<detail::is_bool_rule>(std::forward<Args>(args)...);
    return [&]<typename... Rs>(std::tuple<Rs...>&& r, auto&& c) {
      return detail::boolean_schema<std::decay_t<decltype(c)>, Rs...>{{}, std::move(r), std::move(c)};
    }(std::move(rules), std::move(cb));
  }

  template <std::integral Int, typename... Args>
    requires(!std::same_as<Int, bool> && detail::check_rule_cb_pack<detail::is_number_rule, Args...>())
  [[nodiscard]] constexpr auto integer(Args&&... args) {
    auto [rules, cb] = detail::split_rules_and_cb<detail::is_number_rule>(std::forward<Args>(args)...);
    return [&]<typename... Rs>(std::tuple<Rs...>&& r, auto&& c) {
      return detail::integer_schema<Int, std::decay_t<decltype(c)>, Rs...>{{}, std::move(r), std::move(c)};
    }(std::move(rules), std::move(cb));
  }

  template <typename... Args>
    requires(detail::check_rule_cb_pack<detail::is_number_rule, Args...>())
  [[nodiscard]] constexpr auto integer(Args&&... args) {
    auto [rules, cb] = detail::split_rules_and_cb<detail::is_number_rule>(std::forward<Args>(args)...);
    using Cb = std::decay_t<decltype(cb)>;
    using Int = detail::deduce_int_t<Cb>;
    return [&]<typename... Rs>(std::tuple<Rs...>&& r, auto&& c) {
      return detail::integer_schema<Int, Cb, Rs...>{{}, std::move(r), std::move(c)};
    }(std::move(rules), std::move(cb));
  }

  template <std::floating_point Float, typename... Args>
    requires(detail::check_rule_cb_pack<detail::is_number_rule, Args...>())
  [[nodiscard]] constexpr auto number(Args&&... args) {
    auto [rules, cb] = detail::split_rules_and_cb<detail::is_number_rule>(std::forward<Args>(args)...);
    return [&]<typename... Rs>(std::tuple<Rs...>&& r, auto&& c) {
      return detail::number_schema<Float, std::decay_t<decltype(c)>, Rs...>{{}, std::move(r), std::move(c)};
    }(std::move(rules), std::move(cb));
  }

  template <typename... Args>
    requires(detail::check_rule_cb_pack<detail::is_number_rule, Args...>())
  [[nodiscard]] constexpr auto number(Args&&... args) {
    auto [rules, cb] = detail::split_rules_and_cb<detail::is_number_rule>(std::forward<Args>(args)...);
    using Cb = std::decay_t<decltype(cb)>;
    using Float = detail::deduce_float_t<Cb>;
    return [&]<typename... Rs>(std::tuple<Rs...>&& r, auto&& c) {
      return detail::number_schema<Float, Cb, Rs...>{{}, std::move(r), std::move(c)};
    }(std::move(rules), std::move(cb));
  }

  template <typename... Args>
    requires(detail::check_rule_cb_pack<detail::is_string_rule, Args...>())
  [[nodiscard]] constexpr auto string(Args&&... args) {
    auto [rules, cb] = detail::split_rules_and_cb<detail::is_string_rule>(std::forward<Args>(args)...);
    return [&]<typename... Rs>(std::tuple<Rs...>&& r, auto&& c) {
      return detail::string_schema<std::decay_t<decltype(c)>, Rs...>{{}, std::move(r), std::move(c)};
    }(std::move(rules), std::move(cb));
  }

  [[nodiscard]] constexpr auto any() noexcept {
    return detail::any_schema<detail::noop_cb>{{}, detail::noop_cb{}};
  }

  template <detail::callback_arg Cb>
  [[nodiscard]] constexpr auto any(Cb&& cb) {
    return detail::any_schema<std::decay_t<Cb>>{{}, std::forward<Cb>(cb)};
  }

  [[nodiscard]] constexpr auto never() noexcept {
    return detail::never_schema{};
  }

  template <fixed_string S>
  [[nodiscard]] constexpr auto const_() noexcept {
    return detail::string_enum_schema<detail::noop_cb, S>{{}, detail::noop_cb{}};
  }

  template <fixed_string S, detail::callback_arg Cb>
  [[nodiscard]] constexpr auto const_(Cb&& cb) {
    return detail::string_enum_schema<std::decay_t<Cb>, S>{{}, std::forward<Cb>(cb)};
  }

  template <auto V>
    requires detail::primitive_nttp<decltype(V)>
  [[nodiscard]] constexpr auto const_() noexcept {
    return detail::primitive_const_schema<V, detail::noop_cb>{{}, detail::noop_cb{}};
  }

  template <auto V, detail::callback_arg Cb>
    requires detail::primitive_nttp<decltype(V)>
  [[nodiscard]] constexpr auto const_(Cb&& cb) {
    return detail::primitive_const_schema<V, std::decay_t<Cb>>{{}, std::forward<Cb>(cb)};
  }

  template <fixed_string First, fixed_string... Rest>
  [[nodiscard]] constexpr auto enum_() noexcept {
    return detail::string_enum_schema<detail::noop_cb, First, Rest...>{{}, detail::noop_cb{}};
  }

  template <fixed_string First, fixed_string... Rest, detail::callback_arg Cb>
  [[nodiscard]] constexpr auto enum_(Cb&& cb) {
    return detail::string_enum_schema<std::decay_t<Cb>, First, Rest...>{{}, std::forward<Cb>(cb)};
  }

  template <auto First, auto... Rest>
    requires(detail::primitive_nttp<decltype(First)> && (detail::primitive_nttp<decltype(Rest)> && ...))
  [[nodiscard]] constexpr auto enum_() noexcept {
    return detail::primitive_enum_schema<detail::noop_cb, First, Rest...>{{}, detail::noop_cb{}};
  }

  template <auto First, auto... Rest, detail::callback_arg Cb>
    requires(detail::primitive_nttp<decltype(First)> && (detail::primitive_nttp<decltype(Rest)> && ...))
  [[nodiscard]] constexpr auto enum_(Cb&& cb) {
    return detail::primitive_enum_schema<std::decay_t<Cb>, First, Rest...>{{}, std::forward<Cb>(cb)};
  }

  template <detail::lit_val First, detail::lit_val... Rest>
    requires(
      !((First.kind == detail::lit_val::kind_t::str_k) && ((Rest.kind == detail::lit_val::kind_t::str_k) && ...))
      && !((First.kind != detail::lit_val::kind_t::str_k) && ((Rest.kind != detail::lit_val::kind_t::str_k) && ...))
    )
  [[nodiscard]] constexpr auto enum_() noexcept {
    return detail::mixed_enum_schema<detail::noop_cb, First, Rest...>{{}, detail::noop_cb{}};
  }

  template <detail::lit_val First, detail::lit_val... Rest, detail::callback_arg Cb>
    requires(
      !((First.kind == detail::lit_val::kind_t::str_k) && ((Rest.kind == detail::lit_val::kind_t::str_k) && ...))
      && !((First.kind != detail::lit_val::kind_t::str_k) && ((Rest.kind != detail::lit_val::kind_t::str_k) && ...))
    )
  [[nodiscard]] constexpr auto enum_(Cb&& cb) {
    return detail::mixed_enum_schema<std::decay_t<Cb>, First, Rest...>{{}, std::forward<Cb>(cb)};
  }

  template <schema... Schemas>
  [[nodiscard]] constexpr auto all_of(Schemas&&... schemas) {
    return detail::all_of_schema<std::decay_t<Schemas>...>{
      {},
      std::tuple<std::decay_t<Schemas>...>{std::forward<Schemas>(schemas)...},
    };
  }

  template <schema Sub>
  [[nodiscard]] constexpr auto not_(Sub&& sub) {
    return detail::not_schema<std::decay_t<Sub>>{{}, std::forward<Sub>(sub)};
  }

  template <schema Sub>
  [[nodiscard]] constexpr auto nullable(Sub&& sub) {
    return detail::nullable_schema<detail::noop_cb, std::decay_t<Sub>>{{}, null(), std::forward<Sub>(sub)};
  }

  template <schema Sub, detail::callback_arg NullCb>
  [[nodiscard]] constexpr auto nullable(Sub&& sub, NullCb&& on_null) {
    return detail::nullable_schema<std::decay_t<NullCb>, std::decay_t<Sub>>{
      {},
      null(std::forward<NullCb>(on_null)),
      std::forward<Sub>(sub),
    };
  }

  template <schema IfS, schema ThenS>
  [[nodiscard]] constexpr auto if_then_else(IfS&& cond_s, ThenS&& then_s) {
    return detail::if_then_else_schema<std::decay_t<IfS>, std::decay_t<ThenS>, decltype(any())>{
      {},
      std::forward<IfS>(cond_s),
      std::forward<ThenS>(then_s),
      any(),
    };
  }

  template <schema IfS, schema ThenS, schema ElseS>
  [[nodiscard]] constexpr auto if_then_else(IfS&& cond_s, ThenS&& then_s, ElseS&& else_s) {
    return detail::if_then_else_schema<std::decay_t<IfS>, std::decay_t<ThenS>, std::decay_t<ElseS>>{
      {},
      std::forward<IfS>(cond_s),
      std::forward<ThenS>(then_s),
      std::forward<ElseS>(else_s),
    };
  }

  template <schema ItemSchema, typename... Args>
    requires(detail::check_rule_cb_pack<detail::is_array_rule, Args...>())
  [[nodiscard]] constexpr auto array(ItemSchema&& item, Args&&... args) {
    auto [rules, cb] = detail::split_rules_and_cb<detail::is_array_rule>(std::forward<Args>(args)...);
    return [&]<typename... Rs>(std::tuple<Rs...>&& r, auto&& c) {
      return detail::array_schema<std::decay_t<ItemSchema>, std::decay_t<decltype(c)>, Rs...>{
        {},
        std::forward<ItemSchema>(item),
        std::move(r),
        std::move(c),
      };
    }(std::move(rules), std::move(cb));
  }

  template <typename... Args>
    requires(detail::check_rule_cb_pack<detail::is_array_rule, Args...>())
  [[nodiscard]] constexpr auto array(Args&&... args) {
    return array(any(), std::forward<Args>(args)...);
  }

  template <schema... Items>
  [[nodiscard]] constexpr auto tuple(Items&&... items) {
    constexpr std::size_t n = sizeof...(Items);
    return array(never(), prefix_items(std::forward<Items>(items)...), min_items(n), max_items(n));
  }

  template <typename... Args>
    requires(detail::check_rule_cb_pack<detail::is_object_rule, Args...>())
  [[nodiscard]] constexpr auto object(Args&&... args) {
    auto [rules, cb] = detail::split_rules_and_cb<detail::is_object_rule>(std::forward<Args>(args)...);
    return [&]<typename... Rs>(std::tuple<Rs...>&& r, auto&& c) {
      return detail::object_schema<std::decay_t<decltype(c)>, Rs...>{{}, std::move(r), std::move(c)};
    }(std::move(rules), std::move(cb));
  }

  template <typename... Args>
    requires(detail::check_rule_cb_pack<detail::is_object_rule, Args...>())
  [[nodiscard]] constexpr auto strict_object(Args&&... args) {
    auto [rules, cb] = detail::split_rules_and_cb<detail::is_object_rule>(std::forward<Args>(args)...);
    return [&]<typename... Rs>(std::tuple<Rs...>&& r, auto&& c) {
      return detail::object_schema<std::decay_t<decltype(c)>, Rs..., detail::disallow_additional_rule>{
        {},
        std::tuple_cat(std::move(r), std::tuple<detail::disallow_additional_rule>{{}}),
        std::move(c),
      };
    }(std::move(rules), std::move(cb));
  }

  template <schema ValSchema>
  [[nodiscard]] constexpr auto map(ValSchema&& val_schema) {
    return object(additional_properties(std::forward<ValSchema>(val_schema)));
  }

  template <schema ValSchema, detail::callback_arg KeyCb>
  [[nodiscard]] constexpr auto map(ValSchema&& val_schema, KeyCb&& on_key) {
    return object(additional_properties(std::forward<ValSchema>(val_schema), std::forward<KeyCb>(on_key)));
  }

  // --- Entry points ---

  template <schema Shape, typename Ctx>
    requires(!std::same_as<std::remove_cvref_t<Ctx>, parse_options>)
  [[nodiscard]] constexpr bool parse(
    std::string_view json_text,
    const Shape& shape,
    Ctx& ctx,
    parse_options options = {}
  ) {
    detail::cursor c{
      .input = json_text,
      .pos = 0,
      .depth = 0,
      .max_depth = options.max_depth,
    };
    if (!shape.template run<true>(c, ctx))
      return false;
    c.skip_ws();
    return c.pos == json_text.size();
  }

  template <schema Shape>
  [[nodiscard]] constexpr bool parse(
    std::string_view json_text,
    const Shape& shape,
    parse_options options = {}
  ) {
    detail::no_context ctx{};
    return parse(json_text, shape, ctx, options);
  }
} // namespace sj
