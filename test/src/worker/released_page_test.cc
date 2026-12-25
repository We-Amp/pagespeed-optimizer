// Copyright (c) 2026 We-Amp B.V.
// SPDX-License-Identifier: Apache-2.0

#include "src/worker/released_page.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>

#include "gtest/gtest.h"
#include "lib/cache/cache.h"
#include "lib/cache/freshness.h"
#include "lib/classify/alternate_id.h"
#include "lib/classify/alternate_metadata.h"
#include "lib/classify/capability_mask.h"
#include "lib/classify/content_type.h"
#include "test/test_util/temp_dir.h"

namespace pagespeed {
namespace {

using AM = AlternateMetadata;
constexpr uint16_t kHdr = AM::kCCOriginHeaderPresent;
constexpr auto kMarkdown = static_cast<AlternateId>(SentinelId::kAgentMarkdown);

AlternateMetadata Page(uint16_t cc, uint32_t max_age, uint32_t s_maxage = 0) {
  AlternateMetadata m;
  m.full_mask = CapabilityMask().Encode();
  m.content_type = ContentType::kHtml;
  m.origin_cc_flags = cc;
  m.origin_max_age = max_age;
  m.origin_s_maxage = s_maxage;
  return m;
}

TEST(PageReleasedTest, OnlyWithALifetimeThatTheOriginStated) {
  EXPECT_TRUE(PageReleased(Page(kHdr, 60)));
  EXPECT_TRUE(PageReleased(Page(kHdr | AM::kCCOriginSMaxagePresent, 0, 60)));
  EXPECT_FALSE(PageReleased(Page(0, 0)));
  EXPECT_FALSE(PageReleased(Page(0, 60)));
  EXPECT_FALSE(PageReleased(Page(kHdr, 0)));
  EXPECT_FALSE(PageReleased(Page(kHdr | AM::kCCOriginSMaxagePresent, 60, 0)));
  EXPECT_FALSE(PageReleased(Page(kHdr | AM::kCCOriginNoCache, 60)));
  EXPECT_FALSE(PageReleased(Page(kHdr | AM::kCCOriginPrivate, 60)));
  EXPECT_FALSE(PageReleased(Page(kHdr | AM::kCCOriginNoStore, 60)));
}

TEST(PageReleasedTest, OrWithTheLifetimeOfTheConfiguration) {
  AlternateMetadata page = Page(0, 0);
  page.SetOperatorLifetime(60);
  EXPECT_TRUE(PageReleased(page));
  page.SetOperatorLifetime(0);
  EXPECT_FALSE(PageReleased(page));

  // The origin said something: the configuration has no say.
  for (const uint16_t cc :
       {kHdr, static_cast<uint16_t>(kHdr | AM::kCCOriginNoCache),
        static_cast<uint16_t>(kHdr | AM::kCCOriginPrivate),
        static_cast<uint16_t>(kHdr | AM::kCCOriginSMaxagePresent)}) {
    AlternateMetadata stated = Page(cc, 0);
    stated.SetOperatorLifetime(60);
    EXPECT_FALSE(PageReleased(stated)) << cc;
    EXPECT_EQ(stated.origin_s_maxage, 0u) << cc;
    EXPECT_EQ(stated.OperatorLifetime(), 0u) << cc;
  }
}

// The note is for the worker only: the front end goes by its own setting.
TEST(PageReleasedTest, TheNoteGivesNoFreshness) {
  AlternateMetadata page = Page(0, 0);
  page.cache_inserted_at = 1000;
  page.SetOperatorLifetime(60);
  FreshnessInput input;
  input.now_seconds = 1001;
  input.cache_inserted_at = page.cache_inserted_at;
  input.origin_max_age = page.origin_max_age;
  input.origin_s_maxage = page.origin_s_maxage;
  input.origin_cc_flags = page.origin_cc_flags;
  input.content_type = ContentType::kHtml;
  input.is_shared_cache = true;
  FreshnessConfig config;
  EXPECT_EQ(EvaluateFreshness(input, config).verdict,
            FreshnessVerdict::kRevalidate);
  config.html_max_age = 60;
  EXPECT_NE(EvaluateFreshness(input, config).verdict,
            FreshnessVerdict::kRevalidate);
}

class StoredContentReleasedTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dir_ = test::MakeTempDir();
    std::filesystem::create_directories(dir_);
    PageSpeedCacheConfig config;
    config.volume_path = (dir_ / "cache.vol").string();
    config.volume_size = static_cast<uint64_t>(16 * 1024 * 1024);
    config.ram_cache_size = 0;
    auto cache = PageSpeedCache::Create(config);
    ASSERT_TRUE(cache.has_value());
    cache_ = std::move(*cache);
  }
  void TearDown() override {
    cache_.reset();
    std::filesystem::remove_all(dir_);
  }

  template <typename Handle>
  static void Fill(Handle handle, const std::string& body) {
    ASSERT_TRUE(handle.has_value());
    ASSERT_TRUE(handle->write_sync(std::as_bytes(std::span(body))).has_value());
    ASSERT_TRUE(handle->close_sync().has_value());
  }
  void Record(const AlternateMetadata& meta) {
    const std::string body = "<html>page</html>";
    Fill(cache_->WriteAlternate(
             "/p", "a.test", "https",
             MaskToAlternateId(static_cast<uint8_t>(meta.full_mask & 0xFF)),
             body.size(), meta),
         body);
  }
  void RecordMarkdown() {
    AlternateMetadata meta;
    meta.full_mask = kMarkdown;
    const std::string body = "# Title";
    Fill(cache_->WriteAgentAlternate("/p", "a.test", "https", body.size(), meta,
                                     ""),
         body);
  }
  std::optional<std::string> Markdown() {
    return ReadReleasedMarkdown(*cache_, "/p", "a.test", "https", "");
  }

  std::filesystem::path dir_;
  std::unique_ptr<PageSpeedCache> cache_;
};

TEST_F(StoredContentReleasedTest, MarkdownFollowsTheRecordedPage) {
  RecordMarkdown();
  EXPECT_FALSE(Markdown().has_value()) << "no recorded page";
  Record(Page(0, 0));
  EXPECT_FALSE(Markdown().has_value()) << "page without a lifetime";
  Record(Page(kHdr | AM::kCCOriginNoCache, 0));
  EXPECT_FALSE(Markdown().has_value()) << "no-cache page";
  Record(Page(kHdr, 60));
  EXPECT_EQ(Markdown().value_or(""), "# Title");
}

TEST_F(StoredContentReleasedTest, FilesAndTheSiteIndexAreNotPages) {
  AlternateMetadata css = Page(0, 0);
  css.content_type = ContentType::kCss;
  EXPECT_TRUE(StoredContentReleased(*cache_, "/a.css", "a.test", "https", "",
                                    0x08, css));
  EXPECT_TRUE(StoredContentReleased(
      *cache_, "/llms.txt", "a.test", "https", "",
      static_cast<AlternateId>(SentinelId::kLlmsTxt), AlternateMetadata()));
  EXPECT_FALSE(StoredContentReleased(*cache_, "/p", "a.test", "https", "", 0x08,
                                     Page(0, 0)));
}

}  // namespace
}  // namespace pagespeed
