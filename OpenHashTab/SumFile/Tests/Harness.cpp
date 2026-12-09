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
#include "Harness.h"

#include <cstdio>

using namespace test;

namespace {
  int s_checks;
  int s_failures;

  std::span<const uint8_t> AsBytes(std::string_view bytes) {
    return {reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()};
  }

  std::string ToUtf8(std::u16string_view utf16) {
    std::string utf8;
    for (size_t i = 0; i < utf16.size(); ++i) {
      uint32_t c = utf16[i];
      if (c >= 0xD800 && c < 0xDC00 && i + 1 < utf16.size())
        c = 0x10000 + ((c - 0xD800) << 10) + (utf16[++i] - 0xDC00);
      if (c < 0x80) {
        utf8 += static_cast<char>(c);
      } else if (c < 0x800) {
        utf8 += static_cast<char>(0xC0 | c >> 6);
        utf8 += static_cast<char>(0x80 | (c & 0x3F));
      } else if (c < 0x10000) {
        utf8 += static_cast<char>(0xE0 | c >> 12);
        utf8 += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        utf8 += static_cast<char>(0x80 | (c & 0x3F));
      } else {
        utf8 += static_cast<char>(0xF0 | c >> 18);
        utf8 += static_cast<char>(0x80 | (c >> 12 & 0x3F));
        utf8 += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        utf8 += static_cast<char>(0x80 | (c & 0x3F));
      }
    }
    return utf8;
  }

  std::string ReplaceAll(std::string_view text, std::string_view from, std::string_view to) {
    std::string out;
    for (size_t i = 0; i < text.size();) {
      if (text.substr(i, from.size()) == from) {
        out += to;
        i += from.size();
      } else {
        out += text[i++];
      }
    }
    return out;
  }

  std::string Describe(const Parsed& parsed) {
    std::string text = "status " + std::to_string(static_cast<int>(parsed.result.status))
                       + ", format " + std::to_string(static_cast<int>(parsed.result.format)) + "\n";
    for (const auto& sum : parsed.sums)
      text += "      [" + sum.name + "] " + std::to_string(static_cast<int>(sum.algorithm)) + " " + sum.digest + "\n";
    return text;
  }

  void Fail(const char* what, const char* variant, const std::string& why) {
    ++s_failures;
    std::printf("FAILED %s (%s)\n%s\n", what, variant, why.c_str());
    std::fflush(stdout);
  }

  void AcceptVariant(const char* what, const char* variant, std::string_view bytes, Format format, const std::vector<Sum>& sums, const Options& options) {
    ++s_checks;
    const auto parsed = Parse(bytes, options);
    const auto good = parsed.result.status == sumfile::Status::Ok && parsed.result.format == format
                      && parsed.result.entries == sums.size() && parsed.sums == sums;
    if (!good) {
      Parsed wanted;
      wanted.result.status = sumfile::Status::Ok;
      wanted.result.format = format;
      wanted.sums = sums;
      Fail(what, variant, "    wanted " + Describe(wanted) + "    got " + Describe(parsed));
    }

    // Skipping lines is only for input that is nothing without, so it makes no difference for input that is
    if (!options.lenient) {
      ++s_checks;
      const auto lenient = Parse(bytes, {.lenient = true, .limits = options.limits});
      if (lenient.result.format != parsed.result.format || lenient.sums != parsed.sums)
        Fail(what, variant, "    wanted " + Describe(parsed) + "    got, skipping lines, " + Describe(lenient));
    }
  }

  void RejectVariant(const char* what, const char* variant, std::string_view bytes, const Options& options) {
    ++s_checks;
    const auto parsed = Parse(bytes, options);
    if (parsed.result.status != sumfile::Status::NotRecognized || !parsed.sums.empty())
      Fail(what, variant, "    wanted nothing\n    got " + Describe(parsed));
  }

  // Calls fn with each of the ways the text can be written in a file
  template <typename Fn>
  void ForEachVariant(std::string_view text, Fn&& fn) {
    const std::string unix{text};
    fn("as it is", unix);
    fn("CR LF", ReplaceAll(unix, "\n", "\r\n"));
    fn("CR", ReplaceAll(unix, "\n", "\r"));
    if (unix.ends_with('\n'))
      fn("no line end at the end", unix.substr(0, unix.size() - 1));
    fn("UTF-8 with mark", "\xEF\xBB\xBF" + unix);
    fn("UTF-16LE with mark", ToUtf16(unix, false, true));
    fn("UTF-16BE with mark", ToUtf16(unix, true, true));
    fn("UTF-16LE", ToUtf16(unix, false, false));
    fn("UTF-16BE", ToUtf16(unix, true, false));
    fn("UTF-16LE with mark and CR LF", ToUtf16(ReplaceAll(unix, "\n", "\r\n"), false, true));
  }
} // namespace

