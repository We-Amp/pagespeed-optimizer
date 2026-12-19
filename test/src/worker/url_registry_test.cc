// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Unit tests for UrlRegistry.

#include "src/worker/url_registry.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "gtest/gtest.h"
#include "src/worker/known_sites.h"

namespace pagespeed {
namespace {

TEST(UrlRegistryTest, EmptyOnConstruction) {
  UrlRegistry reg;
  EXPECT_EQ(reg.size(), 0u);
}

TEST(UrlRegistryTest, RecordAndSize) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 1u);
  reg.Record("/b.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 2u);
}

TEST(UrlRegistryTest, DuplicateRecordDoesNotIncrease) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  reg.Record("/a.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 1u);
}

TEST(UrlRegistryTest, SameUrlDifferentHostnameAreSeparate) {
  UrlRegistry reg;
  reg.Record("/a.html", "alpha.com", "https");
  reg.Record("/a.html", "beta.com", "https");
  EXPECT_EQ(reg.size(), 2u);
}

TEST(UrlRegistryTest, Remove) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  reg.Record("/b.html", "example.com", "https");
  reg.Remove("/a.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 1u);
}

TEST(UrlRegistryTest, RemoveNonexistent) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  reg.Remove("/nonexistent.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 1u);
}

TEST(UrlRegistryTest, ClearAll) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  reg.Record("/b.html", "example.com", "https");
  reg.Record("/c.html", "other.com", "https");

  auto entries = reg.ClearAll();
  EXPECT_EQ(reg.size(), 0u);
  EXPECT_EQ(entries.size(), 3u);
}

TEST(UrlRegistryTest, ClearAllReturnsCorrectEntries) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  auto entries = reg.ClearAll();
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].url, "/a.html");
  EXPECT_EQ(entries[0].hostname, "example.com");
  EXPECT_EQ(entries[0].scheme, "https");
}

TEST(UrlRegistryTest, ListUnfiltered) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  reg.Record("/b.html", "example.com", "https");
  reg.Record("/c.html", "example.com", "https");

  auto page = reg.List(0, 10);
  EXPECT_EQ(page.entries.size(), 3u);
  EXPECT_EQ(page.total, 3u);
  EXPECT_FALSE(page.has_more);
}

TEST(UrlRegistryTest, ListPagination) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  reg.Record("/b.html", "example.com", "https");
  reg.Record("/c.html", "example.com", "https");
  reg.Record("/d.html", "example.com", "https");
  reg.Record("/e.html", "example.com", "https");

  auto page1 = reg.List(0, 2);
  EXPECT_EQ(page1.entries.size(), 2u);
  EXPECT_TRUE(page1.has_more);
  EXPECT_EQ(page1.next_offset, 2u);
  EXPECT_EQ(page1.total, 5u);

  auto page2 = reg.List(page1.next_offset, 2);
  EXPECT_EQ(page2.entries.size(), 2u);
  EXPECT_TRUE(page2.has_more);

  auto page3 = reg.List(page2.next_offset, 2);
  EXPECT_EQ(page3.entries.size(), 1u);
  EXPECT_FALSE(page3.has_more);
}

TEST(UrlRegistryTest, ListBeyondEnd) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");

  auto page = reg.List(100, 10);
  EXPECT_EQ(page.entries.size(), 0u);
  EXPECT_FALSE(page.has_more);
  EXPECT_EQ(page.total, 1u);
}

TEST(UrlRegistryTest, ListFilteredByHostname) {
  UrlRegistry reg;
  reg.Record("/a.html", "alpha.com", "https");
  reg.Record("/b.html", "beta.com", "https");
  reg.Record("/c.html", "alpha.com", "https");
  reg.Record("/d.html", "beta.com", "https");

  auto page = reg.List(0, 10, "alpha.com");
  EXPECT_EQ(page.entries.size(), 2u);
  EXPECT_EQ(page.total, 2u);
  for (const auto& e : page.entries) {
    EXPECT_EQ(e.hostname, "alpha.com");
  }
}

