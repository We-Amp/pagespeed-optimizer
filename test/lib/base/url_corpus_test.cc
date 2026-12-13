// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Every row of the shared URL corpus (test/data/url/url-corpus-v2.tsv,
// tools/url-corpus/README.md) through lib/base/url_util.h: the worker must
// give the corpus's answer, which is a browser's, for every input. The
// corpus's checksum is checked first, so a hand edit to a row cannot make
// this test pass.
//
// A row with a base is ResolveUrl(base, input). A row without one is the
// input parsed on its own; url_util resolves and never parses alone, so the
// row is read through ResolveUrl under two bases that are opaque URLs of two
// schemes the corpus never uses (kOpaqueBaseA, kOpaqueBaseB). The URL
// Standard consults a base only for an input without a scheme of its own (and
// for one with the base's own scheme, which these are not), and an opaque
// base resolves no such input but a fragment-only or empty one, whose result
// is the base itself. So an input is a URL on its own exactly when both
// readings succeed with the same result, and that result is its
// serialization.
//
// A row of the long-host class is held to the corpus's long-host rule
// (tools/url-corpus/README.md, LongHostRuleHolds() below). url_util refuses
// a URL when either of two host spans is longer than kMaxHostBytes
// (lib/base/url_util.cc): the written span, the input's host span as its
// bound measures it before parsing (UrlHostSpanExceedsBoundForTest), and
// the href span, the host span of what the parser wrote. So its answer must
// be a refusal when the input's written span or the host span of ada's href
// is over the bound, and ada's answer otherwise.
//
// A row whose answer url_util is not meant to give is named in kOverrides,
// with the reason. Only a non-web-scheme row may have one: no http(s) row,
// and no long-host row either, whatever its special scheme (ws, wss, ftp and
// file long-host rows included). The test fails on any other, and prints the
// count.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "lib/base/url_util.h"
#include "sha256.hpp"

