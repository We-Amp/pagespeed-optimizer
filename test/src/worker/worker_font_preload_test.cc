// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Font preload (enable_font_preload) through the worker's HTML pass: the
// analysis's candidates from a seeded profile, checked against the page being
// served, emitted into the stored variant.

// clang-format off
// Keep the fixture header first: it preserves the old worker_test.cc include
// order (worker.h before any Windows header), which Windows builds have proven.
// See lib/base/message_handler.h for the FormatMessage macro interaction.
#include "test/src/worker/worker_test_fixture.h"
// clang-format on

#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "gtest/gtest.h"
#include "lib/cache/headers_sidecar.h"
#include "lib/classify/capability_mask.h"
#include "src/browser/optimization_profile.h"
#include "src/browser/template_detector.h"
#include "src/proto/worker_ipc.h"
#include "src/worker/browser_analysis_manager.h"
#include "src/worker/html_scanner.h"
#include "src/worker/worker.h"

namespace pagespeed {
namespace {

constexpr const char* kPageUrl = "/fonts-page.html";
constexpr const char* kHost = "example.com";
constexpr const char* kCssUrl = "http://example.com/site.css";
constexpr const char* kCss =
    "@font-face{font-family:Body;src:url(/f/body.woff2) format(\"woff2\")}"
    "@font-face{font-family:Old;src:url(/f/old.woff) format(\"woff\")}"
    "@font-face{font-family:Tt;src:url(/f/tt.ttf) format(\"truetype\")}"
    "body{font-family:Body,sans-serif}h1{margin:0}";
constexpr const char* kFontUrl = "https://example.com/f/body.woff2";

std::string PageHtml() {
  // The image gives the pass a change of its own (fetchpriority), so a
  // variant is written whether or not a font preload is.
  return "<html><head><meta charset=\"utf-8\"><title>T</title>"
         "<link rel=\"stylesheet\" href=\"/site.css\"></head>"
         "<body><h1>Hello fonts</h1><img src=\"/hero.png\"></body></html>";
}

class WorkerFontPreloadTest : public WorkerTest {
 protected:
  // The page, and the stylesheet it links, as stored; tests override them.
  std::string page_html_ = PageHtml();
  std::string css_url_ = kCssUrl;
  std::string css_ = kCss;

