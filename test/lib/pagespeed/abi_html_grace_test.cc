// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

// The PS_API 1.18 grace window through the C API: the stale fields the two
// block-taking facts fillers set (and the plain one never sets), the verdict's
// serve_flags and stale_s, and old and new callers mixed, which always serve
// fresh entries only.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "lib/cache/cache.h"
#include "lib/classify/alternate_id.h"
#include "lib/classify/alternate_metadata.h"
#include "lib/pagespeed/pagespeed.h"
#include "sha256.hpp"
#include "test/test_util/temp_dir.h"

namespace {

const std::string kSite(PS_SITE_ID_CHARS, 'a');
constexpr char kHost[] = "example.com";
constexpr char kScheme[] = "https";
constexpr char kPage[] = "<html><body><h1>Grace</h1></body></html>";
constexpr char kPlain[] = "# Grace\n\nThe Markdown copy.\n";
constexpr uint64_t kStamp = 7;

using Hash = std::array<std::byte, 32>;

Hash Sha(std::string_view s) {
  return cyclone::crypto::SHA256::hash(std::as_bytes(std::span(s)));
}

// The 1.17 sizes: a caller built before this release.
constexpr size_t kRequest117 = offsetof(ps_html_serve_request_t, grace_s);
constexpr size_t kFacts117 = offsetof(ps_html_stored_facts_t, origin_swr_s);
constexpr size_t kVerdict117 = offsetof(ps_html_serve_verdict_t, serve_flags);

class AbiHtmlGraceTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dir_ = pagespeed::test::MakeTempDir();
    path_ = dir_ + "/cache.vol";
    ps_cache_config_t config;
    ps_cache_config_init(&config);
    config.volume_path = path_.c_str();
    config.volume_size = static_cast<uint64_t>(10 * 1024 * 1024);
    ASSERT_EQ(ps_cache_open(&config, &cache_), PS_OK);
    pagespeed::PageSpeedCacheConfig cpp_config;
    cpp_config.volume_path = path_;
    cpp_config.volume_size = config.volume_size;
    cpp_config.ram_cache_size = 0;
    auto cpp = pagespeed::PageSpeedCache::Create(cpp_config);
    ASSERT_TRUE(cpp.has_value());
    writer_ = std::move(*cpp);
    now_ = static_cast<uint32_t>(std::time(nullptr));
  }

  void TearDown() override {
    writer_.reset();
    ps_cache_close(cache_);
    std::filesystem::remove_all(dir_);
  }

  static bool Fill(
      std::expected<pagespeed::WriteResult, cyclone::CacheError> wh,
      std::string_view bytes) {
    if (!wh.has_value()) return false;
    if (!bytes.empty() &&
        !wh->write_sync(std::as_bytes(std::span(bytes))).has_value()) {
      return false;
    }
    return wh->close_sync().has_value();
  }

  // An anonymous page with a 60-second lifetime, stored `age` seconds ago,
  // with its Markdown copy, as the module and the optimizer write them.
  void StorePage(uint32_t age,
                 uint16_t cc_flags = PS_CC_ORIGIN_HEADER_PRESENT) {
    pagespeed::AlternateMetadata meta;
    meta.full_mask = PS_SENTINEL_ORIGINAL;
    meta.content_type = pagespeed::ContentType::kHtml;
    meta.origin_content_type = "text/html";
    meta.flags = PS_FLAG_HEADERS_CLASSIFIED | PS_FLAG_HTML_STORE_V2 |
                 PS_FLAG_ANONYMOUS_RECORDED;
    meta.origin_max_age = 60;
    meta.origin_cc_flags = cc_flags;
    meta.cache_inserted_at = now_ - age;
    meta.origin_html_hash = Sha(kPage);
    ASSERT_TRUE(
        Fill(writer_->WriteOriginalAlternate(url_.c_str(), kHost, kScheme,
                                             std::strlen(kPage), meta, kSite),
             kPage));
    pagespeed::AlternateMetadata copy;
    copy.full_mask = 0x7C;
    copy.content_type = pagespeed::ContentType::kOther;
    copy.origin_content_type = "text/markdown";
    copy.flags = PS_FLAG_WORKER_PROCESSED;
    copy.origin_html_hash = Sha(kPage);
    copy.render_source_hash = Sha(kPlain);
    ASSERT_TRUE(
        Fill(writer_->WriteAgentAlternate(url_.c_str(), kHost, kScheme,
                                          std::strlen(kPlain), copy, kSite),
             kPlain));
  }

  // The format-3 header block, carrying `cache_control` verbatim.
  void StoreBlock(const char* cache_control) {
    const Hash pairing = Sha(kPage);
    ps_sidecar_write_params_t sp{};
    sp.struct_size = sizeof(sp);
    sp.url = url_.c_str();
    sp.hostname = kHost;
    sp.scheme = kScheme;
    sp.site = kSite.c_str();
    sp.origin_html_hash = reinterpret_cast<const uint8_t*>(pairing.data());
    sp.policy_stamp = kStamp;
    sp.write_flags = PS_SIDECAR_WRITE_POLICY_BLOCK;
    const char* names[] = {"Content-Type", "Cache-Control"};
    const char* values[] = {"text/html", cache_control};
    int verdict = -1;
    int stored = 0;
    ASSERT_EQ(ps_cache_write_headers_sidecar_site(cache_, &sp, names, values, 2,
                                                  &verdict, &stored),
              PS_OK);
    ASSERT_EQ(stored, 1);
  }

  ps_read_result_t* Read(uint8_t id) {
    ps_read_result_t* r = nullptr;
    if (ps_cache_read_alternate_site(cache_, url_.c_str(), kHost, kScheme,
                                     kSite.c_str(), id, &r) != PS_OK) {
      return nullptr;
    }
    return r;
  }

  // Which filler fills the facts.
  enum class Filler : uint8_t {
    kPlain,
    kEx,
    kExNullBlock,
    kCoded,
    kCodedNullBlock
  };

  ps_html_stored_facts_t Facts(Filler filler,
                               size_t size = sizeof(ps_html_stored_facts_t)) {
    ps_read_result_t* original = Read(PS_SENTINEL_ORIGINAL);
    ps_read_result_t* plain = Read(0x7C);
    EXPECT_NE(original, nullptr);
    ps_header_block_t* block = nullptr;
    if (ps_headers_sidecar_read(cache_, url_.c_str(), kHost, kScheme,
                                kSite.c_str(), &block) != PS_OK) {
      block = nullptr;
    }
    ps_html_stored_facts_t facts{};
    std::memset(&facts, 0xAB, sizeof(facts));  // past `size` stays untouched
    facts.struct_size = size;
    int rc = -1;
    switch (filler) {
      case Filler::kPlain:
        rc = ps_html_stored_facts_from_reads(original, plain, nullptr, 1,
                                             &facts);
        break;
      case Filler::kEx:
      case Filler::kExNullBlock:
        rc = ps_html_stored_facts_from_reads_ex(
            original, plain, nullptr, 1,
            filler == Filler::kEx ? block : nullptr, &facts);
        break;
      case Filler::kCoded:
      case Filler::kCodedNullBlock:
        rc = ps_html_stored_facts_from_reads_coded(
            original, plain, nullptr, 1,
            filler == Filler::kCoded ? block : nullptr, nullptr,
            PS_MARKDOWN_ENCODING_IDENTITY, &facts);
        break;
    }
    EXPECT_EQ(rc, 0);
    ps_header_block_free(block);
    ps_read_free(plain);
    ps_read_free(original);
    return facts;
  }

  ps_html_serve_request_t Request(bool markdown, uint32_t grace = 3600) const {
    ps_html_serve_request_t r{};
    r.struct_size = sizeof(r);
    r.mode = PS_HTML_CACHE_SERVE_CACHED_HTML;
    r.method = "GET";
    r.accept = markdown ? "text/markdown" : "text/html";
    r.now_seconds = now_;
    r.request_flags = PS_HTML_SERVE_REQUEST_FRESH_ONLY;
    r.serve_scope = PS_HTML_SERVE_SCOPE_ALL;
    r.policy_stamp = kStamp;
    r.grace_s = grace;
    return r;
  }

  static ps_html_serve_verdict_t Classify(
      const ps_html_serve_request_t& r, const ps_html_stored_facts_t& f,
      size_t verdict_size = sizeof(ps_html_serve_verdict_t)) {
    ps_html_serve_verdict_t v{};
    v.struct_size = verdict_size;
    EXPECT_EQ(ps_html_serve_classify(&r, &f, &v), 0);
    return v;
  }

  static std::string Reason(const ps_html_serve_verdict_t& v) {
    const char* name = ps_html_serve_reason_name(v.reason);
    return name == nullptr ? "<none>" : name;
  }

  std::string dir_;
  std::string path_;
  std::string url_ = "/grace.html";
  ps_cache_t* cache_ = nullptr;
  std::unique_ptr<pagespeed::PageSpeedCache> writer_;
  uint32_t now_ = 0;
};