TEST(UrlRegistryTest, ListFilteredPagination) {
  UrlRegistry reg;
  reg.Record("/1.html", "a.com", "https");
  reg.Record("/2.html", "b.com", "https");
  reg.Record("/3.html", "a.com", "https");
  reg.Record("/4.html", "b.com", "https");
  reg.Record("/5.html", "a.com", "https");

  auto page1 = reg.List(0, 2, "a.com");
  EXPECT_EQ(page1.entries.size(), 2u);
  EXPECT_TRUE(page1.has_more);
  EXPECT_EQ(page1.total, 3u);

  auto page2 = reg.List(page1.next_offset, 10, "a.com");
  EXPECT_EQ(page2.entries.size(), 1u);
  EXPECT_FALSE(page2.has_more);
}

TEST(UrlRegistryTest, ListFilteredNoMatch) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");

  auto page = reg.List(0, 10, "nonexistent.com");
  EXPECT_EQ(page.entries.size(), 0u);
  EXPECT_EQ(page.total, 0u);
  EXPECT_FALSE(page.has_more);
}

TEST(UrlRegistryTest, MaxEntriesEviction) {
  UrlRegistry reg(3);
  reg.Record("/a.html", "example.com", "https");
  reg.Record("/b.html", "example.com", "https");
  reg.Record("/c.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 3u);

  // Adding a 4th should evict the oldest (/a.html).
  reg.Record("/d.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 3u);

  // Verify /a.html was evicted.
  auto page = reg.List(0, 10);
  bool found_a = false;
  for (const auto& e : page.entries) {
    if (e.url == "/a.html") found_a = true;
  }
  EXPECT_FALSE(found_a);
}

TEST(UrlRegistryTest, DuplicateRecordMovesToFront) {
  UrlRegistry reg(3);
  reg.Record("/a.html", "example.com", "https");
  reg.Record("/b.html", "example.com", "https");
  reg.Record("/c.html", "example.com", "https");

  // Touch /a.html to move it to front (MRU).
  reg.Record("/a.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 3u);

  // Now add /d.html. Should evict /b.html (now oldest), not /a.html.
  reg.Record("/d.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 3u);

  auto page = reg.List(0, 10);
  bool found_a = false, found_b = false;
  for (const auto& e : page.entries) {
    if (e.url == "/a.html") found_a = true;
    if (e.url == "/b.html") found_b = true;
  }
  EXPECT_TRUE(found_a);
  EXPECT_FALSE(found_b);
}

TEST(UrlRegistryTest, MaxEntriesClampedToOne) {
  UrlRegistry reg(0);  // Should clamp to 1.
  reg.Record("/a.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 1u);
  reg.Record("/b.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 1u);
}

TEST(UrlRegistryTest, ListOrderMostRecentFirst) {
  UrlRegistry reg;
  reg.Record("/old.html", "example.com", "https");
  reg.Record("/new.html", "example.com", "https");

  auto page = reg.List(0, 10);
  ASSERT_EQ(page.entries.size(), 2u);
  // Most recently recorded should be first.
  EXPECT_EQ(page.entries[0].url, "/new.html");
  EXPECT_EQ(page.entries[1].url, "/old.html");
}

// HasHostname normalization: Record() normalizes the hostname before inserting
// into known_hostnames_, so HasHostname() lookups with normalized forms always
// match even when the caller passed a non-normalized hostname to Record().
TEST(UrlRegistryTest, HasHostnameNormalizesOnRecord) {
  UrlRegistry reg;

  // Record with uppercase — should be stored as lowercase.
  reg.Record("/a.html", "Example.COM", "https");
  EXPECT_TRUE(reg.HasHostname("example.com"));

  // Record with trailing dot — should be stripped.
  reg.Record("/b.html", "other.com.", "https");
  EXPECT_TRUE(reg.HasHostname("other.com"));

  // Record with default HTTPS port — should be stripped.
  reg.Record("/c.html", "secure.com:443", "https");
  EXPECT_TRUE(reg.HasHostname("secure.com"));

  // Record with default HTTP port — should be stripped.
  reg.Record("/d.html", "plain.com:80", "http");
  EXPECT_TRUE(reg.HasHostname("plain.com"));

  // Non-default port must be preserved.
  reg.Record("/e.html", "custom.com:8080", "https");
  EXPECT_TRUE(reg.HasHostname("custom.com:8080"));
  EXPECT_FALSE(reg.HasHostname("custom.com"));
}

// SetAlternateCount updates the cached count for a recorded URL, and List()
// returns it (the /v1/cache/urls listing reads this instead of doing a per-row
// cache traversal).  The count defaults to 0 before any refresh.
TEST(UrlRegistryTest, SetAlternateCountUpdatesEntry) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");

  auto page = reg.List(0, 10);
  ASSERT_EQ(page.entries.size(), 1u);
  EXPECT_EQ(page.entries[0].alternate_count, 0u);

  reg.SetAlternateCount("/a.html", "example.com", "https", 5);
  page = reg.List(0, 10);
  ASSERT_EQ(page.entries.size(), 1u);
  EXPECT_EQ(page.entries[0].alternate_count, 5u);

  // Overwrites (not max/merge): a later, smaller count replaces the old one,
  // so the listing reflects alternates shrinking (purge / origin-refresh).
  reg.SetAlternateCount("/a.html", "example.com", "https", 2);
  page = reg.List(0, 10);
  ASSERT_EQ(page.entries.size(), 1u);
  EXPECT_EQ(page.entries[0].alternate_count, 2u);
}

// SetAlternateCount on a URL that is not tracked is a no-op: it must not insert
// an entry (which would resurrect an evicted URL out of LRU order) or crash.
TEST(UrlRegistryTest, SetAlternateCountUnknownUrlIsNoop) {
  UrlRegistry reg;
  reg.SetAlternateCount("/missing.html", "example.com", "https", 7);
  EXPECT_EQ(reg.size(), 0u);

  // A triple that differs only in scheme is a different key and is ignored.
  reg.Record("/a.html", "example.com", "https");
  reg.SetAlternateCount("/a.html", "example.com", "http", 9);
  auto page = reg.List(0, 10);
  ASSERT_EQ(page.entries.size(), 1u);
  EXPECT_EQ(page.entries[0].alternate_count, 0u);
}

// A duplicate Record() (LRU move-to-front) must NOT reset a count already set
// via SetAlternateCount — the count is owned by SetAlternateCount, not Record.
TEST(UrlRegistryTest, DuplicateRecordPreservesAlternateCount) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  reg.SetAlternateCount("/a.html", "example.com", "https", 3);

  reg.Record("/a.html", "example.com", "https");  // duplicate
  auto page = reg.List(0, 10);
  ASSERT_EQ(page.entries.size(), 1u);
  EXPECT_EQ(page.entries[0].alternate_count, 3u);
}

// Eviction drops the entry and its count; SetAlternateCount on the evicted URL
// is then a no-op (does not resurrect it).
TEST(UrlRegistryTest, EvictionDropsAlternateCount) {
  UrlRegistry reg(1);  // capacity 1
  reg.Record("/a.html", "example.com", "https");
  reg.SetAlternateCount("/a.html", "example.com", "https", 4);

  reg.Record("/b.html", "example.com", "https");  // evicts /a.html
  reg.SetAlternateCount("/a.html", "example.com", "https", 99);  // no-op

  auto page = reg.List(0, 10);
  ASSERT_EQ(page.entries.size(), 1u);
  EXPECT_EQ(page.entries[0].url, "/b.html");
  EXPECT_EQ(page.entries[0].alternate_count, 0u);
}

// --- The site dimension -----------------------------------------------------

const std::string kSiteA(64, 'a');
const std::string kSiteB(64, 'b');

TEST(UrlRegistryTest, SameUrlOnTwoSitesAreSeparateEntries) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https", kSiteA);
  reg.Record("/a.html", "example.com", "https", kSiteB);
  reg.Record("/a.html", "example.com", "https");
  EXPECT_EQ(reg.size(), 3u);

  reg.SetAlternateCount("/a.html", "example.com", "https", 7, kSiteA);
  auto a = reg.List(0, 10, {}, kSiteA);
  ASSERT_EQ(a.entries.size(), 1u);
  EXPECT_EQ(a.total, 1u);
  EXPECT_EQ(a.entries[0].site, kSiteA);
  EXPECT_EQ(a.entries[0].alternate_count, 7u);
  auto b = reg.List(0, 10, "example.com", kSiteB);
  ASSERT_EQ(b.entries.size(), 1u);
  EXPECT_EQ(b.entries[0].site, kSiteB);
  EXPECT_EQ(b.entries[0].alternate_count, 0u);
  // No site filter lists every keyspace.
  EXPECT_EQ(reg.List(0, 10).total, 3u);

  reg.Remove("/a.html", "example.com", "https", kSiteA);
  EXPECT_EQ(reg.size(), 2u);
  EXPECT_EQ(reg.List(0, 10, {}, kSiteA).total, 0u);
  EXPECT_EQ(reg.List(0, 10, {}, kSiteB).total, 1u);
}

TEST(UrlRegistryTest, RecordingASiteMakesItKnown) {
  UrlRegistry reg;
  EXPECT_FALSE(reg.HasSite(kSiteA));
  reg.Record("/a.html", "example.com", "https");  // unsited
  EXPECT_TRUE(reg.KnownSites().empty());
  reg.Record("/a.html", "example.com", "https", kSiteB);
  reg.Record("/b.html", "example.com", "https", kSiteA);
  EXPECT_TRUE(reg.HasSite(kSiteA));
  EXPECT_TRUE(reg.HasSite(kSiteB));
  EXPECT_FALSE(reg.HasSite(""));
  EXPECT_EQ(reg.KnownSites(), (std::vector<std::string>{kSiteA, kSiteB}));
}

TEST(UrlRegistryTest, KnownSitesSurviveEvictionAndClearAll) {
  UrlRegistry reg(/*max_entries=*/1);
  reg.Record("/a.html", "example.com", "https", kSiteA);
  reg.Record("/b.html", "example.com", "https", kSiteB);  // evicts /a.html
  EXPECT_EQ(reg.size(), 1u);
  EXPECT_TRUE(reg.HasSite(kSiteA));
  (void)reg.ClearAll();
  EXPECT_EQ(reg.size(), 0u);
  EXPECT_TRUE(reg.HasSite(kSiteA));
  EXPECT_TRUE(reg.HasSite(kSiteB));
}

TEST(UrlRegistryTest, ClearKnownSitesDropsThemAndMarksAChange) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https", kSiteA);
  ASSERT_TRUE(reg.TakeKnownSitesIfChanged().has_value());
  EXPECT_FALSE(reg.TakeKnownSitesIfChanged().has_value());

  reg.ClearKnownSites();
  EXPECT_FALSE(reg.HasSite(kSiteA));
  EXPECT_TRUE(reg.KnownSites().empty());
  auto changed = reg.TakeKnownSitesIfChanged();
  ASSERT_TRUE(changed.has_value());
  EXPECT_TRUE(changed->empty()) << "the file is rewritten as empty";
}

TEST(UrlRegistryTest, LoadedSitesAreKnownWithoutAChange) {
  UrlRegistry reg;
  reg.LoadKnownSites({kSiteA});
  EXPECT_TRUE(reg.HasSite(kSiteA));
  EXPECT_FALSE(reg.TakeKnownSitesIfChanged().has_value());
  reg.Record("/a.html", "example.com", "https", kSiteA);  // already known
  EXPECT_FALSE(reg.TakeKnownSitesIfChanged().has_value());
}

TEST(UrlRegistryTest, SitesPastTheCapAreCountedNotRemembered) {
  UrlRegistry reg(/*max_entries=*/4);
  std::vector<std::string> full;
  full.reserve(kMaxKnownSites);
  char buf[65];
  for (size_t i = 0; i < kMaxKnownSites; ++i) {
    std::snprintf(buf, sizeof(buf), "%064zx", i);
    full.emplace_back(buf);
  }
  reg.LoadKnownSites(full);
  EXPECT_EQ(reg.KnownSites().size(), kMaxKnownSites);
  EXPECT_EQ(reg.known_sites_overflow(), 0u);

  std::snprintf(buf, sizeof(buf), "%064zx", kMaxKnownSites);
  reg.Record("/a.html", "example.com", "https", buf);
  EXPECT_EQ(reg.known_sites_overflow(), 1u);
  EXPECT_FALSE(reg.HasSite(buf));
  EXPECT_EQ(reg.size(), 1u) << "the entry itself is still tracked";
}

// -- Site for a hostname (an entry lookup that names no site) ---------------

TEST(UrlRegistryTest, SiteForHostnameIsTheOneSiteHoldingItsUrls) {
  UrlRegistry reg;
  EXPECT_FALSE(reg.SiteForHostname("example.com").has_value());
  reg.Record("/a.html", "example.com", "https", kSiteA);
  reg.Record("/b.html", "example.com", "https", kSiteA);
  reg.Record("/c.html", "other.com", "https", kSiteB);
  EXPECT_EQ(reg.SiteForHostname("example.com"), kSiteA);
  EXPECT_EQ(reg.SiteForHostname("EXAMPLE.com"), kSiteA) << "normalized";
  EXPECT_EQ(reg.SiteForHostname("other.com"), kSiteB);
  EXPECT_FALSE(reg.SiteForHostname("").has_value());
}

TEST(UrlRegistryTest, SiteForHostnameNeverNamesAnotherHostsSite) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https", kSiteA);
  reg.Record("/a.html", "unsited.com", "https");  // unsited only
  EXPECT_FALSE(reg.SiteForHostname("unsited.com").has_value());
  EXPECT_FALSE(reg.SiteForHostname("never-seen.com").has_value());
}

TEST(UrlRegistryTest, SiteForHostnameIsNothingWhenTwoSitesHoldIt) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https", kSiteA);
  reg.Record("/b.html", "example.com", "https", kSiteB);
  EXPECT_FALSE(reg.SiteForHostname("example.com").has_value());
  // Once the rows of one site are gone, the other one is the answer again.
  reg.Remove("/b.html", "example.com", "https", kSiteB);
  EXPECT_EQ(reg.SiteForHostname("example.com"), kSiteA);
}

