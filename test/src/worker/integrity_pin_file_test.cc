// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "src/worker/integrity_pin_file.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "gtest/gtest.h"
#include "test/test_util/temp_dir.h"

namespace pagespeed {
namespace {

class IntegrityPinSetTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dir_ = pagespeed::test::MakeTempDir();
    path_ = IntegrityPinFilePath(dir_ + "/cache.dat");
    Restart();
  }
  void TearDown() override { std::filesystem::remove_all(dir_); }

  void Restart(size_t max_entries = 10, size_t max_per_site = 1000) {
    set_ = std::make_unique<IntegrityPinSet>(max_entries, max_per_site);
    EXPECT_TRUE(set_->Open(path_));
  }
  bool Add(const std::string& key, const std::string& site = "site") {
    const bool added = set_->Add(key, site);
    if (added) {
      EXPECT_TRUE(set_->Store(key, site));
    }
    EXPECT_TRUE(set_->StoreSites());
    return added;
  }
  size_t PinnedSites() { return set_->Status().sites.size(); }
  // "site reason", for the sites pinned since the last call.
  std::vector<std::string> NewlyPinned() {
    std::vector<std::string> sites;
    for (const IntegritySitePin& pin : set_->TakeNewlyPinnedSites()) {
      sites.push_back(pin.site + ' ' + IntegritySitePinReasonName(pin.reason));
    }
    return sites;
  }
  bool Has(const std::string& key, const std::string& site = "site") {
    return set_->Contains(key, site);
  }
  static std::string Key(int i) { return "/" + std::to_string(i) + ".js"; }
  size_t Lines() {
    std::ifstream file(path_);
    size_t lines = 0;
    for (std::string line; std::getline(file, line);) ++lines;
    return lines;
  }

  using Names = std::vector<std::string>;
  std::string dir_;
  std::string path_;
  std::unique_ptr<IntegrityPinSet> set_;
};

TEST_F(IntegrityPinSetTest, KeysOutliveARestart) {
  const Names keys = {"/a.js|x|http", "/a\nb\r.js|x|http",
                      "/" + std::string(100000, 'a')};
  for (const std::string& key : keys) {
    EXPECT_TRUE(Add(key));
    EXPECT_FALSE(Add(key));
  }
  // An optimized copy may be left of this one.
  EXPECT_TRUE(set_->Add("/not-stored.js", "site"));
  EXPECT_TRUE(Has("/not-stored.js"));
  Restart();
  for (const std::string& key : keys) EXPECT_TRUE(Has(key));
  EXPECT_FALSE(Has("/not-stored.js"));
  EXPECT_FALSE(Has("/other.js"));
  EXPECT_FALSE(Has(keys[0], "other site"));
  EXPECT_GT(1000u, std::filesystem::file_size(path_));
}

// A page with an optimized copy is not scanned again, so the set cannot know
// that a file is out of use: whatever else is added, it stays protected.
TEST_F(IntegrityPinSetTest, AFullSetProtectsWhatItKnew) {
  Add("/stable.js", "stable");
  for (int i = 0; i < 40; ++i) {
    Add(Key(i), "busy");
    if (i % 7 == 0) Restart();
    EXPECT_TRUE(Has("/stable.js", "stable")) << i;
    for (int j = 0; j <= i; ++j) {
      EXPECT_TRUE(Has(Key(j), "busy")) << i << ' ' << j;
    }
  }
  // Only the site with the most names is left alone as a whole.
  EXPECT_EQ(1u, PinnedSites());
  EXPECT_TRUE(Has("/any.js", "busy"));
  EXPECT_FALSE(Has("/any.js", "stable"));
  EXPECT_TRUE(Add("/new.js", "stable"));
  EXPECT_FALSE(Has("/any.js", "stable"));
}

TEST_F(IntegrityPinSetTest, TheLargestSiteMakesRoomForAnother) {
  for (int i = 0; i < 7; ++i) Add(Key(i), "large");
  for (int i = 0; i < 3; ++i) Add(Key(i), "small");
  EXPECT_EQ(Names(), NewlyPinned());
  EXPECT_TRUE(Add("/new.js", "small"));
  EXPECT_EQ(Names{"large list_full"}, NewlyPinned());
  EXPECT_EQ(Names(), NewlyPinned());
  for (int restart = 0; restart < 2; ++restart) {
    EXPECT_TRUE(Has("/any.js", "large"));
    EXPECT_TRUE(Has("/new.js", "small"));
    EXPECT_FALSE(Has("/any.js", "small"));
    Restart();
  }
}

TEST_F(IntegrityPinSetTest, WithMoreSitesThanFitAllArePinned) {
  for (int i = 0; i < 10; ++i) Add("/a.js", "site" + std::to_string(i));
  EXPECT_FALSE(Has("/any.js", "site0"));
  Add("/a.js", "site10");
  EXPECT_EQ(Names{"* list_full"}, NewlyPinned());
  for (int restart = 0; restart < 2; ++restart) {
    EXPECT_TRUE(Has("/a.js", "site0"));
    EXPECT_TRUE(Has("/any.js", "another site"));
    EXPECT_FALSE(set_->PinSite("site0"));
    EXPECT_EQ(1u, PinnedSites());
    Restart();
    EXPECT_EQ(2u, Lines());
  }
}