TEST_F(AbiHtmlGraceTest, ReasonNamesAreAppended) {
  EXPECT_STREQ(ps_html_serve_reason_name(27), "no_acceptable_encoding");
  EXPECT_STREQ(ps_html_serve_reason_name(28), "stale_grace");
  EXPECT_STREQ(ps_html_serve_reason_name(29), "stale_if_error");
  EXPECT_EQ(ps_html_serve_reason_name(30), nullptr);
}

TEST_F(AbiHtmlGraceTest, BlockFillersSetTheStaleFields) {
  StorePage(100);
  StoreBlock("max-age=60, stale-while-revalidate=600, stale-if-error=86400");
  for (Filler filler : {Filler::kEx, Filler::kCoded}) {
    const ps_html_stored_facts_t f = Facts(filler);
    EXPECT_EQ(f.stale_flags, PS_HTML_STALE_EVALUATED |
                                 PS_HTML_STALE_ORIGIN_SWR |
                                 PS_HTML_STALE_ORIGIN_SIE);
    EXPECT_EQ(f.origin_swr_s, 600u);
    EXPECT_EQ(f.origin_sie_s, 86400u);
    EXPECT_EQ(f.reserved_1_18, 0u);
    EXPECT_EQ(f.entry_policy_stamp, kStamp);
  }
}