TEST(UrlRegistryTest, SiteForHostnameFollowsEvictionAndClearAll) {
  UrlRegistry reg(/*max_entries=*/1);
  reg.Record("/a.html", "example.com", "https", kSiteA);
  reg.Record("/b.html", "other.com", "https", kSiteB);  // evicts /a.html
  EXPECT_FALSE(reg.SiteForHostname("example.com").has_value());
  EXPECT_EQ(reg.SiteForHostname("other.com"), kSiteB);
  (void)reg.ClearAll();
  EXPECT_FALSE(reg.SiteForHostname("other.com").has_value());
}

// -- Sweep batches ----------------------------------------------------------

TEST(UrlRegistryTest, SweepBatchesGoRoundEveryRowThenStartAgain) {
  UrlRegistry reg;
  for (int i = 0; i < 5; ++i) {
    reg.Record("/" + std::to_string(i), "example.com", "https");
  }
  std::multiset<std::string> seen;
  for (int round = 0; round < 3; ++round) {
    for (const auto& row : reg.NextSweepBatch(2)) seen.insert(row.entry.url);
  }
  // Three batches of two: rows 4,3 | 2,1 | 0 -- end of the round.
  EXPECT_EQ(seen.size(), 5u);
  EXPECT_EQ(std::set<std::string>(seen.begin(), seen.end()).size(), 5u);
  // The next batch starts a new round.
  auto next = reg.NextSweepBatch(2);
  ASSERT_EQ(next.size(), 2u);
  EXPECT_EQ(next[0].entry.url, "/4");
}

