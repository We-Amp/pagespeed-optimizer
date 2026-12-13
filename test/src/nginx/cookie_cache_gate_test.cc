// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for the shared-cache gate on cookie-bearing requests
// (src/nginx/cookie_cache_gate.h).  The module wiring (record path, HIT path,
// the Markdown copy, Early Hints and /llms.txt) is covered end to end by
// tools/http-compliance/test_cookie_request.py and t/111-cookie-request.t.
// The session rule reads the cookie lines with the HTML cache policy's
// classifier (lib/cache/html_request_policy.h).

#include "src/nginx/cookie_cache_gate.h"

#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "lib/cache/html_cache_policy.h"
#include "lib/classify/alternate_metadata.h"
#include "lib/classify/content_type.h"

namespace pagespeed {
namespace {

using Meta = AlternateMetadata;

constexpr uint16_t kCc = Meta::kCCOriginHeaderPresent;
constexpr uint16_t kSMax = kCc | Meta::kCCOriginSMaxagePresent;

TEST(CookieCacheGateTest, RequestWithoutCookieIsUnaffected) {
  EXPECT_TRUE(CookieCacheGateAllowsStore(false, false, "text/html", 0, 0, 0));
  EXPECT_TRUE(CookieCacheGateAllowsStore(false, false, "text/css", 0, 0, 0));
  EXPECT_TRUE(CookieCacheGateAllowsServe(false, false, CookieShareClass::kPage,
                                         kCc, 0));
}

TEST(CookieCacheGateTest, CookieRequestWithoutPublicIsNotShared) {
  for (const char* ct :
       {"text/html", "Text/HTML", "text/html; charset=utf-8",
        "application/xhtml+xml", "application/json", "text/plain", ""}) {
    EXPECT_FALSE(CookieCacheGateAllowsStore(true, false, ct, kCc, 3600, 0))
        << ct;
    EXPECT_TRUE(CookieCacheGateAllowsStore(
        true, false, ct, kCc | Meta::kCCOriginPublic, 3600, 0))
        << ct;
    EXPECT_TRUE(CookieCacheGateAllowsStore(true, false, ct, kSMax, 3600, 600))
        << ct;
  }
  EXPECT_FALSE(
      CookieCacheGateAllowsServe(true, false, CookieShareClass::kPage, kCc, 0));
}

TEST(CookieCacheGateTest, SMaxageMustBeAboveZero) {
  // s-maxage=0 and a malformed value (parsed to 0) are not a mark.
  EXPECT_FALSE(
      CookieCacheGateAllowsStore(true, false, "text/html", kSMax, 3600, 0));
  EXPECT_FALSE(CookieCacheGateAllowsServe(true, false, CookieShareClass::kPage,
                                          kSMax, 0));
  EXPECT_TRUE(CookieCacheGateAllowsServe(true, false, CookieShareClass::kPage,
                                         kSMax, 60));
}

TEST(CookieCacheGateTest, RepeatedSMaxageIsNotAMark) {
  constexpr uint16_t kRepeated = kSMax | Meta::kCCOriginSMaxageRepeated;
  EXPECT_FALSE(CookieCacheGateAllowsStore(true, false, "text/html", kRepeated,
                                          3600, 60));
  EXPECT_FALSE(CookieCacheGateAllowsServe(true, false, CookieShareClass::kPage,
                                          kRepeated, 60));
}

TEST(CookieCacheGateTest, MustRevalidateDoesNotMarkAPageShareable) {
  EXPECT_FALSE(CookieCacheGateAllowsStore(
      true, false, "text/html", kCc | Meta::kCCOriginMustRevalidate, 3600, 0));
}

TEST(CookieCacheGateTest, StaticAssetNeedsAStatedLifetime) {
  for (const char* ct : {"text/css", "application/javascript", "image/png",
                         "TEXT/JAVASCRIPT; charset=utf-8"}) {
    // No Cache-Control at all: the class default would apply; refused.
    EXPECT_FALSE(CookieCacheGateAllowsStore(true, false, ct, 0, 0, 0)) << ct;
    // Cache-Control without a lifetime.
    EXPECT_FALSE(CookieCacheGateAllowsStore(true, false, ct, kCc, 0, 0)) << ct;
    EXPECT_TRUE(CookieCacheGateAllowsStore(true, false, ct, kCc, 3600, 0))
        << ct;
    EXPECT_TRUE(CookieCacheGateAllowsStore(true, false, ct, kSMax, 0, 60))
        << ct;
  }
  // A stored asset is served to a cookie-bearing request as before.
  EXPECT_TRUE(CookieCacheGateAllowsServe(true, false,
                                         CookieShareClass::kStaticAsset, 0, 0));
}

TEST(CookieCacheGateTest, StoredEntryClass) {
  EXPECT_EQ(CookieShareClass::kStaticAsset,
            StoredEntryCookieClass("text/css", ContentType::kOther));
  EXPECT_EQ(CookieShareClass::kPage,
            StoredEntryCookieClass("application/json", ContentType::kOther));
  EXPECT_EQ(CookieShareClass::kPage,
            StoredEntryCookieClass("Text/HTML", ContentType::kOther));
  // Without a stored Content-Type the stored class decides.
  EXPECT_EQ(CookieShareClass::kStaticAsset,
            StoredEntryCookieClass("", ContentType::kImage));
  EXPECT_EQ(CookieShareClass::kPage,
            StoredEntryCookieClass("", ContentType::kHtml));
  EXPECT_EQ(CookieShareClass::kPage,
            StoredEntryCookieClass("", ContentType::kOther));
}

// ---- the session rule ------------------------------------------------------

bool Session(std::vector<std::string_view> lines, bool has_cookie2 = false) {
  return RequestCarriesSessionCookie(lines, has_cookie2);
}

TEST(CookieCacheGateTest, SessionCookiesAreRecognised) {
  for (const char* line : {
           "wordpress_logged_in_0123abcd=admin%7C1700000000%7Cabc",
           "wordpress_sec_0123abcd=x",
           "wp-postpass_0123abcd=x",
           "comment_author_0123abcd=Jane",
           "woocommerce_items_in_cart=1",
           "woocommerce_cart_hash=abc",
           "wp_woocommerce_session_0123abcd=1%7C%7C2",
           "PHPSESSID=abc",
           "phpsessid=abc",
           "JSESSIONID=abc",
           "laravel_session=abc",
           "sessionid=abc",
           "SESSabc=1",
       }) {
    EXPECT_TRUE(Session({line})) << line;
  }
}

TEST(CookieCacheGateTest, SessionCookieAmongOthersIsFound) {
  // Behind analytics and unknown cookies, in any line.
  EXPECT_TRUE(Session({"_ga=GA1.2.3.4; theme=dark; wordpress_logged_in_x=y"}));
  EXPECT_TRUE(Session({"_ga=GA1.2.3.4", "theme=dark", "woocommerce_x=1"}));
  // Even when the session name repeats an analytics prefix.
  EXPECT_TRUE(Session({"_gat_x=1; PHPSESSID=abc; _gid=GA1.2.3"}));
}

TEST(CookieCacheGateTest, AnalyticsAndOtherCookiesAreNotSession) {
  EXPECT_FALSE(Session({}));
  EXPECT_FALSE(Session({"_ga=GA1.2.3.4; _gid=GA1.2.5.6; _fbp=fb.1.2.3"}));
  EXPECT_FALSE(Session({"_ga=GA1.2.3.4", "_hjSessionUser_123=abc"}));
  // A name the policy does not know is not a session cookie: the cookie
  // rule alone applies to it.
  EXPECT_FALSE(Session({"visitor=bob"}));
  EXPECT_FALSE(Session({"theme=dark; lang=nl; cookie_consent=\"yes\""}));
  // Empty members are skipped, as the classifier does.
  EXPECT_FALSE(Session({"_ga=GA1.2.3.4;; theme=dark;"}));
}

TEST(CookieCacheGateTest, MalformedCookieIsTreatedAsSession) {
  for (const char* line : {
           "",                           // a line with no pair
           ";",                          // only separators
           "theme",                      // no `=`
           "=dark",                      // empty name
           "theme=dark, PHPSESSID=abc",  // a comma inside a value
           "theme=da rk",                // a space inside a value
           "theme=\"dark",               // an unterminated quote
           "the(me=dark",                // a name that is not a token
       }) {
    EXPECT_TRUE(Session({line})) << '"' << line << '"';
  }
  // One malformed line among good ones.
  EXPECT_TRUE(Session({"_ga=GA1.2.3.4", "theme"}));
}

TEST(CookieCacheGateTest, NamesWithAStarAreNotSessionCookies) {
  // `*` is a token character, so these parse, and none is a session name.
  EXPECT_FALSE(Session({"a*b=1"}));
  EXPECT_FALSE(Session({"ab*=1"}));
  EXPECT_FALSE(Session({"abc*=1"}));
  EXPECT_FALSE(Session({"wor*=1"}));
  // A star name next to a session cookie does not hide it.
  EXPECT_TRUE(Session({"wor*=1; wordpress_logged_in_x=1"}));
}

TEST(CookieCacheGateTest, Cookie2AloneIsTreatedAsSession) {
  EXPECT_TRUE(Session({}, /*has_cookie2=*/true));
  EXPECT_TRUE(Session({"_ga=GA1.2.3.4"}, /*has_cookie2=*/true));
}

TEST(CookieCacheGateTest, SessionCookieNeverGetsAStoredPage) {
  constexpr uint16_t kPublic = kCc | Meta::kCCOriginPublic;
  // Logged-in cookie + stored public page => bypass (origin fetch).
  EXPECT_FALSE(CookieCacheGateAllowsServe(true, true, CookieShareClass::kPage,
                                          kPublic, 0));
  EXPECT_FALSE(CookieCacheGateAllowsServe(true, true, CookieShareClass::kPage,
                                          kSMax, 600));
  // Analytics-only cookie + stored public page => HIT (unchanged).
  ASSERT_FALSE(Session({"_ga=GA1.2.3.4; _gid=GA1.2.5.6"}));
  EXPECT_TRUE(CookieCacheGateAllowsServe(true, false, CookieShareClass::kPage,
                                         kPublic, 0));
  // A stored static asset is served to a session request as before.
  EXPECT_TRUE(CookieCacheGateAllowsServe(true, true,
                                         CookieShareClass::kStaticAsset, 0, 0));
}

TEST(CookieCacheGateTest, SessionCookieNeverRecordsAPage) {
  for (const char* ct : {"text/html", "application/json", ""}) {
    EXPECT_FALSE(CookieCacheGateAllowsStore(
        true, true, ct, kCc | Meta::kCCOriginPublic, 3600, 0))
        << ct;
    EXPECT_FALSE(CookieCacheGateAllowsStore(true, true, ct, kSMax, 3600, 600))
        << ct;
  }
  // A static asset keeps the cookie rule: recorded with a stated lifetime.
  EXPECT_TRUE(CookieCacheGateAllowsStore(true, true, "text/css", kCc, 3600, 0));
  EXPECT_FALSE(CookieCacheGateAllowsStore(true, true, "text/css", 0, 0, 0));
}

}  // namespace
}  // namespace pagespeed
