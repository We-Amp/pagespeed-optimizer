// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Every row of the shared URL corpus (test/data/url/url-corpus-v1.tsv,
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
// A row whose answer url_util is not meant to give is named in kOverrides,
// with the reason. No http(s) row may have one: the test fails on any, and
// prints the count.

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
constexpr std::string_view kCorpusPath = "test/data/url/url-corpus-v1.tsv";
constexpr std::string_view kChecksumPath =
    "test/data/url/url-corpus-v1.tsv.sha256";
constexpr std::string_view kCorpusName = "url-corpus-v1.tsv";
constexpr std::string_view kHeader =
    "id\tbase\tinput\tvalid\thref\tclass\tsource";

// The class of the rows that are not http(s) (tools/url-corpus/README.md).
constexpr std::string_view kNonWebScheme = "non-web-scheme";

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
                      << ") is an http(s) row and may not be overridden: "
                      << o->reason;
      }
      continue;
    }

    const std::optional<std::string> got = UrlUtilAnswer(*base, *input);
    const bool want_valid = fields[3] == "1";
    if (got.has_value() == want_valid && (!want_valid || *got == *href)) {
      continue;
    }
    ++mismatches;
    ADD_FAILURE() << "row " << id << " (class " << cls << ", source "
                  << fields[6] << ")\n  base:  [" << Printable(*base)
                  << "]\n  input: [" << Printable(*input) << "]\n  want:  "
                  << (want_valid ? "[" + Printable(*href) + "]" : "no URL")
                  << "\n  got:   "
                  << (got.has_value() ? "[" + Printable(*got) + "]" : "no URL");
  }

  std::printf(
      "url corpus: %zu rows, %zu mismatches, %zu overrides "
      "(%zu on http(s) rows)\n",
      rows, mismatches, overridden, overridden_web);
  EXPECT_GT(rows, 0u);
  EXPECT_EQ(0u, mismatches);
  EXPECT_EQ(0u, overridden_web);
  EXPECT_EQ(0u, unused_overrides) << "an override names no row";
}

}  // namespace
}  // namespace pagespeed
