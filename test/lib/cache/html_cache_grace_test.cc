// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

// The grace window of the HTML serve policy (serve rule 8g, C API 1.18): the
// decision table, the stored-directive parser, and the two properties that
// state what grace may and may not change.

#include <cstdint>
#include <initializer_list>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "lib/cache/html_cache_policy.h"
#include "lib/cache/html_cache_policy_fuzz.h"

namespace pagespeed {
namespace {

constexpr uint32_t kStoredAt = 1000000;

// An HTML request in serve-cached-html, scope all, fresh-only (no validation
// step, as the module serves), with a one-hour grace window.
HtmlServeRequest Html(uint32_t age, uint32_t grace = 3600, uint32_t cap = 0) {
  HtmlServeRequest r;
  r.mode = HtmlCacheMode::kServeCachedHtml;
  r.scope = HtmlServeScope::kAll;
  r.fresh_only = true;
  r.now_seconds = kStoredAt + age;
  r.grace_s = grace;
  r.html_max_lifetime_s = cap;
  return r;
}

HtmlServeRequest Markdown(uint32_t age, uint32_t grace = 3600,
                          uint32_t cap = 0) {
  HtmlServeRequest r = Html(age, grace, cap);
  r.wants_markdown = true;
  return r;
}

// An anonymous entry with a 60-second lifetime whose stored Cache-Control
// was evaluated and says nothing about stale use.
StoredHtmlFacts Entry(uint32_t lifetime = 60) {
  StoredHtmlFacts f;
  f.present = true;
  f.stored_at = kStoredAt;
  f.lifetime_s = lifetime;
  f.variant_present = true;
  f.binding_live = true;
  f.store_v2 = true;
  f.anonymous_recorded = true;
  f.stale_evaluated = true;
  return f;
}

bool Serves(const HtmlServeVerdict& v) {
  return v.action == HtmlServeAction::kServeHtml ||
         v.action == HtmlServeAction::kServeMarkdown;
}

void ExpectGrace(const HtmlServeRequest& r, const StoredHtmlFacts& f,
                 uint32_t stale_s) {
  const HtmlServeVerdict v = ClassifyHtmlForServe(r, f);
  EXPECT_TRUE(Serves(v)) << HtmlServeReasonName(v.reason);
  EXPECT_EQ(HtmlServeReasonName(v.reason), "stale_grace");
  EXPECT_TRUE(v.stale);
  EXPECT_EQ(v.stale_s, stale_s);
}

void ExpectFresh(const HtmlServeRequest& r, const StoredHtmlFacts& f) {
  const HtmlServeVerdict v = ClassifyHtmlForServe(r, f);
  EXPECT_TRUE(Serves(v)) << HtmlServeReasonName(v.reason);
  EXPECT_EQ(HtmlServeReasonName(v.reason), "fresh");
  EXPECT_FALSE(v.stale);
  EXPECT_EQ(v.stale_s, 0u);
}

void ExpectNotServed(const HtmlServeRequest& r, const StoredHtmlFacts& f,
                     std::string_view reason) {
  const HtmlServeVerdict v = ClassifyHtmlForServe(r, f);
  EXPECT_FALSE(Serves(v));
  EXPECT_FALSE(v.stale);
  EXPECT_EQ(HtmlServeReasonName(v.reason), reason);
}

// ---- boundaries ----------------------------------------------------------

TEST(HtmlCacheGraceTest, HtmlBoundariesAtLifetimeAndWindowEnd) {
  ExpectFresh(Html(59), Entry());
  ExpectGrace(Html(60), Entry(), 0);
  ExpectGrace(Html(61), Entry(), 1);
  ExpectGrace(Html(60 + 3599), Entry(), 3599);
  ExpectNotServed(Html(60 + 3600), Entry(), "stale");
  ExpectNotServed(Html(60 + 3601), Entry(), "stale");
}

TEST(HtmlCacheGraceTest, CapIsAHardCeilingForGrace) {
  // L = 60 < C = 300: grace runs up to the cap, not to L + G.
  ExpectGrace(Html(299, 3600, 300), Entry(), 239);
  ExpectNotServed(Html(300, 3600, 300), Entry(), "stale");
  ExpectNotServed(Html(301, 3600, 300), Entry(), "stale");
  // C <= L: grace adds nothing; the cap refuses as before.
  ExpectFresh(Html(299, 3600, 300), Entry(600));
  ExpectNotServed(Html(300, 3600, 300), Entry(600), "capped");
  ExpectNotServed(Html(700, 3600, 300), Entry(600), "stale");
}

TEST(HtmlCacheGraceTest, WindowIsBoundedByADay) {
  const HtmlServeRequest r = Html(60 + 86399, 200000);
  ExpectGrace(r, Entry(), 86399);
  ExpectNotServed(Html(60 + 86400, 200000), Entry(), "stale");
  EXPECT_EQ(HtmlGraceWindowSeconds(r, Entry()), kHtmlMaxGraceSeconds);
}

TEST(HtmlCacheGraceTest, ValidationStepStillServesStaleInWindow) {
  // Without fresh-only, a stale entry inside the window is served rather
  // than validated; outside it, it is validated as before.
  HtmlServeRequest r = Html(100);
  r.fresh_only = false;
  ExpectGrace(r, Entry(), 40);
  r.now_seconds = kStoredAt + 60 + 3600;
  const HtmlServeVerdict v = ClassifyHtmlForServe(r, Entry());
  EXPECT_EQ(v.action, HtmlServeAction::kValidate);
}

// ---- the vetoes ------------------------------------------------------------

TEST(HtmlCacheGraceTest, VetoANotEvaluated) {
  StoredHtmlFacts f = Entry();
  f.stale_evaluated = false;
  ExpectNotServed(Html(100), f, "stale");
  EXPECT_EQ(HtmlGraceWindowSeconds(Html(100), f), 0u);
}

TEST(HtmlCacheGraceTest, VetoBClientMaxAgeOrMinFresh) {
  // RFC 9111 sections 5.2.1.1 and 5.2.1.3.  max-age=7200 on L = 60 at age
  // 100: the entry is younger than the client's limit, but it is stale, and
  // a client limit turns grace off.
  HtmlServeRequest r = Html(100);
  ApplyHtmlRequestCacheControl("max-age=7200", &r);
  ExpectNotServed(r, Entry(), "stale");
  HtmlServeRequest m = Html(100);
  ApplyHtmlRequestCacheControl("min-fresh=1", &m);
  ExpectNotServed(m, Entry(), "stale");
  // max-stale stays ignored: it neither grants nor removes grace.
  HtmlServeRequest s = Html(100);
  ApplyHtmlRequestCacheControl("max-stale=0", &s);
  ExpectGrace(s, Entry(), 40);
}

TEST(HtmlCacheGraceTest, VetoCBlockingCookieUnderExplicitPublic) {
  HtmlServeRequest r = Html(100);
  r.has_cookie = true;
  r.explicit_public = true;
  StoredHtmlFacts f = Entry();
  f.explicit_shared = true;
  ExpectFresh(Html(10), f);  // control: no cookie, fresh
  r.now_seconds = kStoredAt + 10;
  ExpectFresh(r, f);  // a cookie request is still served fresh
  r.now_seconds = kStoredAt + 100;
  ExpectNotServed(r, f, "stale");
}

TEST(HtmlCacheGraceTest, VetoDNeedsValidation) {
  StoredHtmlFacts f = Entry();
  f.needs_validation = true;
  ExpectNotServed(Html(100), f, "needs_validation");
  ExpectNotServed(Html(100), Entry(0), "stale");
}

TEST(HtmlCacheGraceTest, VetoEMustOrProxyRevalidate) {
  StoredHtmlFacts f = Entry();
  f.no_stale = true;
  ExpectNotServed(Html(100), f, "stale");
}

TEST(HtmlCacheGraceTest, VetoFSMaxageWithoutOriginSwr) {
  StoredHtmlFacts f = Entry();
  f.s_maxage = true;
  ExpectNotServed(Html(100), f, "stale");
  f.origin_swr_present = true;
  f.origin_swr_s = 120;
  ExpectGrace(Html(100), f, 40);
  ExpectNotServed(Html(180), f, "stale");
}

TEST(HtmlCacheGraceTest, VetoGMalformedOrConflictingSwrIsZero) {
  for (std::vector<std::string_view> lines :
       {std::vector<std::string_view>{"max-age=60, stale-while-revalidate=x"},
        std::vector<std::string_view>{"stale-while-revalidate=5",
                                      "stale-while-revalidate=6"},
        std::vector<std::string_view>{"stale-while-revalidate"},
        std::vector<std::string_view>{"stale-while-revalidate=-1"},
        std::vector<std::string_view>{
            "stale-while-revalidate=x, stale-while-revalidate=5"}}) {
    const HtmlStaleDirectives d = ParseHtmlStaleDirectives(lines);
    EXPECT_TRUE(d.swr_present) << lines.front();
    EXPECT_EQ(d.swr_s, 0u) << lines.front();
    StoredHtmlFacts f = Entry();
    f.origin_swr_present = d.swr_present;
    f.origin_swr_s = d.swr_s;
    ExpectNotServed(Html(100), f, "stale");
  }
  // The same value twice is one value.
  const std::vector<std::string_view> same = {"stale-while-revalidate=5",
                                              "Stale-While-Revalidate=\"5\""};
  const HtmlStaleDirectives d = ParseHtmlStaleDirectives(same);
  EXPECT_TRUE(d.swr_present);
  EXPECT_EQ(d.swr_s, 5u);
}

TEST(HtmlCacheGraceTest, VetoGUnterminatedQuoteHidesNoShorterWindow) {
  // The unbalanced quote swallows the origin's stale-while-revalidate=30;
  // the operator's hour must not apply in its place.
  for (std::vector<std::string_view> lines :
       {std::vector<std::string_view>{
            "max-age=60, no-cache=\"x, stale-while-revalidate=30"},
        std::vector<std::string_view>{"max-age=60, community=\"x",
                                      "stale-while-revalidate=30"},
        std::vector<std::string_view>{"max-age=60, a=\"b\\"}}) {
    const HtmlStaleDirectives d = ParseHtmlStaleDirectives(lines);
    EXPECT_TRUE(d.swr_present) << lines.front();
    EXPECT_EQ(d.swr_s, 0u) << lines.front();
    EXPECT_TRUE(d.sie_present) << lines.front();
    EXPECT_EQ(d.sie_s, 0u) << lines.front();
    StoredHtmlFacts f = Entry();
    f.origin_swr_present = d.swr_present;
    f.origin_swr_s = d.swr_s;
    ExpectNotServed(Html(100), f, "stale");
  }
  // A balanced quote is not affected.
  const std::vector<std::string_view> balanced = {
      "max-age=60, community=\"x, y\", stale-while-revalidate=30"};
  const HtmlStaleDirectives d = ParseHtmlStaleDirectives(balanced);
  EXPECT_TRUE(d.swr_present);
  EXPECT_EQ(d.swr_s, 30u);
  EXPECT_FALSE(d.sie_present);
}

TEST(HtmlCacheGraceTest, VetoHNoGraceConfigured) {
  ExpectNotServed(Html(100, 0), Entry(), "stale");
}

TEST(HtmlCacheGraceTest, OriginSwrBoundsTheWindowAndZeroTurnsItOff) {
  StoredHtmlFacts f = Entry();
  f.origin_swr_present = true;
  f.origin_swr_s = 30;
  ExpectGrace(Html(89), f, 29);
  ExpectNotServed(Html(90), f, "stale");
  f.origin_swr_s = 0;
  ExpectNotServed(Html(60), f, "stale");
}

TEST(HtmlCacheGraceTest, ParserReadsTheDirectivesAndIgnoresQuotedCommas) {
  const std::vector<std::string_view> lines = {
      "public, s-maxage=60",
      "no-cache=\"a, stale-while-revalidate=9, must-revalidate\"",
      "Proxy-Revalidate, stale-if-error=300"};
  const HtmlStaleDirectives d = ParseHtmlStaleDirectives(lines);
  EXPECT_TRUE(d.s_maxage);
  EXPECT_TRUE(d.proxy_revalidate);
  EXPECT_FALSE(d.must_revalidate);
  EXPECT_FALSE(d.swr_present);
  EXPECT_TRUE(d.sie_present);
  EXPECT_EQ(d.sie_s, 300u);
  const HtmlStaleDirectives none = ParseHtmlStaleDirectives({});
  EXPECT_FALSE(none.swr_present || none.sie_present || none.s_maxage ||
               none.must_revalidate || none.proxy_revalidate);
}

// ---- earlier and later rules still apply ---------------------------------

TEST(HtmlCacheGraceTest, RefusalsBeforeFreshnessStillApply) {
  StoredHtmlFacts f = Entry();
  f.purged = true;
  ExpectNotServed(Html(100), f, "purged");
  HtmlServeRequest r = Html(100);
  r.cache_control_no_cache = true;
  r.has_cache_control = true;
  ExpectNotServed(r, Entry(), "client_no_cache");
  HtmlServeRequest agents = Html(100);
  agents.scope = HtmlServeScope::kAgents;
  ExpectNotServed(agents, Entry(), "scope");
}

TEST(HtmlCacheGraceTest, ConditionalAndNoTransformStillFallThrough) {
  HtmlServeRequest r = Html(100);
  r.conditional = true;
  ExpectNotServed(r, Entry(), "conditional");
  HtmlServeRequest n = Html(100);
  n.request_no_transform = true;
  ExpectNotServed(n, Entry(), "no_transform");
}

// ---- Markdown --------------------------------------------------------------

TEST(HtmlCacheGraceTest, MarkdownGraceInsideRenderLifetime) {
  StoredHtmlFacts f = Entry();
  f.render_ttl_s = 600;  // render_ttl < L + G
  ExpectGrace(Markdown(100), f, 40);
  ExpectGrace(Markdown(599), f, 539);
  ExpectNotServed(Markdown(600), f, "parent_stale");
}

TEST(HtmlCacheGraceTest, MarkdownGraceStopsAtTheCap) {
  // A fresh copy ignores the cap; a grace serve does not (G1).
  StoredHtmlFacts f = Entry(600);
  ExpectFresh(Markdown(500, 3600, 300), f);
  StoredHtmlFacts g = Entry();
  ExpectGrace(Markdown(299, 3600, 300), g, 239);
  ExpectNotServed(Markdown(300, 3600, 300), g, "parent_stale");
}

TEST(HtmlCacheGraceTest, BindingStaleBeatsGrace) {
  StoredHtmlFacts f = Entry();
  f.binding_live = false;
  ExpectNotServed(Markdown(100), f, "binding_stale");
  StoredHtmlFacts w = Entry();
  w.withheld = true;
  ExpectNotServed(Markdown(100), w, "withheld");
}

TEST(HtmlCacheGraceTest, MarkdownCodingStillApplies) {
  HtmlServeRequest r = Markdown(100);
  r.no_acceptable_coding = true;
  ExpectNotServed(r, Entry(), "no_acceptable_encoding");
}

// ---- the two properties --------------------------------------------------

// Random inputs over the fields the serve rules read.
struct Sample {
  HtmlServeRequest request;
  StoredHtmlFacts facts;
};

Sample RandomSample(std::mt19937* rng) {
  auto bit = [&] { return ((*rng)() & 1) != 0; };
  auto pick = [&](std::initializer_list<uint32_t> values) {
    return *(values.begin() + (*rng)() % values.size());
  };
  Sample s;
  HtmlServeRequest& r = s.request;
  r.mode = static_cast<HtmlCacheMode>((*rng)() % 4);
  r.wants_markdown = bit();
  r.method_cacheable = ((*rng)() % 8) != 0;
  r.has_range = ((*rng)() % 8) == 0;
  r.has_origin = ((*rng)() % 8) == 0;
  r.has_authorization = ((*rng)() % 8) == 0;
  r.has_cookie = ((*rng)() % 4) == 0;
  r.cache_control_no_cache = ((*rng)() % 8) == 0;
  r.max_age =
      ((*rng)() % 4) == 0 ? static_cast<int64_t>(pick({0, 30, 7200})) : -1;
  r.min_fresh =
      ((*rng)() % 4) == 0 ? static_cast<int64_t>(pick({0, 10, 7200})) : -1;
  r.request_no_transform = ((*rng)() % 8) == 0;
  r.now_seconds = kStoredAt + pick({0, 1, 59, 60, 61, 100, 299, 300, 301, 599,
                                    600, 3659, 3660, 86460, 90000});
  r.scope = bit() ? HtmlServeScope::kAll : HtmlServeScope::kAgents;
  r.agent_class = static_cast<uint8_t>((*rng)() % 5);
  r.html_max_lifetime_s = pick({0, 0, 60, 300, 600});
  r.fresh_only = bit();
  r.html_fallback = bit();
  r.conditional = ((*rng)() % 8) == 0;
  r.explicit_public = bit();
  r.markdown_coding = static_cast<MarkdownCoding>((*rng)() % 3);
  r.identity_ok = bit();
  r.no_acceptable_coding = ((*rng)() % 8) == 0;
  r.grace_s = pick({0, 1, 30, 3600, 100000});
  StoredHtmlFacts& f = s.facts;
  f.present = ((*rng)() % 16) != 0;
  f.stored_at = kStoredAt;
  f.age_at_store = pick({0, 0, 5, 40});
  f.lifetime_s = pick({0, 1, 60, 300, 600});
  f.needs_validation = ((*rng)() % 8) == 0;
  f.explicit_shared = bit();
  f.purged = ((*rng)() % 16) == 0;
  f.validated_this_request = ((*rng)() % 4) == 0;
  f.variant_present = ((*rng)() % 8) != 0;
  f.binding_live = ((*rng)() % 8) != 0;
  f.render_ttl_s = pick({30, 300, 86400});
  f.no_transform = ((*rng)() % 8) == 0;
  f.withheld = ((*rng)() % 8) == 0;
  f.store_v2 = ((*rng)() % 16) != 0;
  f.anonymous_recorded = ((*rng)() % 8) != 0;
  f.gzip_copy_bound = bit();
  f.brotli_copy_bound = bit();
  f.stale_evaluated = ((*rng)() % 4) != 0;
  f.no_stale = ((*rng)() % 8) == 0;
  f.s_maxage = ((*rng)() % 4) == 0;
  f.origin_swr_present = ((*rng)() % 4) == 0;
  f.origin_swr_s = f.origin_swr_present ? pick({0, 30, 3600}) : 0;
  return s;
}

// (a) With no grace window the verdict is the 1.17 verdict.
TEST(HtmlCacheGraceTest, PropertyNoGraceEqualsThe117Verdict) {
  std::mt19937 rng(1088);
  for (int i = 0; i < 200000; ++i) {
    Sample s = RandomSample(&rng);
    s.request.grace_s = 0;
    const HtmlServeVerdict now = ClassifyHtmlForServe(s.request, s.facts);
    const HtmlServeVerdict then =
        fuzz::LegacyClassifyHtmlForServe117(s.request, s.facts);
    ASSERT_EQ(now.action, then.action) << i;
    ASSERT_EQ(now.reason, then.reason) << i;
    ASSERT_EQ(now.enforce, then.enforce) << i;
    ASSERT_EQ(now.age_s, then.age_s) << i;
    ASSERT_EQ(now.markdown_coding, then.markdown_coding) << i;
    ASSERT_FALSE(now.stale) << i;
  }
}

// (b) A stale serve never reaches a request a fresh entry would refuse: the
// same input with the entry's age at 0 serves too, with the same action.
TEST(HtmlCacheGraceTest, PropertyStaleServeImpliesFreshServe) {
  std::mt19937 rng(1066);
  int stale_serves = 0;
  for (int i = 0; i < 400000; ++i) {
    const Sample s = RandomSample(&rng);
    const HtmlServeVerdict v = ClassifyHtmlForServe(s.request, s.facts);
    if (!v.stale) continue;
    ++stale_serves;
    ASSERT_TRUE(Serves(v)) << i;
    StoredHtmlFacts young = s.facts;
    young.stored_at = s.request.now_seconds;
    young.age_at_store = 0;
    const HtmlServeVerdict y = ClassifyHtmlForServe(s.request, young);
    ASSERT_EQ(y.action, v.action) << i;
    ASSERT_FALSE(y.stale) << i;
  }
  EXPECT_GT(stale_serves, 100);  // the sampler reaches the window
}

TEST(HtmlCacheGraceTest, FuzzSeedsStillPassTheOracles) {
  for (const std::string& seed : fuzz::HtmlCachePolicyFuzzSeeds()) {
    fuzz::HtmlCachePolicyFuzzOne(seed);
  }
}

}  // namespace
}  // namespace pagespeed