TEST_F(IntegrityPinSetTest, ASiteThatFillsItselfPinsOnlyItself) {
  Restart(10, 4);
  for (int i = 0; i < 4; ++i) Add(Key(i), "a");
  for (int i = 0; i < 2; ++i) Add(Key(i), "b");
  for (int i = 0; i < 20; ++i) Add(Key(i), "filled");
  EXPECT_EQ(Names{"filled many_files"}, NewlyPinned());
  for (int restart = 0; restart < 2; ++restart) {
    EXPECT_FALSE(Has("/any.js", "a"));
    EXPECT_FALSE(Has("/any.js", "b"));
    EXPECT_TRUE(Has(Key(3), "a"));
    for (int i = 0; i < 20; ++i) EXPECT_TRUE(Has(Key(i), "filled")) << i;
    const IntegrityPinStatus status = set_->Status();
    EXPECT_EQ(6u, status.files);
    EXPECT_EQ(10u, status.max_files);
    EXPECT_EQ(4u, status.max_files_per_site);
    EXPECT_EQ(1u, status.sites.size());
    Restart(10, 4);
  }
}

TEST_F(IntegrityPinSetTest, KeysTellTheHost) {
  EXPECT_NE(IntegrityPinKey("/a.js", ""), IntegrityPinKey("/a.js", "a.test"));
  EXPECT_NE(IntegrityPinKey("/a.js", "a.test"),
            IntegrityPinKey("/a.js", "b.test"));
}

TEST_F(IntegrityPinSetTest, PinSite) {
  EXPECT_TRUE(Add("/a.js"));
  EXPECT_TRUE(set_->PinSite("site"));
  EXPECT_FALSE(set_->PinSite("site"));
  EXPECT_FALSE(Add("/a.js"));
  EXPECT_EQ(Names{"site import_map_too_long"}, NewlyPinned());
  const int64_t since = set_->Status().sites.at(0).since;
  EXPECT_LT(1700000000, since);
  Restart();
  EXPECT_EQ(since, set_->Status().sites.at(0).since);
  EXPECT_EQ(IntegritySitePinReason::kImportMap,
            set_->Status().sites.at(0).reason);
  EXPECT_TRUE(Has("/any.js"));
  EXPECT_FALSE(Has("/any.js", "other site"));
  EXPECT_EQ(2u, Lines());
}

// A smaller set than the file was made with.
TEST_F(IntegrityPinSetTest, AFileThatIsTooLargeLosesNothing) {
  Restart(100);
  for (int i = 0; i < 60; ++i) Add(Key(i), "large");
  for (int i = 0; i < 5; ++i) Add(Key(i), "small");
  Restart(10);
  EXPECT_EQ(1u, PinnedSites());
  for (int i = 0; i < 60; ++i) EXPECT_TRUE(Has(Key(i), "large")) << i;
  for (int i = 0; i < 5; ++i) EXPECT_TRUE(Has(Key(i), "small")) << i;
  EXPECT_FALSE(Has("/any.js", "small"));
}

TEST_F(IntegrityPinSetTest, WhatIsNotUnderstoodIsDropped) {
  Add("/a.js");
  for (const char* tail : {"k 0123",
                           "junk\nk  \ns x\n"
                           "s a\ns a 1\ns a x f\ns a 1 ff\ns  1 f\n"
                           "k aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa b c\n"
                           "k aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"}) {
    std::ofstream(path_, std::ios::binary | std::ios::app) << tail;
    Restart();
    EXPECT_EQ(2u, Lines());
    EXPECT_EQ(0u, PinnedSites());
    EXPECT_TRUE(Has("/a.js"));
  }
  std::ofstream(path_, std::ios::binary | std::ios::trunc) << "# another\n";
  Restart();
  EXPECT_FALSE(Has("/a.js"));
  EXPECT_EQ(1u, Lines());
}

TEST_F(IntegrityPinSetTest, WithoutAFileTheKeysAreInMemory) {
  IntegrityPinSet set(10, 10);
  EXPECT_FALSE(set.Open(dir_ + "/missing/file.conf"));
  EXPECT_TRUE(set.Add("/a.js", "site"));
  EXPECT_TRUE(set.Store("/a.js", "site"));
  EXPECT_TRUE(set.Contains("/a.js", "site"));
}

TEST_F(IntegrityPinSetTest, SeveralThreads) {
  Restart(2500);
  std::vector<std::thread> threads;
  threads.reserve(4);
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([this, t] {
      const std::string site = "site" + std::to_string(t);
      for (int i = 0; i < 500 * (t + 1); ++i) {
        Add(Key(i), site);
        EXPECT_TRUE(Has(Key(i), site));
        EXPECT_TRUE(Has(Key(0), site));
      }
    });
  }
  for (std::thread& thread : threads) thread.join();
  Restart(2500);
  for (int t = 0; t < 4; ++t) {
    for (int i = 0; i < 500 * (t + 1); ++i) {
      EXPECT_TRUE(Has(Key(i), "site" + std::to_string(t))) << t << ' ' << i;
    }
  }
  EXPECT_FALSE(Has("/any.js", "another site"));
}

}  // namespace
}  // namespace pagespeed