TEST_F(AbiHtmlGraceTest, EvaluatedIsAbsentWithoutABlock) {
  StorePage(100);
  StoreBlock("max-age=60");
  for (Filler filler :
       {Filler::kPlain, Filler::kExNullBlock, Filler::kCodedNullBlock}) {
    ps_html_stored_facts_t f = Facts(filler);
    EXPECT_EQ(f.stale_flags, 0u);
    EXPECT_EQ(f.origin_swr_s, 0u);
    // Without the block the stamp is not read either; match it so the
    // verdict is about freshness, not about the record.
    f.entry_policy_stamp = kStamp;
    const ps_html_serve_verdict_t v = Classify(Request(false), f);
    EXPECT_EQ(v.action, PS_HTML_SERVE_ACTION_FALL_THROUGH);
    EXPECT_EQ(Reason(v), "stale");
    EXPECT_EQ(v.serve_flags, 0u);
  }
}

TEST_F(AbiHtmlGraceTest, StaleServeCarriesFlagAndStaleness) {
  StorePage(100);
  StoreBlock("max-age=60");
  const ps_html_stored_facts_t f = Facts(Filler::kEx);
  EXPECT_EQ(f.stale_flags, PS_HTML_STALE_EVALUATED);
  const ps_html_serve_verdict_t v = Classify(Request(false), f);
  EXPECT_EQ(v.action, PS_HTML_SERVE_ACTION_SERVE_HTML);
  EXPECT_EQ(Reason(v), "stale_grace");
  EXPECT_EQ(v.serve_flags, PS_HTML_SERVE_FLAG_STALE);
  EXPECT_GE(v.stale_s, 40u);
  EXPECT_EQ(v.age_s, 60u + v.stale_s);
  // Without grace the same entry is stale, as in 1.17.
  const ps_html_serve_verdict_t off = Classify(Request(false, 0), f);
  EXPECT_EQ(off.action, PS_HTML_SERVE_ACTION_FALL_THROUGH);
  EXPECT_EQ(Reason(off), "stale");
  EXPECT_EQ(off.serve_flags, 0u);
  EXPECT_EQ(off.stale_s, 0u);
}