  // Seeds a profile whose every viewport names `candidates`, runs one HTML
  // notification, and returns the stored variant ("" when the pass changed
  // nothing). `ran`: the HTML pass finished.
  std::string Run(bool enabled, const std::vector<std::string>& candidates,
                  bool* ran, uint64_t* injected, uint64_t* dropped,
                  bool write_headers = true,
                  const std::string& request_host = kHost) {
    WorkerConfig config = BrowserProfileConfig();
    config.enable_font_preload = enabled;
    // The front end may name an alias; the worker stores under its target.
    config.host_aliases = {{"www.example.com", kHost}};
    Worker worker(config, nullptr);
    EXPECT_TRUE(worker.Initialize());
    if (worker.TestBrowserManager() == nullptr) return "";

    const std::string html = page_html_;
    CacheOriginal(worker.cache(), kPageUrl, html, kHost);
    CacheOriginal(worker.cache(), css_url_, css_, kHost);
    if (write_headers) {
      // The page's response headers, as the front end records them: no CSP.
      const HeaderField headers[] = {{"X-Content-Type-Options", "nosniff"}};
      EXPECT_TRUE(worker.cache()
                      ->WriteHeadersSidecar(kPageUrl, kHost, "https", headers)
                      .has_value());
    }

    HtmlScanner scanner;
    const HtmlScanResult scan = scanner.Scan(kPageUrl, html, "https", kHost);
    EXPECT_TRUE(scan.success);
    OptimizationProfile profile;
    profile.template_hash_hex = "seeded";
    profile.analyzed_url = kPageUrl;
    for (ViewportProfile* vp :
         {&profile.mobile, &profile.tablet, &profile.desktop}) {
      for (const std::string& url : candidates) {
        vp->font_preload_candidates.push_back({url, ""});
      }
    }
    profile.created_at = 0;
    profile.expires_at = 0;
    worker.TestBrowserManager()->TestStoreProfile(
        TemplateDetector::HashStructure(scan), profile);

    std::thread worker_thread([&worker]() { worker.Run(); });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    CacheNotification notification;
    notification.url = kPageUrl;
    notification.hostname = request_host;
    notification.scheme = "https";
    notification.content_type = ContentType::kHtml;
    notification.capability_mask = 0;
    SendNotification(notification);

    const CapabilityMask mask = CapabilityMask::Decode(0);
    std::string variant;
    for (int i = 0; i < 80 * kSanitizerBudgetScale; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      variant = ReadVariant(worker.cache(), kPageUrl, mask, kHost);
      // The HTML pass ran: it wrote a variant, or found nothing to change.
      if (!variant.empty() || worker.stats().html_assembly_skipped.load() > 0) {
        break;
      }
    }
    *ran = !variant.empty() || worker.stats().html_assembly_skipped.load() > 0;
    *injected = worker.stats().font_preload_injected.load();
    *dropped = worker.stats().font_preload_dropped.load();
    worker.Shutdown();
    worker_thread.join();
    return variant;
  }
};

TEST_F(WorkerFontPreloadTest, PreloadsACandidateThePageStillUses) {
  bool ran = false;
  uint64_t injected = 0;
  uint64_t dropped = 0;
  const std::string variant = Run(true, {kFontUrl}, &ran, &injected, &dropped);
  ASSERT_TRUE(ran);
  ASSERT_FALSE(variant.empty());
  const std::string link = std::string(
      "<link rel=\"preload\" as=\"font\" type=\"font/woff2\" "
      "crossorigin=\"\" href=\"/f/body.woff2\" "
      "data-pagespeed-hint=\"\">");
  const size_t at = variant.find(link);
  ASSERT_NE(at, std::string::npos) << variant;
  // Before the stylesheet, after the head prelude.
  EXPECT_LT(at, variant.find("href=\"/site.css\"")) << variant;
  EXPECT_GT(at, variant.find("<meta charset")) << variant;
  EXPECT_EQ(injected, 1u);
  EXPECT_EQ(dropped, 0u);
}

// Host aliases share one stored page. The stylesheet names the font
// root-relative, so the preload does too: on the alias host both resolve to
// the alias's own /f/body.woff2, never to the alias target's absolute URL.
TEST_F(WorkerFontPreloadTest, AliasHostGetsARootRelativeHref) {
  bool ran = false;
  uint64_t injected = 0;
  uint64_t dropped = 0;
  const std::string variant =
      Run(true, {kFontUrl}, &ran, &injected, &dropped, /*write_headers=*/true,
          /*request_host=*/"www.example.com");
  ASSERT_TRUE(ran);
  EXPECT_NE(variant.find("as=\"font\" type=\"font/woff2\" crossorigin=\"\" "
                         "href=\"/f/body.woff2\""),
            std::string::npos)
      << variant;
  EXPECT_EQ(variant.find("https://example.com/f/"), std::string::npos)
      << variant;
  EXPECT_EQ(variant.find("www.example.com"), std::string::npos) << variant;
  EXPECT_EQ(injected, 1u);
}

// The profile is shared by every page of a template and outlives a CSS
// deploy: a candidate the current stylesheet no longer names is dropped.
TEST_F(WorkerFontPreloadTest, StaleCandidateIsDropped) {
  bool ran = false;
  uint64_t injected = 0;
  uint64_t dropped = 0;
  const std::string variant =
      Run(true, {"https://example.com/f/old.woff2"}, &ran, &injected, &dropped);
  ASSERT_TRUE(ran);
  EXPECT_EQ(variant.find("as=\"font\""), std::string::npos) << variant;
  EXPECT_EQ(injected, 0u);
  EXPECT_EQ(dropped, 1u);
}

// Off (the default), the variant is byte-identical to the one written for
// the same page with no candidates at all.
TEST_F(WorkerFontPreloadTest, OffIsByteIdenticalToAbsent) {
  EXPECT_FALSE(WorkerConfig().enable_font_preload);
  bool ran = false;
  uint64_t injected = 0;
  uint64_t dropped = 0;
  const std::string absent = Run(false, {}, &ran, &injected, &dropped);
  ASSERT_TRUE(ran);
  ASSERT_FALSE(absent.empty());
  const std::string off = Run(false, {kFontUrl}, &ran, &injected, &dropped);
  ASSERT_TRUE(ran);
  EXPECT_EQ(off, absent);
  EXPECT_EQ(off.find("as=\"font\""), std::string::npos) << off;
  EXPECT_EQ(injected, 0u);
  EXPECT_EQ(dropped, 0u);
}

// Only woff2 is preloaded: candidates naming the page's woff and TrueType
// faces are not emitted.
TEST_F(WorkerFontPreloadTest, NonWoff2CandidatesAreNotEmitted) {
  bool ran = false;
  uint64_t injected = 0;
  uint64_t dropped = 0;
  const std::string variant = Run(
      true, {"https://example.com/f/old.woff", "https://example.com/f/tt.ttf"},
      &ran, &injected, &dropped);
  ASSERT_TRUE(ran);
  EXPECT_EQ(variant.find("as=\"font\""), std::string::npos) << variant;
  EXPECT_EQ(injected, 0u);
  EXPECT_EQ(dropped, 2u);
}

// The page's response headers were not recorded: a header CSP may forbid
// the font, so it is not preloaded.
TEST_F(WorkerFontPreloadTest, UnknownResponseHeadersDropTheCandidate) {
  bool ran = false;
  uint64_t injected = 0;
  uint64_t dropped = 0;
  const std::string variant = Run(true, {kFontUrl}, &ran, &injected, &dropped,
                                  /*write_headers=*/false);
  ASSERT_TRUE(ran);
  EXPECT_EQ(variant.find("as=\"font\""), std::string::npos) << variant;
  EXPECT_EQ(injected, 0u);
  EXPECT_EQ(dropped, 1u);
}

std::string PageLinking(const std::string& sheet_href) {
  return "<html><head><meta charset=\"utf-8\"><title>T</title>"
         "<link rel=\"stylesheet\" href=\"" +
         sheet_href +
         "\"></head>"
         "<body><h1>Hello fonts</h1><img src=\"/hero.png\"></body></html>";
}

// A sheet-relative @font-face source is rebased for the document when the
// stylesheets are combined, so it is preloaded at the path it resolves to
// from the sheet, not from the page.
TEST_F(WorkerFontPreloadTest, SheetRelativeSourceIsPreloadedAtItsResolvedPath) {
  page_html_ = PageLinking("/css/site.css");
  css_url_ = "http://example.com/css/site.css";
  css_ =
      "@font-face{font-family:Body;src:url(fonts/body.woff2) "
      "format(\"woff2\")}body{font-family:Body,sans-serif}";
  bool ran = false;
  uint64_t injected = 0;
  uint64_t dropped = 0;
  const std::string variant =
      Run(true, {"https://example.com/css/fonts/body.woff2"}, &ran, &injected,
          &dropped);
  ASSERT_TRUE(ran);
  EXPECT_NE(variant.find("as=\"font\" type=\"font/woff2\" crossorigin=\"\" "
                         "href=\"/css/fonts/body.woff2\""),
            std::string::npos)
      << variant;
  EXPECT_EQ(variant.find("href=\"fonts/body.woff2\""), std::string::npos)
      << variant;
  EXPECT_EQ(injected, 1u);
  EXPECT_EQ(dropped, 0u);
}

// The same sheet linked by an absolute same-origin URL: the preload names the
// absolute address the sheet's font is fetched from.
TEST_F(WorkerFontPreloadTest, SheetRelativeSourceOfAnAbsoluteSheetLink) {
  page_html_ = PageLinking("https://example.com/css/site.css");
  css_url_ = "https://example.com/css/site.css";
  css_ =
      "@font-face{font-family:Body;src:url(fonts/body.woff2) "
      "format(\"woff2\")}body{font-family:Body,sans-serif}";
  bool ran = false;
  uint64_t injected = 0;
  uint64_t dropped = 0;
  const std::string variant =
      Run(true, {"https://example.com/css/fonts/body.woff2"}, &ran, &injected,
          &dropped);
  ASSERT_TRUE(ran);
  EXPECT_NE(variant.find("as=\"font\" type=\"font/woff2\" crossorigin=\"\" "
                         "href=\"https://example.com/css/fonts/body.woff2\""),
            std::string::npos)
      << variant;
  EXPECT_EQ(injected, 1u);
  EXPECT_EQ(dropped, 0u);
}

// A protocol-relative source in a sheet names another origin. The candidate
// is the same-origin URL a path-relative reading of that source would give,
// so the page's CSS check is what must refuse it: it is not preloaded.
TEST_F(WorkerFontPreloadTest, OffOriginSheetSourceIsNotPreloaded) {
  page_html_ = PageLinking("/css/site.css");
  css_url_ = "http://example.com/css/site.css";
  css_ =
      "@font-face{font-family:Body;src:url(//cdn.example.net/fonts/body.woff2) "
      "format(\"woff2\")}body{font-family:Body,sans-serif}";
  bool ran = false;
  uint64_t injected = 0;
  uint64_t dropped = 0;
  const std::string variant =
      Run(true, {"https://example.com/css/cdn.example.net/fonts/body.woff2"},
          &ran, &injected, &dropped);
  ASSERT_TRUE(ran);
  EXPECT_EQ(variant.find("as=\"font\""), std::string::npos) << variant;
  EXPECT_EQ(injected, 0u);
  EXPECT_EQ(dropped, 1u);
}

}  // namespace
}  // namespace pagespeed
