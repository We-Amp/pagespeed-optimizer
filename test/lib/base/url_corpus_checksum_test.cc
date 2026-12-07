// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// The shared URL corpus (test/data/url/url-corpus-v2.tsv) is checked into
// this repository and into mod_pagespeed with the same bytes. Its .sha256
// file pins those bytes: an edit to the corpus that does not come from
// tools/url-corpus/generate.py, with the .sha256 file regenerated alongside,
// fails here. The test also checks the table's shape, so a runner reading it
// can rely on it.

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "sha256.hpp"

namespace pagespeed {
namespace {

// Bazel runs a test with the runfiles root as the working directory, so the
// workspace-relative paths resolve directly.
constexpr std::string_view kCorpusPath = "test/data/url/url-corpus-v2.tsv";
constexpr std::string_view kChecksumPath =
    "test/data/url/url-corpus-v2.tsv.sha256";
constexpr std::string_view kCorpusName = "url-corpus-v2.tsv";
constexpr std::string_view kHeader =
    "id\tbase\tinput\tvalid\thref\tclass\tsource";

// The values the class and source columns may take (tools/url-corpus/README.md).
constexpr std::array<std::string_view, 10> kClasses = {
    "long-host",        "non-web-scheme", "ipv6-host-form",    "idn-host",
    "star-host",        "space-in-host",  "quote-in-userinfo", "pipe-in-path",
    "pct2e-in-segment", "pct2e2e-segment"};
constexpr std::array<std::string_view, 7> kSources = {
    "curated",      "wpt",          "module-edge", "module-golden-rel",
    "module-tests", "module-sweep", "long-host"};

template <size_t N>
bool OneOf(const std::array<std::string_view, N>& values,
           std::string_view value) {
  for (const std::string_view v : values) {
    if (v == value) return true;
  }
  return false;
}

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

TEST(UrlCorpusTest, ChecksumMatches) {
  const std::string corpus = ReadFile(kCorpusPath);
  const std::string checksum = ReadFile(kChecksumPath);
  ASSERT_FALSE(corpus.empty()) << "corpus missing or empty: " << kCorpusPath;
  // The .sha256 file is in sha256sum format: "<hex>  <name>\n".
  EXPECT_EQ(checksum,
            Sha256Hex(corpus) + "  " + std::string(kCorpusName) + "\n")
      << kCorpusPath << " does not match " << kChecksumPath
      << ". The corpus is generated; regenerate it (and its .sha256) with "
         "tools/url-corpus/generate.py, in this repository and in "
         "mod_pagespeed.";
}

TEST(UrlCorpusTest, TableShape) {
  const std::string corpus = ReadFile(kCorpusPath);
  ASSERT_FALSE(corpus.empty());
  ASSERT_EQ(corpus.back(), '\n');
  std::vector<std::string_view> lines =
      Split(std::string_view(corpus).substr(0, corpus.size() - 1), '\n');
  size_t at = 0;
  while (at < lines.size() && !lines[at].empty() && lines[at][0] == '#') ++at;
  ASSERT_LT(at, lines.size());
  EXPECT_EQ(lines[at], kHeader);
  int expected_id = 0;
  std::map<std::string_view, int> per_class;
  for (size_t i = at + 1; i < lines.size(); ++i) {
    const std::vector<std::string_view> fields = Split(lines[i], '\t');
    ASSERT_EQ(fields.size(), 7u) << "line " << i + 1;
    ++expected_id;
    EXPECT_EQ(std::stoi(std::string(fields[0])), expected_id)
        << "line " << i + 1;
    EXPECT_TRUE(fields[3] == "0" || fields[3] == "1") << "line " << i + 1;
    EXPECT_EQ(fields[3] == "1", !fields[4].empty()) << "line " << i + 1;
    EXPECT_TRUE(fields[5] == "-" || OneOf(kClasses, fields[5]))
        << "line " << i + 1 << ": unknown class " << fields[5];
    EXPECT_TRUE(OneOf(kSources, fields[6]))
        << "line " << i + 1 << ": unknown source " << fields[6];
    ++per_class[fields[5]];
    for (const char c : lines[i]) {
      const auto u = static_cast<unsigned char>(c);
      ASSERT_TRUE(c == '\t' || (u >= 0x20 && u <= 0x7e))
          << "line " << i + 1 << ": byte outside printable ASCII";
    }
  }
  EXPECT_GT(expected_id, 0);
  for (const std::string_view cls : kClasses) {
    EXPECT_GE(per_class[cls], 3) << "class " << cls;
  }
}

}  // namespace
}  // namespace pagespeed