TEST(UrlRegistryTest, SweepPositionSurvivesRemovalOfTheNextRow) {
  UrlRegistry reg;
  for (int i = 0; i < 4; ++i) {
    reg.Record("/" + std::to_string(i), "example.com", "https");
  }
  auto first = reg.NextSweepBatch(1);  // "/3"
  ASSERT_EQ(first.size(), 1u);
  EXPECT_EQ(first[0].entry.url, "/3");
  reg.Remove("/2", "example.com", "https");  // the row the sweep goes to next
  auto second = reg.NextSweepBatch(1);
  ASSERT_EQ(second.size(), 1u);
  EXPECT_EQ(second[0].entry.url, "/1");
}

TEST(UrlRegistryTest, NoteMissKeepsARowRecordedAgain) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  reg.Record("/b.html", "example.com", "https");
  auto batch = reg.NextSweepBatch(2);
  ASSERT_EQ(batch.size(), 2u);
  for (const auto& row : batch) EXPECT_FALSE(reg.NoteMiss(row));  // marked
  // "/b.html" is recorded again after the sweep read it: it stays.
  reg.Record("/b.html", "example.com", "https");
  for (const auto& row : batch) {
    EXPECT_EQ(reg.NoteMiss(row), row.entry.url == "/a.html") << row.entry.url;
  }
  ASSERT_EQ(reg.size(), 1u);
  EXPECT_EQ(reg.List(0, 10).entries[0].url, "/b.html");
}

