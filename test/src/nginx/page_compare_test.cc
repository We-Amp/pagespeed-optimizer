// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "src/nginx/page_compare.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "lib/classify/alternate_metadata.h"
#include "sha256.hpp"

namespace pagespeed {
namespace {

using AM = AlternateMetadata;
using Plan = PageCompareTable::Plan;
using Append = HeldPage::AppendResult;

std::span<const unsigned char> Bytes(std::string_view s) {
  return {reinterpret_cast<const unsigned char*>(s.data()), s.size()};
}

PageHash HashOf(std::string_view s) {
  return cyclone::crypto::SHA256::hash(std::as_bytes(Bytes(s)));
}

AM Copy(const PageHash& hash) {
  AM copy;
  copy.flags = AM::kFlagWorkerProcessed | AM::kFlagHeadersClassified;
  copy.origin_html_hash = hash;
  return copy;
}

TEST(CopyMadeFromTest, AllBytesOfTheHashCount) {
  const PageHash hash = HashOf("page");
  EXPECT_TRUE(CopyMadeFrom(Copy(hash), hash));
  for (const size_t i : {size_t{0}, size_t{8}, size_t{31}}) {
    PageHash other = hash;
    other[i] ^= std::byte{1};
    EXPECT_FALSE(CopyMadeFrom(Copy(other), hash)) << i;
  }
}

TEST(CopyMadeFromTest, OnlyTheWorkersWorkWithAHashOfItsOwn) {
  const PageHash hash = HashOf("page");
  AM unmarked = Copy(hash);
  unmarked.flags = AM::kFlagHeadersClassified;
  EXPECT_FALSE(CopyMadeFrom(unmarked, hash));
  EXPECT_FALSE(CopyMadeFrom(Copy(PageHash{}), PageHash{}));
}

TEST(SameHeadersTest, EveryFieldCounts) {
  AM stored = Copy({});
  stored.flags |= AM::kFlagHeadersSidecarRequired;
  stored.origin_content_type = "text/html; charset=utf-8";
  stored.origin_cc_flags = AM::kCCOriginHeaderPresent | AM::kCCOriginNoCache;
  const std::string block = "x-robots-tag: noindex";
  const AnswerHeaders answer{.content_type = "text/html; charset=utf-8",
                             .cc_flags = stored.origin_cc_flags,
                             .header_block = block};
  EXPECT_TRUE(SameHeaders(stored, block, answer));

  AnswerHeaders other = answer;
  other.content_type = "text/html";
  EXPECT_FALSE(SameHeaders(stored, block, other));
  other = answer;
  other.cc_flags = 0;
  EXPECT_FALSE(SameHeaders(stored, block, other));
  other = answer;
  other.max_age = 1;
  EXPECT_FALSE(SameHeaders(stored, block, other));
  other = answer;
  other.s_maxage = 1;
  EXPECT_FALSE(SameHeaders(stored, block, other));
  // A header changed, taken away, added.
  other = answer;
  other.header_block = "x-robots-tag: nofollow";
  EXPECT_FALSE(SameHeaders(stored, block, other));
  other.header_block = {};
  EXPECT_FALSE(SameHeaders(stored, block, other));
  AM without = stored;
  without.flags &= static_cast<uint8_t>(~AM::kFlagHeadersSidecarRequired);
  EXPECT_FALSE(SameHeaders(without, std::nullopt, answer));
  EXPECT_TRUE(SameHeaders(without, std::nullopt, other));
}

TEST(SameHeadersTest, AnEntryThatCannotTellIsNotTheSame) {
  AM stored = Copy({});
  EXPECT_TRUE(SameHeaders(stored, std::nullopt, {}));
  AM other = stored;
  other.flags = AM::kFlagWorkerProcessed;  // its headers were not looked at
  EXPECT_FALSE(SameHeaders(other, std::nullopt, {}));
  other = stored;
  other.flags |= AM::kFlagHeadersSidecarRequired;  // its block is gone
  EXPECT_FALSE(SameHeaders(other, std::nullopt, {}));
  other = stored;
  other.flags |= AM::kFlagOriginVariesAccept;
  EXPECT_FALSE(SameHeaders(other, std::nullopt, {}));
  other = stored;
  other.origin_etag = "x";
  EXPECT_FALSE(SameHeaders(other, std::nullopt, {}));
  other = stored;
  other.origin_last_modified = 1;
  EXPECT_FALSE(SameHeaders(other, std::nullopt, {}));
}

TEST(HeldPageTest, KeepsAndHashesPiecesOfAnySize) {
  std::string page;
  for (int i = 0; i < 40000; ++i) page += static_cast<char>(i * 7);
  for (const size_t step : {size_t{1}, size_t{63}, size_t{4096}, page.size()}) {
    HeldBytesBudget budget;
    {
      HeldPage held(&budget);
      for (size_t at = 0; at < page.size(); at += step) {
        ASSERT_EQ(held.Append(Bytes(std::string_view(page).substr(at, step))),
                  Append::kOk);
      }
      EXPECT_EQ(held.bytes(), page);
      EXPECT_EQ(held.Finish(), HashOf(page));
      EXPECT_EQ(budget.held(), held.capacity());
    }
    EXPECT_EQ(budget.held(), 0u);
  }
}

TEST(HeldPageTest, ALargePageIsLetGoWithWhatWasHeld) {
  HeldBytesBudget budget;
  HeldPage held(&budget);
  const std::string most(kMaxHeldPageBytes, 'a');
  EXPECT_EQ(held.Reserve(kMaxHeldPageBytes + 1), Append::kTooLarge);
  EXPECT_EQ(held.Append(Bytes(most)), Append::kOk);
  EXPECT_EQ(held.Append(Bytes("b")), Append::kTooLarge);
  EXPECT_EQ(held.bytes(), most);
}

TEST(HeldPageTest, AllPagesTogetherStayWithinTheBudget) {
  HeldBytesBudget budget;
  std::vector<std::unique_ptr<HeldPage>> pages;
  const std::string piece(100 * 1024, 'a');
  bool refused = false;
  for (int i = 0; i < 1000; ++i) {
    pages.push_back(std::make_unique<HeldPage>(&budget));
    const Append result = pages.back()->Append(Bytes(piece));
    refused = refused || result == Append::kOverBudget;
    size_t capacity = 0;
    for (const auto& page : pages) capacity += page->capacity();
    ASSERT_EQ(budget.held(), capacity);
    ASSERT_LE(budget.held(), HeldBytesBudget::kMaxBytes);
  }
  EXPECT_TRUE(refused);
  pages.clear();
  EXPECT_EQ(budget.held(), 0u);
  HeldPage held(&budget);
  EXPECT_EQ(held.Append(Bytes(piece)), Append::kOk);
}

TEST(PageCompareTableTest, TimedOnceThenHeld) {
  PageCompareTable table;
  EXPECT_EQ(table.PlanFor("a", 100), Plan::kLearn);
  EXPECT_FALSE(table.OnAnswer("a", 100, 50, HashOf("1")));
  EXPECT_EQ(table.PlanFor("a", 100), Plan::kHold);
  EXPECT_TRUE(table.OnAnswer("a", 101, 51, HashOf("1")));
  EXPECT_EQ(table.PlanFor("a", 101), Plan::kSlow);
  EXPECT_FALSE(table.OnAnswer("a", 102, 5, std::nullopt));
  EXPECT_EQ(table.PlanFor("a", 102), Plan::kHold);
  EXPECT_FALSE(table.OnAnswer("a", 103, 5, HashOf("1")));
  EXPECT_EQ(table.PlanFor("b", 100), Plan::kLearn);
}

TEST(PageCompareTableTest, APageThatAlwaysDiffersIsStopped) {
  PageCompareTable table;
  for (int i = 0; i < 4; ++i) {
    EXPECT_EQ(table.PlanFor("a", 100), i == 0 ? Plan::kLearn : Plan::kHold);
    EXPECT_FALSE(table.OnAnswer("a", 100, 1, HashOf(std::to_string(i))));
  }
  EXPECT_EQ(table.PlanFor("a", 100), Plan::kStopped);
  // Asking does not count, and the stop ends.
  EXPECT_EQ(table.PlanFor("a", 99 + PageCompareTable::kStopSeconds),
            Plan::kStopped);
  EXPECT_EQ(table.PlanFor("a", 100 + PageCompareTable::kStopSeconds),
            Plan::kHold);
}

TEST(PageCompareTableTest, OnlyASentCopyStartsTheCountsAgain) {
  PageCompareTable table;
  table.OnAnswer("a", 1, 1, HashOf("1"));
  // Two versions in turn, each twice: equal pairs do not reset the count.
  EXPECT_FALSE(table.OnAnswer("a", 1, 1, HashOf("2")));
  EXPECT_TRUE(table.OnAnswer("a", 1, 1, HashOf("2")));
  EXPECT_FALSE(table.OnAnswer("a", 1, 1, HashOf("1")));
  EXPECT_TRUE(table.OnAnswer("a", 1, 1, HashOf("1")));
  EXPECT_FALSE(table.OnAnswer("a", 1, 1, HashOf("2")));
  EXPECT_EQ(table.PlanFor("a", 1), Plan::kStopped);

  table.OnAnswer("b", 1, 1, HashOf("1"));
  for (int i = 0; i < 10; ++i) {
    table.OnAnswer("b", 1, 1, HashOf("2"));
    table.OnAnswer("b", 1, 1, HashOf("1"));
    table.OnCopySent("b");
  }
  EXPECT_EQ(table.PlanFor("b", 1), Plan::kHold);
}

TEST(PageCompareTableTest, ACopySentForTheLastDifferingAnswerEndsTheStop) {
  PageCompareTable table;
  for (int i = 0; i < 4; ++i) {
    table.OnAnswer("a", 1, 1, HashOf(std::to_string(i)));
  }
  EXPECT_EQ(table.PlanFor("a", 1), Plan::kStopped);
  table.OnCopySent("a");
  EXPECT_EQ(table.PlanFor("a", 1), Plan::kHold);
}

TEST(PageCompareTableTest, RefreshesWithoutACopyAreCounted) {
  PageCompareTable table;
  for (uint32_t i = 0; i < PageCompareTable::kMaxRefreshes; ++i) {
    EXPECT_TRUE(table.AllowRefresh("a", 1));
  }
  EXPECT_FALSE(table.AllowRefresh("a", 1));
  EXPECT_EQ(table.PlanFor("a", 1), Plan::kStopped);
  EXPECT_TRUE(table.AllowRefresh("b", 1));
  table.OnCopySent("b");
  for (uint32_t i = 0; i < PageCompareTable::kMaxRefreshes; ++i) {
    EXPECT_TRUE(table.AllowRefresh("b", 1));
  }
}

TEST(PageCompareTableTest, AsksAgainForACopyAndThenStops) {
  PageCompareTable table;
  int asked = 0;
  int64_t now = 1000;
  for (; table.PlanFor("a", now) != Plan::kStopped; ++now) {
    ASSERT_LT(now, 2000);
    asked += table.OnNoCopy("a", now) ? 1 : 0;
  }
  EXPECT_EQ(asked, 3);
  EXPECT_EQ(now, 1001 + PageCompareTable::kCopyWaitSeconds);

  // A copy ends the wait.
  EXPECT_FALSE(table.OnNoCopy("b", 1000));
  table.OnCopySent("b");
  EXPECT_FALSE(table.OnNoCopy("b", 2000));
  EXPECT_EQ(table.PlanFor("b", 2000), Plan::kHold);
}

TEST(PageCompareTableTest, TheOldestGoes) {
  PageCompareTable table;
  for (size_t i = 0; i < PageCompareTable::kMaxUrls; ++i) {
    table.OnAnswer(std::to_string(i), 1, 1, HashOf("1"));
  }
  table.OnAnswer("0", 1, 1, HashOf("1"));
  table.OnAnswer("new", 1, 1, HashOf("1"));
  EXPECT_EQ(table.size(), PageCompareTable::kMaxUrls);
  EXPECT_EQ(table.PlanFor("0", 1), Plan::kHold);
  EXPECT_EQ(table.PlanFor("1", 1), Plan::kLearn);
  EXPECT_EQ(table.PlanFor("new", 1), Plan::kHold);
}

}  // namespace
}  // namespace pagespeed