std::string test::ToUtf16(std::string_view utf8, bool big_endian, bool mark) {
  std::string utf16;
  const auto put = [&](uint32_t unit) {
    const auto high = static_cast<char>(unit >> 8);
    const auto low = static_cast<char>(unit & 0xFF);
    utf16 += big_endian ? high : low;
    utf16 += big_endian ? low : high;
  };
  if (mark)
    put(0xFEFF);
  for (size_t i = 0; i < utf8.size();) {
    const auto lead = static_cast<uint8_t>(utf8[i]);
    const size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2
                                          : lead < 0xF0 ? 3
                                                        : 4;
    uint32_t c = length == 1 ? lead : lead & (0x7Fu >> length);
    for (size_t k = 1; k < length; ++k)
      c = c << 6 | (static_cast<uint8_t>(utf8[i + k]) & 0x3F);
    i += length;
    if (c >= 0x10000) {
      put(0xD800 + ((c - 0x10000) >> 10));
      put(0xDC00 + ((c - 0x10000) & 0x3FF));
    } else {
      put(c);
    }
  }
  return utf16;
}

Parsed test::Parse(std::string_view bytes, const Options& options) {
  Parsed parsed;
  parsed.result = sumfile::Parse(AsBytes(bytes), options, [&](const sumfile::Entry& entry) {
    static constexpr char k_hex[] = "0123456789abcdef";
    Sum sum;
    sum.name = entry.name.encoding == sumfile::Encoding::Bytes ? entry.name.Bytes() : ToUtf8(entry.name.Utf16());
    sum.algorithm = entry.algorithm;
    for (const auto byte : entry.digest.View()) {
      sum.digest += k_hex[byte >> 4];
      sum.digest += k_hex[byte & 0xF];
    }
    parsed.sums.push_back(std::move(sum));
  });
  return parsed;
}

void test::AcceptAll(const Options& options, const char* what, std::string_view text, Format format, const std::vector<Sum>& sums) {
  ForEachVariant(text, [&](const char* variant, const std::string& bytes) {
    AcceptVariant(what, variant, bytes, format, sums, options);
  });
}

void test::Reject(const char* what, std::string_view text, const Options& options) {
  ForEachVariant(text, [&](const char* variant, const std::string& bytes) {
    RejectVariant(what, variant, bytes, options);
  });
}

void test::AcceptAllBytes(const Options& options, const char* what, std::string_view bytes, Format format, const std::vector<Sum>& sums) {
  AcceptVariant(what, "bytes", bytes, format, sums, options);
}

void test::RejectBytes(const char* what, std::string_view bytes, const Options& options) {
  RejectVariant(what, "bytes", bytes, options);
}

void test::FindAll(const char* what, std::string_view text, const std::vector<std::string>& digests) {
  const auto find = [&](const char* variant, std::string_view bytes, sumfile::Encoding encoding) {
    static constexpr char k_hex[] = "0123456789abcdef";
    std::vector<std::string> found;
    sumfile::FindDigests(AsBytes(bytes), encoding, [&](const sumfile::Digest& digest) {
      auto& hex = found.emplace_back();
      for (const auto byte : digest.View()) {
        hex += k_hex[byte >> 4];
        hex += k_hex[byte & 0xF];
      }
    });

    ++s_checks;
    if (found == digests)
      return;
    std::string why = "    wanted\n";
    for (const auto& digest : digests)
      why += "      " + digest + "\n";
    why += "    got\n";
    for (const auto& digest : found)
      why += "      " + digest + "\n";
    Fail(what, variant, why);
  };
  find("as it is", text, sumfile::Encoding::Bytes);
  find("UTF-16LE", ToUtf16(text, false, false), sumfile::Encoding::Utf16LE);
  find("UTF-16BE", ToUtf16(text, true, false), sumfile::Encoding::Utf16BE);
}

void test::Check(const char* what, bool condition) {
  ++s_checks;
  if (!condition)
    Fail(what, "check", "    is not so");
}

int main() {
  TestSums();
  TestOthers();
  TestTables();
  TestLimits();
  TestTools();
  TestFind();
  std::printf("%d checks, %d failed\n", s_checks, s_failures);
  return s_failures ? 1 : 0;
}