namespace pagespeed {
namespace {

// Bazel runs a test with the runfiles root as the working directory.
constexpr std::string_view kCorpusPath = "test/data/url/url-corpus-v2.tsv";
constexpr std::string_view kChecksumPath =
    "test/data/url/url-corpus-v2.tsv.sha256";
constexpr std::string_view kCorpusName = "url-corpus-v2.tsv";
constexpr std::string_view kHeader =
    "id\tbase\tinput\tvalid\thref\tclass\tsource";

// The class of the rows that are not http(s) (tools/url-corpus/README.md),
// but for long-host rows of another special scheme, which are long-host.
// Only these rows may have an override.
constexpr std::string_view kNonWebScheme = "non-web-scheme";

// The class of the rows the long-host rule decides.
constexpr std::string_view kLongHost = "long-host";

// The longest host span url_util accepts: kMaxHostBytes in
// lib/base/url_util.cc, which refuses a URL whose host span, as written or
// as serialized, is longer.
constexpr size_t kMaxHostSpan = 1024;

// The long-host rows of url-corpus-v2.tsv url_util must refuse, counted
// from the rows with the runner's own host span (HostSpan()), and of those,
// the rows refused for their written span alone (over the bound as written,
// within it as ada serializes it).
constexpr size_t kLongHostRefusals = 17;
constexpr size_t kLongHostWrittenOnlyRefusals = 4;

// Two opaque URLs (no host, a path that is not a list of segments) for
// reading an input on its own; see the file comment.
constexpr std::string_view kOpaqueBaseA = "x-url-corpus-a:base";
constexpr std::string_view kOpaqueBaseB = "x-url-corpus-b:base";

struct Override {
  std::string_view id;
  std::string_view reason;
};

// Rows whose answer url_util does not give on purpose. Empty: url_util gives
// the corpus's answer for every row.
constexpr std::array<Override, 0> kOverrides = {};

std::string ReadFile(std::string_view path) {
  std::ifstream in{std::string(path), std::ios::binary};
  std::ostringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

std::string Sha256Hex(std::string_view data) {
  static constexpr char kHex[] = "0123456789abcdef";
  const auto digest = cyclone::crypto::SHA256::hash(std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(data.data()), data.size()));
  std::string out;
  out.reserve(digest.size() * 2);
  for (const std::byte b : digest) {
    const auto value = static_cast<uint8_t>(b);
    out.push_back(kHex[value >> 4]);
    out.push_back(kHex[value & 0x0F]);
  }
  return out;
}

std::vector<std::string_view> Split(std::string_view text, char sep) {
  std::vector<std::string_view> out;
  size_t start = 0;
  while (true) {
    const size_t pos = text.find(sep, start);
    if (pos == std::string_view::npos) {
      out.push_back(text.substr(start));
      return out;
    }
    out.push_back(text.substr(start, pos - start));
    start = pos + 1;
  }
}

int HexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

// A field with the corpus's escapes undone (\\, \t, \n, \r, \xHH); nothing
// for an escape the format does not have.
std::optional<std::string> Unescape(std::string_view field) {
  std::string out;
  out.reserve(field.size());
  for (size_t i = 0; i < field.size(); ++i) {
    if (field[i] != '\\') {
      out.push_back(field[i]);
      continue;
    }
    if (++i == field.size()) return std::nullopt;
    switch (field[i]) {
      case '\\':
        out.push_back('\\');
        break;
      case 't':
        out.push_back('\t');
        break;
      case 'n':
        out.push_back('\n');
        break;
      case 'r':
        out.push_back('\r');
        break;
      case 'x': {
        if (i + 2 >= field.size()) return std::nullopt;
        const int high = HexValue(field[i + 1]);
        const int low = HexValue(field[i + 2]);
        if (high < 0 || low < 0) return std::nullopt;
        out.push_back(static_cast<char>(high * 16 + low));
        i += 2;
        break;
      }
      default:
        return std::nullopt;
    }
  }
  return out;
}

// What url_util gives for a row: the serialized URL, or nothing when the
// input is no URL (against `base`, when there is one).
std::optional<std::string> UrlUtilAnswer(std::string_view base,
                                         std::string_view input) {
  if (!base.empty()) return ResolveUrl(base, input);
  std::optional<std::string> a = ResolveUrl(kOpaqueBaseA, input);
  const std::optional<std::string> b = ResolveUrl(kOpaqueBaseB, input);
  if (!a.has_value() || !b.has_value() || *a != *b) return std::nullopt;
  return a;
}

bool IsSpecialScheme(std::string_view scheme) {
  static constexpr std::string_view kSpecial[] = {"http", "https", "ws",
                                                  "wss",  "ftp",   "file"};
  for (const std::string_view special : kSpecial) {
    if (scheme.size() != special.size()) continue;
    bool equal = true;
    for (size_t i = 0; i < scheme.size() && equal; ++i) {
      char c = scheme[i];
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
      equal = c == special[i];
    }
    if (equal) return true;
  }
  return false;
}

// The host span of a URL or reference (tools/url-corpus/README.md): what
// follows a special scheme's ':', or a leading "//", and the slashes after
// it, up to the next '/', '\\', '?' or '#', userinfo and port included.
// Zero for a URL of another scheme and for a reference without an
// authority. The text is read as the parser reads it: tabs and newlines
// removed, leading C0 controls and spaces skipped.
size_t HostSpan(std::string_view text) {
  std::string t;
  for (const char c : text) {
    if (c != '\t' && c != '\n' && c != '\r') t.push_back(c);
  }
  size_t begin = 0;
  while (begin < t.size() && static_cast<unsigned char>(t[begin]) <= 0x20) {
    ++begin;
  }
  const auto is_slash = [](char c) { return c == '/' || c == '\\'; };
  if (begin + 1 < t.size() && is_slash(t[begin]) && is_slash(t[begin + 1])) {
    begin += 2;
  } else {
    const size_t colon = t.find(':', begin);
    if (colon == std::string::npos ||
        !IsSpecialScheme(std::string_view(t).substr(begin, colon - begin))) {
      return 0;
    }
    begin = colon + 1;
  }
  while (begin < t.size() && is_slash(t[begin])) ++begin;
  const size_t end = t.find_first_of("/\\?#", begin);
  return (end == std::string::npos ? t.size() : end) - begin;
}

// Whether url_util must refuse a long-host row: when the written span of
// `input` (url_util's own measure, UrlHostSpanExceedsBoundForTest) or the
// href span of ada's answer is longer than kMaxHostSpan.
bool LongHostMustRefuse(std::string_view input, bool want_valid,
                        std::string_view href) {
  return UrlHostSpanExceedsBoundForTest(input) ||
         (want_valid && HostSpan(href) > kMaxHostSpan);
}

// The long-host rule: for a row of the long-host class, url_util's answer
// `got` is a refusal when LongHostMustRefuse(), and ada's answer
// (`want_valid`, `href`) otherwise. Nothing else passes: not a refusal of a
// row within both bounds, nor a URL for a row over either.
bool LongHostRuleHolds(std::string_view input, bool want_valid,
                       std::string_view href,
                       const std::optional<std::string>& got) {
  if (LongHostMustRefuse(input, want_valid, href)) return !got.has_value();
  return got.has_value() == want_valid && (!want_valid || *got == href);
}

const Override* FindOverride(std::string_view id) {
  for (const Override& o : kOverrides) {
    if (o.id == id) return &o;
  }
  return nullptr;
}

// Printable form of a value for a failure message (the corpus's escapes).
std::string Printable(std::string_view value) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  for (const char c : value) {
    const auto u = static_cast<unsigned char>(c);
    if (c == '\\') {
      out += "\\\\";
    } else if (u >= 0x20 && u <= 0x7e) {
      out.push_back(c);
    } else {
      out += "\\x";
      out.push_back(kHex[u >> 4]);
      out.push_back(kHex[u & 0x0F]);
    }
  }
  return out;
}

TEST(UrlCorpusRunnerTest, EveryRowThroughUrlUtil) {
  const std::string corpus = ReadFile(kCorpusPath);
  ASSERT_FALSE(corpus.empty()) << "corpus missing or empty: " << kCorpusPath;
  // The answers below are the corpus's: check its bytes before reading them.
  ASSERT_EQ(ReadFile(kChecksumPath),
            Sha256Hex(corpus) + "  " + std::string(kCorpusName) + "\n")
      << kCorpusPath << " does not match " << kChecksumPath;
  ASSERT_EQ(corpus.back(), '\n');

  const std::vector<std::string_view> lines =
      Split(std::string_view(corpus).substr(0, corpus.size() - 1), '\n');
  size_t at = 0;
  while (at < lines.size() && !lines[at].empty() && lines[at][0] == '#') ++at;
  ASSERT_LT(at, lines.size());
  ASSERT_EQ(lines[at], kHeader);

  size_t rows = 0;
  size_t mismatches = 0;
  size_t overridden = 0;
  size_t overridden_web = 0;
  size_t unused_overrides = kOverrides.size();
  size_t long_host_rows = 0;
  size_t long_host_refusals = 0;
  size_t required_refusals = 0;
  size_t written_only_refusals = 0;
  std::string refused_ids;
  for (size_t i = at + 1; i < lines.size(); ++i) {
    const std::vector<std::string_view> fields = Split(lines[i], '\t');
    ASSERT_EQ(fields.size(), 7u) << "line " << i + 1;
    const std::string_view id = fields[0];
    const std::string_view cls = fields[5];
    const std::optional<std::string> base = Unescape(fields[1]);
    const std::optional<std::string> input = Unescape(fields[2]);
    const std::optional<std::string> href = Unescape(fields[4]);
    ASSERT_TRUE(base.has_value() && input.has_value() && href.has_value())
        << "row " << id << ": bad escape";
    ++rows;

    if (const Override* o = FindOverride(id); o != nullptr) {
      --unused_overrides;
      ++overridden;
      if (cls != kNonWebScheme) {
        ++overridden_web;
        ADD_FAILURE() << "row " << id << " (" << cls
                      << ") is not a non-web-scheme row and may not be "
                         "overridden: "
                      << o->reason;
      }
      continue;
    }

    const std::optional<std::string> got = UrlUtilAnswer(*base, *input);
    const bool want_valid = fields[3] == "1";
    if (cls == kLongHost) {
      ++long_host_rows;
      // The written span as the runner measures it, and as url_util does.
      const bool written_over = HostSpan(*input) > kMaxHostSpan;
      EXPECT_EQ(written_over, UrlHostSpanExceedsBoundForTest(*input))
          << "row " << id << ": the runner and url_util measure the written "
          << "span differently";
      const bool href_over = want_valid && HostSpan(*href) > kMaxHostSpan;
      required_refusals += written_over || href_over;
      written_only_refusals += written_over && !href_over;
      if (LongHostMustRefuse(*input, want_valid, *href)) {
        ++long_host_refusals;
        refused_ids += " " + std::string(id);
      }
      if (LongHostRuleHolds(*input, want_valid, *href, got)) continue;
    } else if (got.has_value() == want_valid &&
               (!want_valid || *got == *href)) {
      continue;
    }
    ++mismatches;
    ADD_FAILURE() << "row " << id << " (class " << cls << ", source "
                  << fields[6] << ")\n  base:  [" << Printable(*base)
                  << "]\n  input: [" << Printable(*input) << "]\n  want:  "
                  << (want_valid ? "[" + Printable(*href) + "]" : "no URL")
                  << (cls == kLongHost &&
                              LongHostMustRefuse(*input, want_valid, *href)
                          ? " (host span over the bound: a refusal)"
                          : "")
                  << "\n  got:   "
                  << (got.has_value() ? "[" + Printable(*got) + "]" : "no URL");
  }

  std::printf(
      "url corpus: %zu rows, %zu mismatches, %zu overrides "
      "(%zu on http(s) rows); %zu long-host rows, %zu of them refused for "
      "their host span\n",
      rows, mismatches, overridden, overridden_web, long_host_rows,
      long_host_refusals);
  std::printf("long-host rows refused:%s\n", refused_ids.c_str());
  EXPECT_GT(rows, 0u);
  EXPECT_EQ(kLongHostRefusals, required_refusals);
  EXPECT_EQ(kLongHostWrittenOnlyRefusals, written_only_refusals);
  EXPECT_EQ(kLongHostRefusals, long_host_refusals);
  EXPECT_EQ(0u, mismatches);
  EXPECT_EQ(0u, overridden_web);
  EXPECT_EQ(0u, unused_overrides) << "an override names no row";
}

// The long-host rule bites in each direction, for both spans: a URL for a
// row whose written span is over the bound (and its href span not) fails,
// so does a URL for a row whose href span is over it, and so does a refusal
// of a row within both.
TEST(UrlCorpusRunnerTest, LongHostRuleFailsWrongAnswers) {
  const std::string corpus = ReadFile(kCorpusPath);
  ASSERT_FALSE(corpus.empty()) << "corpus missing or empty: " << kCorpusPath;
  size_t within = 0;
  size_t written_over = 0;
  size_t href_over = 0;
  for (const std::string_view line : Split(corpus, '\n')) {
    if (line.empty() || line[0] == '#' || line.starts_with("id\t")) continue;
    const std::vector<std::string_view> fields = Split(line, '\t');
    ASSERT_EQ(fields.size(), 7u) << line;
    if (fields[5] != kLongHost || fields[3] != "1") continue;
    const std::optional<std::string> input = Unescape(fields[2]);
    const std::optional<std::string> href = Unescape(fields[4]);
    ASSERT_TRUE(input.has_value() && href.has_value()) << line;
    const std::optional<std::string> refusal;
    if (!LongHostMustRefuse(*input, true, *href)) {
      ++within;
      EXPECT_TRUE(LongHostRuleHolds(*input, true, *href, href)) << fields[0];
      EXPECT_FALSE(LongHostRuleHolds(*input, true, *href, refusal))
          << "row " << fields[0] << ": a refusal within both bounds passed";
      continue;
    }
    if (HostSpan(*href) > kMaxHostSpan) {
      ++href_over;
    } else {
      ++written_over;
    }
    EXPECT_TRUE(LongHostRuleHolds(*input, true, *href, refusal)) << fields[0];
    EXPECT_FALSE(LongHostRuleHolds(*input, true, *href, href))
        << "row " << fields[0] << ": a URL over a bound passed";
  }
  EXPECT_GT(within, 0u);
  EXPECT_EQ(kLongHostWrittenOnlyRefusals, written_over);
  EXPECT_EQ(kLongHostRefusals - kLongHostWrittenOnlyRefusals, href_over);
}

}  // namespace
}  // namespace pagespeed