TEST(UrlRegistryTest, OneMissOnlyMarksAndAStoredAnswerClearsTheMark) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https", kSiteA);
  auto row = reg.Find("/a.html", "example.com", "https", kSiteA);
  ASSERT_TRUE(row.has_value());
  EXPECT_FALSE(reg.Find("/a.html", "example.com", "https").has_value())
      << "another keyspace";
  EXPECT_FALSE(reg.NoteMiss(*row)) << "a single miss is not enough";
  reg.NoteStored(*row, 2);  // a later read found it
  EXPECT_EQ(reg.List(0, 1).entries[0].alternate_count, 2u);
  EXPECT_FALSE(reg.NoteMiss(*row)) << "the stored answer cleared the mark";
  EXPECT_TRUE(reg.NoteMiss(*row));
  EXPECT_EQ(reg.size(), 0u);
}

TEST(UrlRegistryTest, NoteStoredDoesNotOverwriteANewerRecording) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  auto row = reg.Find("/a.html", "example.com", "https");
  ASSERT_TRUE(row.has_value());
  reg.Record("/a.html", "example.com", "https");
  reg.SetAlternateCount("/a.html", "example.com", "https", 5);
  reg.NoteStored(*row, 1);
  EXPECT_EQ(reg.List(0, 1).entries[0].alternate_count, 5u);
}