TEST_F(AbiHtmlGraceTest, StoredVetoesReachTheVerdict) {
  struct Row {
    const char* cache_control;
    uint16_t cc_flags;
    uint32_t want_flags;
  };
  const Row rows[] = {
      {"max-age=60, must-revalidate",
       PS_CC_ORIGIN_HEADER_PRESENT | PS_CC_ORIGIN_MUST_REVALIDATE,
       PS_HTML_STALE_EVALUATED | PS_HTML_STALE_NO_STALE},
      {"max-age=60, proxy-revalidate",
       PS_CC_ORIGIN_HEADER_PRESENT | PS_CC_ORIGIN_PROXY_REVALIDATE,
       PS_HTML_STALE_EVALUATED | PS_HTML_STALE_NO_STALE},
      {"public, s-maxage=60",
       PS_CC_ORIGIN_HEADER_PRESENT | PS_CC_ORIGIN_PUBLIC |
           PS_CC_ORIGIN_S_MAXAGE_PRESENT,
       PS_HTML_STALE_EVALUATED | PS_HTML_STALE_SMAXAGE},
      {"max-age=60, stale-while-revalidate=0", PS_CC_ORIGIN_HEADER_PRESENT,
       PS_HTML_STALE_EVALUATED | PS_HTML_STALE_ORIGIN_SWR},
      {"max-age=60, stale-while-revalidate=soon", PS_CC_ORIGIN_HEADER_PRESENT,
       PS_HTML_STALE_EVALUATED | PS_HTML_STALE_ORIGIN_SWR},
  };
  int n = 0;
  for (const Row& row : rows) {
    url_ = "/grace-" + std::to_string(++n) + ".html";
    StorePage(100, row.cc_flags);
    StoreBlock(row.cache_control);
    const ps_html_stored_facts_t f = Facts(Filler::kEx);
    EXPECT_EQ(f.stale_flags, row.want_flags) << row.cache_control;
    EXPECT_EQ(f.origin_swr_s, 0u) << row.cache_control;
    const ps_html_serve_verdict_t v = Classify(Request(false), f);
    EXPECT_EQ(v.action, PS_HTML_SERVE_ACTION_FALL_THROUGH) << row.cache_control;
    EXPECT_EQ(v.serve_flags, 0u) << row.cache_control;
  }
  // s-maxage with an origin stale-while-revalidate beside it may serve.
  url_ = "/grace-swr.html";
  StorePage(100, PS_CC_ORIGIN_HEADER_PRESENT | PS_CC_ORIGIN_PUBLIC |
                     PS_CC_ORIGIN_S_MAXAGE_PRESENT);
  StoreBlock("public, s-maxage=60, stale-while-revalidate=120");
  const ps_html_serve_verdict_t v =
      Classify(Request(false), Facts(Filler::kEx));
  EXPECT_EQ(Reason(v), "stale_grace");
}

TEST_F(AbiHtmlGraceTest, SetCookieOnlyNoCacheIsFreshButNeverStale) {
  // `no-cache="Set-Cookie"` (verified): reusable while fresh, but any
  // no-cache keeps the entry out of grace.
  const char* kCc = "max-age=60, no-cache=\"Set-Cookie\"";
  ps_cache_control_t parsed{};
  parsed.struct_size = sizeof(parsed);
  ASSERT_EQ(ps_parse_cache_control(kCc, &parsed), PS_OK);
  const uint16_t verified = parsed.cc_flags;
  ASSERT_NE(verified & PS_CC_ORIGIN_NO_CACHE_VERIFIED, 0u);
  // The parse is accumulating and seeds from the caller's flags: a second
  // call keeps the bit, and a bare line adds the bit that wins.
  ASSERT_EQ(ps_parse_cache_control("public", &parsed), PS_OK);
  EXPECT_NE(parsed.cc_flags & PS_CC_ORIGIN_NO_CACHE_VERIFIED, 0u);
  ASSERT_EQ(ps_parse_cache_control("no-cache", &parsed), PS_OK);
  EXPECT_NE(parsed.cc_flags & PS_CC_ORIGIN_NO_CACHE_BARE, 0u);

  url_ = "/nc-fresh.html";
  StorePage(10, verified);
  StoreBlock(kCc);
  {
    ps_read_result_t* r = Read(PS_SENTINEL_ORIGINAL);
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(ps_read_origin_cc_flags(r), verified);
    ps_read_free(r);
  }
  const ps_html_stored_facts_t fresh = Facts(Filler::kEx);
  EXPECT_EQ(fresh.flags & PS_HTML_FACTS_NEEDS_VALIDATION, 0u);
  EXPECT_NE(fresh.stale_flags & PS_HTML_STALE_NO_STALE, 0u);
  const ps_html_serve_verdict_t v = Classify(Request(false), fresh);
  EXPECT_EQ(v.action, PS_HTML_SERVE_ACTION_SERVE_HTML);
  EXPECT_EQ(Reason(v), "fresh");

  url_ = "/nc-stale.html";
  StorePage(100, verified);
  StoreBlock(kCc);
  const ps_html_stored_facts_t stale = Facts(Filler::kEx);
  EXPECT_NE(stale.stale_flags & PS_HTML_STALE_NO_STALE, 0u);
  const ps_html_serve_verdict_t s = Classify(Request(false), stale);
  EXPECT_EQ(s.action, PS_HTML_SERVE_ACTION_FALL_THROUGH);
  EXPECT_EQ(s.serve_flags, 0u);

  // An entry stored before the Verified bit existed still validates.
  url_ = "/nc-legacy.html";
  StorePage(10, PS_CC_ORIGIN_HEADER_PRESENT | PS_CC_ORIGIN_NO_CACHE |
                    PS_CC_ORIGIN_NO_CACHE_QUALIFIED);
  StoreBlock(kCc);
  const ps_html_stored_facts_t legacy = Facts(Filler::kEx);
  EXPECT_NE(legacy.flags & PS_HTML_FACTS_NEEDS_VALIDATION, 0u);
  EXPECT_NE(Classify(Request(false), legacy).action,
            PS_HTML_SERVE_ACTION_SERVE_HTML);
}

