// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

// Runs operator_policy_cases.json against the parser of the operator's two
// settings, the purge decision of the management API and the client directive
// decision. mod_pagespeed's test suite runs the same file, byte for byte;
// kCasesFnv1a64 pins it, so that this copy cannot change by itself.

#include "lib/cache/operator_policy.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "nlohmann/json.hpp"

namespace pagespeed {
namespace {

using json = nlohmann::json;

constexpr std::string_view kCasesPath =
    "test/lib/cache/operator_policy_cases.json";

// FNV-1a 64 of the file with every carriage return removed. When the cases
// change, change the copies in both repositories together.
constexpr uint64_t kCasesFnv1a64 = 0x8429a86d8de8773cULL;

std::string ReadCases() {
  std::ifstream in(std::string(kCasesPath), std::ios::binary);
  std::ostringstream buffer;
  buffer << in.rdbuf();
  std::string text = buffer.str();
  std::erase(text, '\r');
  return text;
}

uint32_t Mask(const json& value, KeywordList list) {
  uint32_t mask = 0;
  std::string error;
  EXPECT_TRUE(ParseKeywordMask(value.get<std::string>(), list, &mask, &error))
      << error;
  return mask;
}

class OperatorPolicyTest : public ::testing::Test {
 protected:
  void SetUp() override {
    cases_ = json::parse(ReadCases(), nullptr, /*allow_exceptions=*/false);
    ASSERT_TRUE(cases_.is_object());
  }
  json cases_;
};

TEST_F(OperatorPolicyTest, TheSharedFileIsUnchanged) {
  uint64_t hash = 0xcbf29ce484222325ULL;
  for (const char c : ReadCases()) {
    hash ^= static_cast<unsigned char>(c);
    hash *= 0x100000001b3ULL;
  }
  EXPECT_EQ(hash, kCasesFnv1a64);
}

TEST_F(OperatorPolicyTest, Values) {
  ASSERT_EQ(cases_["values"].size(), 18u);
  for (const json& row : cases_["values"]) {
    SCOPED_TRACE(row.dump());
    const KeywordList list = row["setting"] == "BlockPurges"
                                 ? BlockPurgesKeywords()
                                 : ClientDirectiveKeywords();
    uint32_t mask = 12345;
    std::string error;
    const bool read =
        ParseKeywordMask(row["value"].get<std::string>(), list, &mask, &error);
    EXPECT_EQ(read, !row["reads_as"].is_null());
    EXPECT_EQ(read, error.empty()) << error;
    if (read) {
      EXPECT_EQ(KeywordMaskToString(mask, list),
                row["reads_as"].get<std::string>());
    } else {
      EXPECT_EQ(mask, 12345u);
    }
  }
}

TEST_F(OperatorPolicyTest, DefaultOfTheNginxModule) {
  EXPECT_EQ(KeywordMaskToString(kDefaultIgnoredClientDirectives,
                                ClientDirectiveKeywords()),
            cases_["defaults"]["optimizer_nginx"].get<std::string>());
}

TEST_F(OperatorPolicyTest, ClientDirectives) {
  ASSERT_EQ(cases_["client_directives"].size(), 22u);
  for (const json& row : cases_["client_directives"]) {
    SCOPED_TRACE(row["id"].get<std::string>());
    const std::string cache_control = row["cache_control"];
    const std::string pragma = row["pragma"];
    const ClientDirectiveVerdict verdict =
        DecideClientDirectives({.cache_control = cache_control,
                                .pragma = pragma,
                                .is_html = row["html"].get<bool>()},
                               Mask(row["ignore"], ClientDirectiveKeywords()));
    std::vector<std::string> got;
    if (verdict.reload) got.emplace_back("reload");
    if (verdict.reload_ignored) got.emplace_back("reload-ignored");
    if (verdict.no_transform) got.emplace_back("no-transform");
    if (verdict.no_transform_ignored) got.emplace_back("no-transform-ignored");
    if (verdict.no_store) got.emplace_back("no-store");
    EXPECT_EQ(got, row["expect"].get<std::vector<std::string>>());
  }
}

// The optimizer purges over its API only; the rows about the purge method and
// the console are for servers that have those.
TEST_F(OperatorPolicyTest, ApiPurges) {
  int api_rows = 0;
  for (const json& row : cases_["purges"]) {
    SCOPED_TRACE(row["id"].get<std::string>());
    if (row["way"] != "api") {
      EXPECT_TRUE(row["way"] == "method" || row["way"] == "console");
      continue;
    }
    ++api_rows;
    const uint32_t blocked =
        row.contains("global") ? Mask(row["global"], BlockPurgesKeywords()) : 0;
    EXPECT_EQ(
        ApiPurgeVerdictName(DecideApiPurge(blocked, row.value("whole", false))),
        row["expect"].get<std::string>());
  }
  EXPECT_EQ(api_rows, 5);
}

TEST_F(OperatorPolicyTest, TheListOfALevelReplacesTheInheritedOne) {
  constexpr uint32_t kInherited = kIgnoreReloadHtml | kIgnoreNoTransform;
  EXPECT_EQ(ResolveIgnoredClientDirectives({}, kInherited), kInherited);
  EXPECT_EQ(ResolveIgnoredClientDirectives({.list = 0}, kInherited), 0u);
  EXPECT_EQ(
      ResolveIgnoredClientDirectives({.list = kIgnoreReloadFiles}, kInherited),
      kIgnoreReloadFiles);
}

TEST_F(OperatorPolicyTest, AnOlderSettingChangesItsOneWord) {
  const uint32_t all = Mask("all", ClientDirectiveKeywords());
  EXPECT_EQ(ResolveIgnoredClientDirectives({.honour_reload_files = 1}, all),
            kIgnoreReloadHtml | kIgnoreNoTransform);
  EXPECT_EQ(ResolveIgnoredClientDirectives({.honour_reload_html = 1}, all),
            kIgnoreReloadFiles | kIgnoreNoTransform);
  EXPECT_EQ(ResolveIgnoredClientDirectives({.honour_reload_html = 0}, 0),
            kIgnoreReloadHtml);
  EXPECT_EQ(ResolveIgnoredClientDirectives({.honour_reload_files = 0}, 0),
            kIgnoreReloadFiles);
  EXPECT_EQ(ResolveIgnoredClientDirectives(
                {.honour_reload_html = 0, .honour_reload_files = 1},
                kDefaultIgnoredClientDirectives),
            kIgnoreReloadHtml | kIgnoreNoTransform);
}

TEST_F(OperatorPolicyTest, TheListWinsOverTheOlderSettingsOfItsLevel) {
  EXPECT_EQ(ResolveIgnoredClientDirectives({.list = kIgnoreReloadHtml,
                                            .honour_reload_html = 1,
                                            .honour_reload_files = 0},
                                           0),
            kIgnoreReloadHtml);
}

}  // namespace
}  // namespace pagespeed