// -- UrlRegistrySweeper -----------------------------------------------------

TEST(UrlRegistrySweeperTest, DropsRowsWithNoStoredEntryAndFixesCounts) {
  UrlRegistry reg;
  // What the cache holds: unique alternates per URL; absent = not stored.
  std::map<std::string, uint32_t> stored = {{"/kept.html", 3},
                                            {"/recount.css", 2}};
  reg.Record("/gone.png", "example.com", "https", kSiteA);
  reg.SetAlternateCount("/gone.png", "example.com", "https", 4, kSiteA);
  reg.Record("/kept.html", "example.com", "https", kSiteA);
  reg.SetAlternateCount("/kept.html", "example.com", "https", 3, kSiteA);
  reg.Record("/recount.css", "example.com", "https", kSiteA);
  reg.SetAlternateCount("/recount.css", "example.com", "https", 5, kSiteA);

  int probes = 0;
  UrlRegistrySweeper sweeper(
      &reg,
      [&](const UrlRegistry::Entry& row) -> std::optional<uint32_t> {
        ++probes;
        auto it = stored.find(row.url);
        if (it == stored.end()) return std::nullopt;
        return it->second;
      },
      /*batch_size=*/2);

  EXPECT_EQ(sweeper.SweepOnce(), 0u);  // "/recount.css", "/kept.html"
  EXPECT_EQ(probes, 2) << "one probe per row, batch_size rows per step";
  EXPECT_EQ(sweeper.SweepOnce(), 0u) << "the first miss of /gone.png marks it";
  EXPECT_EQ(reg.size(), 3u);
  EXPECT_EQ(sweeper.SweepOnce(), 0u);  // second round
  EXPECT_EQ(sweeper.SweepOnce(), 1u) << "the second miss removes it";
  EXPECT_EQ(sweeper.rows_checked(), 6u);
  EXPECT_EQ(sweeper.rows_removed(), 1u);

  auto page = reg.List(0, 10);
  ASSERT_EQ(page.total, 2u);
  for (const auto& entry : page.entries) {
    EXPECT_EQ(entry.alternate_count, stored.at(entry.url)) << entry.url;
  }
}

