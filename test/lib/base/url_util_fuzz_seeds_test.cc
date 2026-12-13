// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

// Runs the URL fuzz harness's oracles (lib/base/url_util_fuzz.cc) over its
// seeds and over generated references, without libFuzzer: an oracle
// violation aborts the test.

#include <cstdint>
#include <string>
#include <string_view>

#include "gtest/gtest.h"
#include "lib/base/url_util_fuzz.h"

namespace pagespeed::fuzz {
namespace {

TEST(UrlUtilFuzzSeedsTest, SeedsPassTheOracles) {
  ASSERT_FALSE(UrlUtilFuzzSeeds().empty());
  for (const std::string& seed : UrlUtilFuzzSeeds()) UrlUtilFuzzOne(seed);
}

// References built from the characters URL parsing turns on, from a fixed
// seed so a failure reproduces.
TEST(UrlUtilFuzzSeedsTest, GeneratedReferencesPassTheOracles) {
  constexpr std::string_view kAlphabet[] = {
      "/",
      "\\",
      ".",
      "..",
      "%2e",
      "%2E",
      "?",
      "#",
      ":",
      "//",
      "a",
      "B",
      "@",
      ":80",
      " ",
      "\t",
      "\n",
      "%",
      "~",
      "\"",
      "<",
      "'",
      "^",
      "{",
      "\xC3\xBC",
      "http:",
      "https:",
      "x:",
      "[",
      "]",
      "b.base.invalid",
      "a.base.invalid",
      "data:",
  };
  uint64_t state = 0x9E3779B97F4A7C15u;
  const auto next = [&state]() {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
  };
  for (int i = 0; i < 20000; ++i) {
    std::string blob;
    if (next() % 2 == 0) {
      blob = next() % 2 == 0 ? "/a/b/" : "//h.example/a/";
      blob.push_back('\n');
    }
    const uint64_t length = next() % 12;
    for (uint64_t j = 0; j < length; ++j) {
      blob.append(kAlphabet[next() % std::size(kAlphabet)]);
    }
    UrlUtilFuzzOne(blob);
  }
}

}  // namespace
}  // namespace pagespeed::fuzz
