// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Image dimensions and script deferral through the worker's HTML pass, by
// default and switched on: a page with an image in the cache and an analysis
// that proposes a script to defer.

// clang-format off
// Keep the fixture header first; see worker_font_preload_test.cc.
#include "test/src/worker/worker_test_fixture.h"
// clang-format on

#include <chrono>
#include <string>
#include <thread>

#include "gtest/gtest.h"
#include "lib/classify/capability_mask.h"
#include "src/browser/optimization_profile.h"
#include "src/browser/template_detector.h"
#include "src/proto/worker_ipc.h"
#include "src/worker/browser_analysis_manager.h"
#include "src/worker/html_scanner.h"
#include "src/worker/worker.h"

namespace pagespeed {
namespace {

constexpr const char* kPageUrl = "/page.html";
constexpr const char* kHost = "example.com";

// The start of a 3x2 PNG: all that reading the dimensions needs.
constexpr char kPngHeader[] =
    "\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\0\x03\0\0\0\x02\x08\x02\0\0\0"
    "\x12\x16\xf1\x4d";

class WorkerOptInFeaturesTest : public WorkerTest {
 protected:
  // The stored variant of the page under `config`.
  std::string Run(const WorkerConfig& config) {
    Worker worker(config, nullptr);
    EXPECT_TRUE(worker.Initialize());
    if (worker.TestBrowserManager() == nullptr) return "";

    // The iframes past the first give the pass a change of its own
    // (loading="lazy"), so a variant is written in every case.
    const std::string html =
        "<html><head><title>T</title></head><body><h1>Hello</h1>"
        "<iframe src=\"/1\"></iframe><iframe src=\"/2\"></iframe>"
        "<img src=\"/a.png\">"
        "<script src=\"https://example.com/lib.js\"></script></body></html>";
    CacheOriginal(worker.cache(), kPageUrl, html, kHost);
    CacheOriginal(worker.cache(), "/a.png",
                  std::string(kPngHeader, sizeof(kPngHeader) - 1), kHost,
                  AlternateMetadata::kFlagAnonymousRecorded);

    HtmlScanner scanner;
    const HtmlScanResult scan = scanner.Scan(kPageUrl, html, "https", kHost);
    EXPECT_TRUE(scan.success);
    OptimizationProfile profile;
    profile.template_hash_hex = "seeded";
    profile.analyzed_url = kPageUrl;
    profile.defer_safe_scripts = {"https://example.com/lib.js"};
    profile.created_at = 0;
    profile.expires_at = 0;
    worker.TestBrowserManager()->TestStoreProfile(
        TemplateDetector::HashStructure(scan), profile);

    std::thread worker_thread([&worker]() { worker.Run(); });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CacheNotification notification;
    notification.url = kPageUrl;
    notification.hostname = kHost;
    notification.scheme = "https";
    notification.content_type = ContentType::kHtml;
    notification.capability_mask = 0;
    SendNotification(notification);

    std::string variant;
    for (int i = 0; i < 80 * kSanitizerBudgetScale && variant.empty(); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      variant = ReadVariant(worker.cache(), kPageUrl, CapabilityMask::Decode(0),
                            kHost);
    }
    deferral_passes_ = worker.stats().policy_script_deferral_enabled.load();
    worker.Shutdown();
    worker_thread.join();
    return variant;
  }

  uint64_t deferral_passes_ = 0;
};

TEST_F(WorkerOptInFeaturesTest, ImagesGetNoDimensionsByDefault) {
  const std::string variant = Run(BrowserProfileConfig());
  ASSERT_NE(variant.find("loading=\"lazy\""), std::string::npos) << variant;
  EXPECT_EQ(variant.find("width="), std::string::npos) << variant;
  EXPECT_EQ(variant.find("height="), std::string::npos) << variant;
}

TEST_F(WorkerOptInFeaturesTest, ImagesGetDimensionsWhenSwitchedOn) {
  WorkerConfig config = BrowserProfileConfig();
  config.enable_image_dimensions = true;
  const std::string variant = Run(config);
  EXPECT_NE(variant.find("width=\"3\""), std::string::npos) << variant;
  EXPECT_NE(variant.find("height=\"2\""), std::string::npos) << variant;
}

TEST_F(WorkerOptInFeaturesTest, ScriptsAreNotDeferredByDefault) {
  const std::string variant = Run(BrowserProfileConfig());
  ASSERT_NE(variant.find("loading=\"lazy\""), std::string::npos) << variant;
  EXPECT_EQ(variant.find("defer"), std::string::npos) << variant;
  EXPECT_EQ(deferral_passes_, 0u);
}

TEST_F(WorkerOptInFeaturesTest, ScriptsAreDeferredWhenSwitchedOn) {
  WorkerConfig config = BrowserProfileConfig();
  config.enable_script_deferral = true;
  const std::string variant = Run(config);
  EXPECT_NE(variant.find("data-pagespeed-defer"), std::string::npos) << variant;
  EXPECT_EQ(deferral_passes_, 1u);
}

}  // namespace
}  // namespace pagespeed