TEST(UrlRegistrySweeperTest, AProbeFailureLeavesTheRowAsItIs) {
  UrlRegistry reg;
  reg.Record("/a.html", "example.com", "https");
  reg.SetAlternateCount("/a.html", "example.com", "https", 4);
  UrlRegistrySweeper sweeper(&reg, [](const UrlRegistry::Entry& row) {
    return std::optional<uint32_t>(row.alternate_count);
  });
  EXPECT_EQ(sweeper.SweepOnce(), 0u);
  ASSERT_EQ(reg.size(), 1u);
  EXPECT_EQ(reg.List(0, 1).entries[0].alternate_count, 4u);
}

TEST(UrlRegistrySweeperTest, AMissThenAHitKeepsTheRow) {
  UrlRegistry reg;
  reg.Record("/flaky.html", "example.com", "https");
  bool found = false;
  UrlRegistrySweeper sweeper(
      &reg, [&](const UrlRegistry::Entry&) -> std::optional<uint32_t> {
        if (found) return 1u;
        return std::nullopt;
      });
  EXPECT_EQ(sweeper.SweepOnce(), 0u);  // a read that raced a write
  found = true;
  EXPECT_EQ(sweeper.SweepOnce(), 0u);
  found = false;
  EXPECT_EQ(sweeper.SweepOnce(), 0u) << "misses must be consecutive";
  EXPECT_EQ(reg.size(), 1u);
}

TEST(UrlRegistryTest, EvictionKeepsTheSweepPosition) {
  UrlRegistry reg(/*max_entries=*/3);
  for (int i = 0; i < 3; ++i) {
    reg.Record("/" + std::to_string(i), "example.com", "https");
  }
  // Walk to the oldest row ("/0"), then evict it.
  ASSERT_EQ(reg.NextSweepBatch(2).size(), 2u);
  reg.Record("/3", "example.com", "https");
  EXPECT_EQ(reg.size(), 3u);
  // The round is over: the next batch starts at the newest row.
  auto next = reg.NextSweepBatch(1);
  ASSERT_EQ(next.size(), 1u);
  EXPECT_EQ(next[0].entry.url, "/3");
}

TEST(UrlRegistrySweeperTest, ThreadSweepsAtItsIntervalAndStops) {
  UrlRegistry reg;
  for (int i = 0; i < 4; ++i) {
    reg.Record("/" + std::to_string(i), "example.com", "https");
  }
  UrlRegistrySweeper sweeper(
      &reg,
      [](const UrlRegistry::Entry&) -> std::optional<uint32_t> {
        return std::nullopt;
      },
      /*batch_size=*/1, std::chrono::milliseconds(5));
  sweeper.Start();
  for (int i = 0; i < 2000 && reg.size() > 0; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  sweeper.Stop();
  EXPECT_EQ(reg.size(), 0u);
  EXPECT_EQ(sweeper.rows_removed(), 4u);
  // Stopped: a row recorded now stays.
  reg.Record("/late", "example.com", "https");
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  EXPECT_EQ(reg.size(), 1u);
}

}  // namespace
}  // namespace pagespeed
