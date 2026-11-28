// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// The request side of the HTML cache policy. The shared policy cases
// (daemon_html_policy_cases.json) state the verdicts through the C API; these
// cover what that file does not reach: spans, ordering and combinations.

#include "lib/cache/html_request_policy.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pagespeed {
namespace {

std::string Text(std::span<const std::string_view> lines,
                 const HtmlCookieSpan& s) {
  return std::string(lines[s.line].substr(s.offset, s.length));
}

TEST(HtmlRequestPolicyTest, GuardChecksThePathBeforeAnyHeader) {
  const HeaderField h[] = {{"X-Forwarded-Host", "a.example"}};
  const HtmlGuardVerdict v = HtmlRequestGuard("/a;b", h, "https");
  EXPECT_EQ(v.reason, HtmlGuardReason::kPath);
  EXPECT_EQ(v.header_index, -1);
  EXPECT_FALSE(v.xfp);
}

TEST(HtmlRequestPolicyTest, GuardReportsTheFirstRefusedLine) {
  const HeaderField h[] = {{"Accept", "text/html"},
                           {"X-Forwarded-Proto", " http "},
                           {"X-Host", "a.example"}};
  const HtmlGuardVerdict v = HtmlRequestGuard("/page", h, "https");
  EXPECT_EQ(v.reason, HtmlGuardReason::kRequestHeader);
  EXPECT_EQ(v.header_index, 1);
  EXPECT_TRUE(v.xfp);
  EXPECT_EQ(HtmlRequestGuard("/page", h, "http").header_index, 2);
}

TEST(HtmlRequestPolicyTest, OriginalUrlPassesOnlyAsTheRequestTarget) {
  const auto guard = [](std::string_view raw_path,
                        std::vector<HeaderField> lines) {
    return HtmlRequestGuard(raw_path, lines, "https");
  };
  // Equal to the target, path and query, on every line.
  EXPECT_EQ(guard("/page?a=1", {{"X-Original-URL", "/page?a=1"}}).reason,
            HtmlGuardReason::kNone);
  EXPECT_EQ(guard("/page", {{"X-ORIGINAL-URL", " /page\t"}}).reason,
            HtmlGuardReason::kNone);
  EXPECT_EQ(
      guard("/p", {{"X-Original-URL", "/p"}, {"X-Original-URL", "/p"}}).reason,
      HtmlGuardReason::kNone);
  EXPECT_EQ(guard("/a?x=//", {{"X-Original-URL", "/a?x=//"}}).reason,
            HtmlGuardReason::kNone);
  // Anything else names another URL.
  for (const auto& [target, value] :
       std::vector<std::pair<std::string_view, std::string_view>>{
           {"/page", "/other"},
           {"/page", "/page/"},
           {"/page", "/page?a=1"},
           {"/page?a=1", "/page"},
           {"/page?a=1", "/page?a=2"},
           {"/page", "/Page"},
           {"/caf%C3%A9", "/caf%c3%a9"},
           {"/a%20b", "/a b"},
           {"/page", "https://a.example/page"},
           {"/page", "/page, /page"},
           {"/page", "/page#top"},
           {"/page", "\v/page"},
           {"/a%20b", "/a+b"},
           {"/p?a=1&b=2", "/p?b=2&a=1"},
           {"//a/b", "//a/b"},
           {"/a//b", "/a//b"},
           {"", ""},
           {"/", ""}}) {
    const HtmlGuardVerdict v = guard(target, {{"X-Original-URL", value}});
    EXPECT_EQ(v.reason, HtmlGuardReason::kRequestHeader) << value;
    EXPECT_EQ(v.header_index, 0) << value;
    EXPECT_FALSE(v.xfp) << value;
  }
  // A second line that differs, and the underscore spelling, are refused.
  EXPECT_EQ(guard("/p", {{"X-Original-URL", "/p"}, {"X-Original-URL", "/q"}})
                .header_index,
            1);
  EXPECT_EQ(guard("/p", {{"X_Original_URL", "/p"}}).reason,
            HtmlGuardReason::kRequestHeader);
  EXPECT_EQ(guard("/p", {{"X-Original-URL", "/p"}, {"x_original-url", "/p"}})
                .header_index,
            1);
}

TEST(HtmlRequestPolicyTest, GuardDecodesTheLastSegmentForItsExtension) {
  EXPECT_EQ(HtmlRequestGuard("/a/style%2Ecss", {}, "https").reason,
            HtmlGuardReason::kPath);
  EXPECT_EQ(HtmlRequestGuard("/a/style%2", {}, "https").reason,
            HtmlGuardReason::kNone);
  EXPECT_EQ(HtmlRequestGuard("/", {}, "https").reason, HtmlGuardReason::kNone);
  EXPECT_EQ(HtmlRequestGuard("/a%2", {}, "https").reason,
            HtmlGuardReason::kNone);
}

TEST(HtmlRequestPolicyTest, CookieSpansPointIntoTheCallersLines) {
  const std::string_view lines[] = {" _ga = \"GA1.2\" ; _gid=x",
                                    "_fbp=fb.1; sid=abc"};
  const HtmlCookieVerdict v = ClassifyHtmlCookies(lines, true, {});
  EXPECT_EQ(v.cookie_class, HtmlCookieClass::kBlocking);
  EXPECT_FALSE(v.malformed);
  EXPECT_EQ(Text(lines, v.first_blocking), "sid");
  EXPECT_EQ(v.first_blocking.line, 1u);
  EXPECT_TRUE(v.ignorable_values.empty());

  const std::string_view ok[] = {" _ga = \"GA1.2\" ; _gid=x"};
  const HtmlCookieVerdict w = ClassifyHtmlCookies(ok, true, {});
  ASSERT_EQ(w.cookie_class, HtmlCookieClass::kIgnorableOnly);
  ASSERT_EQ(w.ignorable_values.size(), 2u);
  EXPECT_EQ(Text(ok, w.ignorable_values[0]), "GA1.2");
  EXPECT_EQ(Text(ok, w.ignorable_values[1]), "x");
}

TEST(HtmlRequestPolicyTest, MalformedPairsBlockWithoutAName) {
  for (std::string_view line :
       {"a", "=v", "a=\x01", "a=\"unclosed", "a=b\"c", "a b=1", "", ";"}) {
    const std::string_view lines[] = {line};
    const HtmlCookieVerdict v = ClassifyHtmlCookies(lines, true, {});
    EXPECT_EQ(v.cookie_class, HtmlCookieClass::kBlocking) << line;
    EXPECT_TRUE(v.malformed) << line;
    EXPECT_EQ(v.first_blocking.length, 0u) << line;
  }
}

TEST(HtmlRequestPolicyTest, ARefusedAdditionIsIgnored) {
  const std::string_view lines[] = {"sess_x=1"};
  const std::string_view additions[] = {"sess*", "*"};
  EXPECT_EQ(ClassifyHtmlCookies(lines, true, additions).cookie_class,
            HtmlCookieClass::kBlocking);
  // Session names block in any case, whatever an accepted prefix covers.
  const std::string_view upper[] = {"abtest_SESSION=1"};
  const std::string_view prefix[] = {"abtest_*"};
  EXPECT_EQ(ClassifyHtmlCookies(upper, true, prefix).cookie_class,
            HtmlCookieClass::kBlocking);
}

bool SessionOrMalformed(std::vector<std::string_view> lines) {
  return HtmlCookiesCarrySessionOrMalformed(lines);
}

TEST(HtmlRequestPolicyTest, SessionOrMalformedFindsSessionNames) {
  EXPECT_FALSE(SessionOrMalformed({}));
  EXPECT_TRUE(SessionOrMalformed({"wordpress_logged_in_abc=x"}));
  EXPECT_TRUE(SessionOrMalformed({"WOOCOMMERCE_cart_hash=1"}));
  EXPECT_TRUE(SessionOrMalformed({"_ga=GA1.2.3.4; theme=dark; PHPSESSID=a"}));
  EXPECT_TRUE(SessionOrMalformed({"theme=dark", "my_session=1"}));
  EXPECT_FALSE(SessionOrMalformed({"_ga=GA1.2.3.4; theme=dark; visitor=bob"}));
  EXPECT_FALSE(SessionOrMalformed({"abc*=1; a*b=2; wor*=3"}));
  EXPECT_FALSE(SessionOrMalformed({"_ga=1;; theme=\"dark\";"}));
}

TEST(HtmlRequestPolicyTest, SessionOrMalformedFailsClosedOnMalformed) {
  for (const char* line : {"", ";", "theme", "=dark", "theme=a,b", "theme=a b",
                           "theme=\"a", "the(me=dark"}) {
    EXPECT_TRUE(SessionOrMalformed({line})) << '"' << line << '"';
  }
}

TEST(HtmlRequestPolicyTest, SessionOrMalformedAgreesWithTheClassifier) {
  // With the built-in list, a request ClassifyHtmlCookies calls
  // ignorable-only carries no session cookie and nothing malformed; a
  // malformed verdict is always reported.
  for (const char* line : {"_ga=1; _gid=2", "_fbp=x", "_ga=1; PHPSESSID=2",
                           "_ga=1; theme", "_ga=1;;", "x=1, y=2"}) {
    const std::vector<std::string_view> lines = {line};
    const HtmlCookieVerdict v = ClassifyHtmlCookies(lines, true, {});
    if (v.cookie_class == HtmlCookieClass::kIgnorableOnly) {
      EXPECT_FALSE(HtmlCookiesCarrySessionOrMalformed(lines)) << line;
    }
    if (v.malformed) {
      EXPECT_TRUE(HtmlCookiesCarrySessionOrMalformed(lines)) << line;
    }
  }
}

TEST(HtmlRequestPolicyTest, SessionOrMalformedIsLinear) {
  // 10,000 repeated short pairs, the cheapest header to send in bulk, and
  // 10,000 distinct names, scanned ten times.  Linear work takes a few
  // milliseconds; work quadratic in the pairs takes seconds.  The bound is
  // loose enough for sanitizer builds.
  std::string repeated;
  std::string distinct;
  for (int i = 0; i < 10000; ++i) {
    repeated += "a=;";
    distinct += "c" + std::to_string(i) + "=1; ";
  }
  const std::vector<std::string_view> lines = {repeated, distinct};
  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < 10; ++i) {
    EXPECT_FALSE(HtmlCookiesCarrySessionOrMalformed(lines));
  }
  const auto elapsed = std::chrono::steady_clock::now() - start;
  EXPECT_LT(elapsed, std::chrono::seconds(2));
  // The session cookie behind them is still found.
  const std::string tail = distinct + "wordpress_logged_in_x=1";
  const std::vector<std::string_view> with_session = {repeated, tail};
  EXPECT_TRUE(HtmlCookiesCarrySessionOrMalformed(with_session));
}