TEST_F(AbiHtmlGraceTest, OldAndNewCallersMixedServeFreshOnly) {
  StorePage(100);
  StoreBlock("max-age=60");
  const ps_html_stored_facts_t full = Facts(Filler::kEx);
  // A 1.17 facts struct: the filler writes nothing past it, and the
  // classifier reads it as not evaluated.
  ps_html_stored_facts_t old_facts = Facts(Filler::kEx, kFacts117);
  EXPECT_EQ(old_facts.stale_flags, 0xABABABABu);
  EXPECT_EQ(Reason(Classify(Request(false), old_facts)), "stale");
  // A 1.17 request: no grace_s.
  ps_html_serve_request_t old_request = Request(false);
  old_request.struct_size = kRequest117;
  EXPECT_EQ(Reason(Classify(old_request, full)), "stale");
  // A 1.17 verdict cannot say "stale", so it is never given a stale serve.
  const ps_html_serve_verdict_t old_verdict =
      Classify(Request(false), full, kVerdict117);
  EXPECT_EQ(old_verdict.action, PS_HTML_SERVE_ACTION_FALL_THROUGH);
  EXPECT_EQ(Reason(old_verdict), "stale");
  // All three at 1.18.
  EXPECT_EQ(Reason(Classify(Request(false), full)), "stale_grace");
}

TEST_F(AbiHtmlGraceTest, StaleMarkdownStillAnswers304) {
  StorePage(100);
  StoreBlock("max-age=60");
  const ps_html_stored_facts_t f = Facts(Filler::kCoded);
  ps_html_serve_request_t r = Request(true);
  const ps_html_serve_verdict_t first = Classify(r, f);
  ASSERT_EQ(first.action, PS_HTML_SERVE_ACTION_SERVE_MARKDOWN);
  EXPECT_EQ(Reason(first), "stale_grace");
  ASSERT_NE(first.etag[0], '\0');
  const std::string tag = first.etag;
  r.if_none_match = tag.c_str();
  const ps_html_serve_verdict_t again = Classify(r, f);
  EXPECT_EQ(again.action, PS_HTML_SERVE_ACTION_SERVE_MARKDOWN);
  EXPECT_EQ(again.not_modified, 1);
  EXPECT_EQ(again.serve_flags, PS_HTML_SERVE_FLAG_STALE);
}

TEST_F(AbiHtmlGraceTest, MarkdownGraceStopsAtTheCap) {
  StorePage(100);
  StoreBlock("max-age=60");
  const ps_html_stored_facts_t f = Facts(Filler::kEx);
  ps_html_serve_request_t r = Request(true);
  r.html_max_lifetime_s = 90;  // age is at least 100
  const ps_html_serve_verdict_t v = Classify(r, f);
  EXPECT_EQ(v.action, PS_HTML_SERVE_ACTION_FALL_THROUGH);
  EXPECT_EQ(Reason(v), "parent_stale");
}

TEST_F(AbiHtmlGraceTest, DecisionLineGrammarTakesTheNewNames) {
  const char* keys[] = {"mode", "action", "reason", "age_s", "origin_status"};
  for (const char* reason : {"stale_grace", "grace_refresh", "removed_stale",
                             "swap_refused", "error_page", "stale_if_error"}) {
    const char* values[] = {"serve-cached-html", "served_html", reason, "90",
                            "503"};
    char buf[512];
    size_t len = 0;
    EXPECT_EQ(ps_html_decision_format(keys, values, 5, buf, sizeof(buf), &len),
              0)
        << reason;
  }
  // origin_status is serve-side only and a 3-digit status.
  const char* store_keys[] = {"mode", "origin_status"};
  const char* store_values[] = {"report-only", "503"};
  char buf[256];
  size_t len = 0;
  EXPECT_EQ(ps_html_decision_format(store_keys, store_values, 2, buf,
                                    sizeof(buf), &len),
            -2);
  const char* bad_values[] = {"serve-cached-html", "5030"};
  EXPECT_EQ(ps_html_decision_format(store_keys, bad_values, 2, buf, sizeof(buf),
                                    &len),
            -2);
}

}  // namespace
