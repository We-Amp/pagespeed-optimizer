// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "src/nginx/page_reuse_gate.h"

#include <string>

#include "gtest/gtest.h"
#include "lib/classify/alternate_metadata.h"

namespace pagespeed {
namespace {

using AM = AlternateMetadata;
constexpr uint16_t kStated = AM::kCCOriginHeaderPresent;

FreshnessConfig Operator(uint32_t html_max_age) {
  FreshnessConfig config;
  config.html_max_age = html_max_age;
  return config;
}

TEST(PageReuseGateTest, WithoutLifetimeOnlyAValidatorAllowsStoring) {
  EXPECT_FALSE(PageCanBeReused(0, 0, 0, false, Operator(0)));
  EXPECT_TRUE(PageCanBeReused(0, 0, 0, true, Operator(0)));
}

TEST(PageReuseGateTest, StatedLifetimeAllowsStoring) {
  EXPECT_TRUE(PageCanBeReused(kStated, 60, 0, false, Operator(0)));
  EXPECT_TRUE(PageCanBeReused(kStated | AM::kCCOriginSMaxagePresent, 0, 60,
                              false, Operator(0)));
}

TEST(PageReuseGateTest, OperatorDefaultCountsOnlyWithoutAStatedLifetime) {
  EXPECT_TRUE(PageCanBeReused(0, 0, 0, false, Operator(60)));
  EXPECT_FALSE(PageCanBeReused(kStated, 0, 0, false, Operator(60)));
  EXPECT_FALSE(PageCanBeReused(kStated | AM::kCCOriginNoCache, 0, 0, false,
                               Operator(60)));
}

TEST(PageReuseGateTest, NeverFreshNeedsAValidator) {
  // no-cache; max-age=0; s-maxage=0 over a max-age.
  for (const uint16_t flags :
       {uint16_t{kStated | AM::kCCOriginNoCache}, kStated,
        uint16_t{kStated | AM::kCCOriginSMaxagePresent}}) {
    const uint32_t max_age = flags == kStated ? 0 : 600;
    EXPECT_FALSE(PageCanBeReused(flags, max_age, 0, false, Operator(0)));
    EXPECT_TRUE(PageCanBeReused(flags, max_age, 0, true, Operator(0)));
  }
}

TEST(PageReuseGateTest, PrivateAndNoStoreNever) {
  for (const uint16_t flag : {AM::kCCOriginPrivate, AM::kCCOriginNoStore}) {
    EXPECT_FALSE(PageCanBeReused(kStated | flag, 600, 0, true, Operator(60)));
  }
}

TEST(PageReuseGateTest, RestampIsPointlessOnlyWithoutAnyChange) {
  AM stored;
  stored.content_type = ContentType::kHtml;
  stored.origin_etag = "\"v1\"";
  stored.cache_inserted_at = 1000;
  AM updated = stored;
  updated.cache_inserted_at = 2000;
  EXPECT_TRUE(RestampIsPointless(stored, updated, Operator(0)));
  // Fresh after the confirmation: the new time stamp counts.
  EXPECT_FALSE(RestampIsPointless(stored, updated, Operator(60)));

  AM no_cache_stored = stored;
  no_cache_stored.origin_cc_flags = kStated | AM::kCCOriginNoCache;
  AM no_cache = no_cache_stored;
  no_cache.cache_inserted_at = 2000;
  EXPECT_TRUE(RestampIsPointless(no_cache_stored, no_cache, Operator(60)));

  AM changed = updated;
  changed.origin_etag = "\"v2\"";
  EXPECT_FALSE(RestampIsPointless(stored, changed, Operator(0)));
  changed = updated;
  changed.origin_last_modified = 5;
  EXPECT_FALSE(RestampIsPointless(stored, changed, Operator(0)));
  changed = updated;
  changed.origin_cc_flags = kStated;
  EXPECT_FALSE(RestampIsPointless(stored, changed, Operator(0)));
  changed = updated;
  changed.flags ^= AM::kFlagOriginVariesAccept;
  EXPECT_FALSE(RestampIsPointless(stored, changed, Operator(0)));
  // The operator's lifetime was taken back since.
  AM noted = stored;
  noted.SetOperatorLifetime(60);
  EXPECT_FALSE(RestampIsPointless(noted, updated, Operator(0)));

  // Files keep the write.
  AM css = no_cache;
  css.content_type = ContentType::kCss;
  EXPECT_FALSE(RestampIsPointless(css, css, Operator(0)));
}

TEST(PageReuseGateTest, Body) {
  const std::string plain = "<html><head></head><body><p>x</p></body></html>";
  const std::string nonce =
      "<html><head><meta http-equiv=\"content-security-policy\" "
      "content=\"script-src 'nonce-a'\"></head><body></body></html>";
  const std::string form =
      "<html><head></head><body><form method=post><input type=hidden "
      "name=\"csrfmiddlewaretoken\" value=\"a\"></form></body></html>";
  for (const bool stated : {false, true}) {
    EXPECT_EQ(ClassifyPageBody(plain, stated), PageBodyVerdict::kStore);
    EXPECT_EQ(ClassifyPageBody(nonce, stated), PageBodyVerdict::kNoncePolicy);
    EXPECT_EQ(
        ClassifyPageBody("<head><style>" + std::string(2 << 20, 'a'), stated),
        PageBodyVerdict::kHeadUnread);
  }
  EXPECT_EQ(ClassifyPageBody(form, false), PageBodyVerdict::kPersonalised);
  EXPECT_EQ(ClassifyPageBody(form, true), PageBodyVerdict::kStore);
}

TEST(PageReuseGateTest, Names) {
  EXPECT_EQ(PageBodyVerdictName(PageBodyVerdict::kStore), "store");
  EXPECT_EQ(PageBodyVerdictName(PageBodyVerdict::kNoncePolicy), "nonce_csp");
  EXPECT_EQ(PageBodyVerdictName(PageBodyVerdict::kHeadUnread), "head_unread");
  EXPECT_EQ(PageBodyVerdictName(PageBodyVerdict::kPersonalised),
            "personalisation_signal");
}

TEST(PageReuseGateTest, ChangedAnswers) {
  ChangedAnswerLimiter limiter;
  EXPECT_FALSE(limiter.OnChanged("a", 100));
  EXPECT_FALSE(limiter.OnChanged("a", 101));
  EXPECT_TRUE(limiter.OnChanged("a", 102));
  EXPECT_TRUE(limiter.OnChanged("a", 101 + ChangedAnswerLimiter::kHoldSeconds));
  // The hold is over: the page gets a new chance.
  EXPECT_FALSE(
      limiter.OnChanged("a", 102 + ChangedAnswerLimiter::kHoldSeconds));
  EXPECT_FALSE(limiter.OnChanged("b", 100));
}

TEST(PageReuseGateTest, ConfirmedAnswerStartsTheCountAgain) {
  ChangedAnswerLimiter limiter;
  EXPECT_FALSE(limiter.OnChanged("a", 100));
  EXPECT_FALSE(limiter.OnChanged("a", 101));
  limiter.OnConfirmed("a");
  EXPECT_FALSE(limiter.OnChanged("a", 102));
  EXPECT_FALSE(limiter.OnChanged("a", 103));
  EXPECT_TRUE(limiter.OnChanged("a", 104));
}

}  // namespace
}  // namespace pagespeed