TEST(HtmlRequestPolicyTest, StampIsStableAndNeverZero) {
  const std::string_view a[] = {"utm_src", "abtest_*"};
  const std::string_view b[] = {"abtest_*", "utm_src", "utm_src"};
  const uint64_t x = HtmlPolicyStamp(HtmlCredentialedPolicy::kAnonymousOnly,
                                     true, kHtmlCookieListVersion, a);
  EXPECT_EQ(x, HtmlPolicyStamp(HtmlCredentialedPolicy::kAnonymousOnly, true,
                               kHtmlCookieListVersion, b));
  EXPECT_NE(x, 0u);
  // An addition cannot be confused with two.
  const std::string_view joined[] = {"utm_src\n7:abtest_*"};
  EXPECT_NE(x, HtmlPolicyStamp(HtmlCredentialedPolicy::kAnonymousOnly, true,
                               kHtmlCookieListVersion, joined));
}

TEST(HtmlRequestPolicyTest, UnsafeMethods) {
  EXPECT_TRUE(HtmlUnsafeMethodInvalidates("POST", 204));
  EXPECT_TRUE(HtmlUnsafeMethodInvalidates("", 301));
  EXPECT_TRUE(HtmlUnsafeMethodInvalidates("get", 200));
  EXPECT_FALSE(HtmlUnsafeMethodInvalidates("POST", 400));
  EXPECT_FALSE(HtmlUnsafeMethodInvalidates("HEAD", 200));
}

}  // namespace
}  // namespace pagespeed
