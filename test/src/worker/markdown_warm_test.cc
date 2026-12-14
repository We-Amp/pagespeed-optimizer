// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/markdown_warm.h"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "lib/classify/alternate_id.h"

namespace pagespeed {
namespace {

std::array<std::byte, 32> Hash(uint8_t seed) {
  std::array<std::byte, 32> h{};
  for (size_t i = 0; i < h.size(); ++i) {
    h[i] = static_cast<std::byte>(seed + i);
  }
  return h;
}

std::span<const std::byte> Bytes(const std::string& s) {
  return {reinterpret_cast<const std::byte*>(s.data()), s.size()};
}

// ---------------------------------------------------------------------------
// The setting.
// ---------------------------------------------------------------------------

TEST(MarkdownWarmModeTest, NamesRoundTripAndNothingElseParses) {
  for (MarkdownWarmMode m : {MarkdownWarmMode::kOff, MarkdownWarmMode::kAuto,
                             MarkdownWarmMode::kOn}) {
    auto parsed = ParseMarkdownWarmMode(MarkdownWarmModeName(m));
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(*parsed, m);
  }
  for (const char* bad : {"", "ON", "true", "1", "auto ", "yes"}) {
    EXPECT_FALSE(ParseMarkdownWarmMode(bad).has_value()) << bad;
  }
}

// ---------------------------------------------------------------------------
// The churn record.
// ---------------------------------------------------------------------------

TEST(MarkdownChurnRecordTest, RoundTripsAndHasTheDocumentedLayout) {
  MarkdownChurnRecord r;
  r.content_hash = Hash(7);
  r.last_change_s = 0x0102030405060708LL;
  r.streak = 5;
  const std::string payload = EncodeMarkdownChurn(r);
  ASSERT_EQ(payload.size(), kMarkdownChurnPayloadSize);
  EXPECT_EQ(static_cast<uint8_t>(payload[0]), kMarkdownChurnFormatVersion);
  // Big-endian time after the hash.
  EXPECT_EQ(static_cast<uint8_t>(payload[33]), 0x01);
  EXPECT_EQ(static_cast<uint8_t>(payload[40]), 0x08);
  EXPECT_EQ(static_cast<uint8_t>(payload[41]), 5);
  auto back = DecodeMarkdownChurn(Bytes(payload));
  ASSERT_TRUE(back.has_value());
  EXPECT_EQ(back->content_hash, r.content_hash);
  EXPECT_EQ(back->last_change_s, r.last_change_s);
  EXPECT_EQ(back->streak, r.streak);
}

TEST(MarkdownChurnRecordTest, AnythingElseReadsAsNoRecord) {
  const std::string good = EncodeMarkdownChurn({});
  EXPECT_FALSE(DecodeMarkdownChurn({}).has_value());
  EXPECT_FALSE(DecodeMarkdownChurn(Bytes(good.substr(1))).has_value());
  EXPECT_FALSE(DecodeMarkdownChurn(Bytes(good + "x")).has_value());
  std::string future = good;
  future[0] = static_cast<char>(kMarkdownChurnFormatVersion + 1);
  EXPECT_FALSE(DecodeMarkdownChurn(Bytes(future)).has_value());
  // A content hash record (32 bytes, no version) is not a churn record.
  EXPECT_FALSE(DecodeMarkdownChurn(Bytes(std::string(32, 'h'))).has_value());
}

// Property: every record survives a round trip, and a streak byte above the
// cap reads as the cap.
TEST(MarkdownChurnRecordTest, PropertyRoundTrip) {
  std::mt19937_64 rng(1052);
  for (int i = 0; i < 2000; ++i) {
    MarkdownChurnRecord r;
    for (auto& b : r.content_hash) b = static_cast<std::byte>(rng());
    r.last_change_s = static_cast<int64_t>(rng() >> 1);
    r.streak = static_cast<uint8_t>(rng() % (kMarkdownWarmMaxStreak + 1));
    auto back = DecodeMarkdownChurn(Bytes(EncodeMarkdownChurn(r)));
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->content_hash, r.content_hash);
    EXPECT_EQ(back->last_change_s, r.last_change_s);
    EXPECT_EQ(back->streak, r.streak);
  }
  MarkdownChurnRecord big;
  big.streak = 200;
  auto back = DecodeMarkdownChurn(Bytes(EncodeMarkdownChurn(big)));
  ASSERT_TRUE(back.has_value());
  EXPECT_EQ(back->streak, kMarkdownWarmMaxStreak);
}

TEST(MarkdownChurnRecordTest, TheClassIsAWorkerOnlySentinel) {
  const auto id = static_cast<AlternateId>(SentinelId::kMarkdownChurn);
  EXPECT_TRUE(IsSentinel(id));
  EXPECT_FALSE(IsEmbedderWritableSentinel(id));
  EXPECT_EQ(SentinelPayloadOf(id), SentinelPayload::kVersionedPayload);
}

// ---------------------------------------------------------------------------
// The floor and the backoff.
// ---------------------------------------------------------------------------

TEST(MarkdownWarmFloorTest, DoublesPerStreakAndStopsAtADay) {
  EXPECT_EQ(MarkdownWarmFloorS(0, 300), 300);
  EXPECT_EQ(MarkdownWarmFloorS(1, 300), 600);
  EXPECT_EQ(MarkdownWarmFloorS(4, 300), 4800);
  EXPECT_EQ(MarkdownWarmFloorS(8, 300), 76800);
  EXPECT_EQ(MarkdownWarmFloorS(9, 300), 86400);
  EXPECT_EQ(MarkdownWarmFloorS(255, 300), 86400);
  EXPECT_EQ(MarkdownWarmFloorS(0, 0), 1) << "a zero base is not 'no floor'";
}

constexpr int64_t kT0 = 1'700'000'000;

MarkdownChurnInput Change(std::optional<MarkdownChurnRecord> prev,
                          int64_t now) {
  MarkdownChurnInput in;
  in.had_content_hash = true;
  in.previous_hash = Hash(1);
  in.previous = prev;
  in.new_hash = Hash(2);
  in.now_s = now;
  in.base_floor_s = 300;
  return in;
}

MarkdownChurnRecord Rec(int64_t last, uint8_t streak,
                        std::array<std::byte, 32> h = Hash(1)) {
  MarkdownChurnRecord r;
  r.content_hash = h;
  r.last_change_s = last;
  r.streak = streak;
  return r;
}

TEST(DecideMarkdownChurnTest, AFirstStoreDerivesNow) {
  MarkdownChurnInput in = Change(std::nullopt, kT0);
  in.had_content_hash = false;
  auto d = DecideMarkdownChurn(in);
  EXPECT_TRUE(d.derive_now);
  EXPECT_EQ(d.record.streak, 0);
  EXPECT_EQ(d.record.last_change_s, kT0);
  EXPECT_EQ(d.record.content_hash, Hash(2));
}

// Fail-closed: a page with a content-hash record whose history cannot be
// read is inside the floor, with a trailing derive at now + floor.
TEST(DecideMarkdownChurnTest, UnusableHistoryIsInsideTheFloor) {
  struct Case {
    const char* name;
    std::optional<MarkdownChurnRecord> prev;
  };
  const Case cases[] = {
      {"no churn record (stored before the upgrade)", std::nullopt},
      {"a time of zero", Rec(0, 0)},
      {"a negative time", Rec(-5, 0)},
      {"a hash that is neither content", Rec(kT0 - 100000, 0, Hash(9))},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    auto d = DecideMarkdownChurn(Change(c.prev, kT0));
    EXPECT_FALSE(d.derive_now);
    EXPECT_FALSE(d.backoff);
    EXPECT_EQ(d.not_before_s, kT0 + 300);
    EXPECT_EQ(d.record.streak, 0);
    EXPECT_EQ(d.record.last_change_s, kT0) << "the record is stamped now";
  }
}

TEST(DecideMarkdownChurnTest, TheThreeRows) {
  // delta < floor: +1, deferred to the previous change + floor.
  auto d = DecideMarkdownChurn(Change(Rec(kT0 - 20, 0), kT0));
  EXPECT_FALSE(d.derive_now);
  EXPECT_EQ(d.record.streak, 1);
  EXPECT_EQ(d.not_before_s, kT0 - 20 + 300);
  EXPECT_FALSE(d.backoff);
  d = DecideMarkdownChurn(Change(Rec(kT0 - 20, 3), kT0));
  EXPECT_FALSE(d.derive_now);
  EXPECT_TRUE(d.backoff);
  EXPECT_EQ(d.record.streak, 4);
  EXPECT_EQ(d.not_before_s, kT0 - 20 + 2400);
  // floor <= delta < 2 floor: unchanged, now.
  d = DecideMarkdownChurn(Change(Rec(kT0 - 300, 0), kT0));
  EXPECT_TRUE(d.derive_now);
  EXPECT_EQ(d.record.streak, 0);
  d = DecideMarkdownChurn(Change(Rec(kT0 - 1500, 2), kT0));
  EXPECT_TRUE(d.derive_now);
  EXPECT_EQ(d.record.streak, 2);
  // delta >= 2 floor: reset, now.
  d = DecideMarkdownChurn(Change(Rec(kT0 - 2400, 2), kT0));
  EXPECT_TRUE(d.derive_now);
  EXPECT_EQ(d.record.streak, 0);
  // The history may describe the new content (only the record of the old
  // one went missing): still usable.
  d = DecideMarkdownChurn(Change(Rec(kT0 - 1000, 0, Hash(2)), kT0));
  EXPECT_TRUE(d.derive_now);
}

TEST(DecideMarkdownChurnTest, AClockStepBackIsAChangeJustNow) {
  auto d = DecideMarkdownChurn(Change(Rec(kT0 + 5000, 0), kT0));
  EXPECT_FALSE(d.derive_now);
  EXPECT_EQ(d.record.streak, 1);
  EXPECT_GT(d.not_before_s, kT0);
}

// Runs a page through changes every `period` seconds, deriving or deferring
// as decided; returns the streaks seen.
std::vector<uint8_t> Simulate(int64_t period, int changes) {
  std::optional<MarkdownChurnRecord> rec;
  bool had = false;
  std::vector<uint8_t> streaks;
  for (int i = 0; i < changes; ++i) {
    MarkdownChurnInput in;
    in.had_content_hash = had;
    in.previous_hash = Hash(static_cast<uint8_t>(i));
    in.previous = rec;
    in.new_hash = Hash(static_cast<uint8_t>(i + 1));
    in.now_s = kT0 + i * period;
    in.base_floor_s = 300;
    auto d = DecideMarkdownChurn(in);
    rec = d.record;
    had = true;
    streaks.push_back(d.record.streak);
  }
  return streaks;
}

// T4b: the two worked examples of the streak table.
TEST(DecideMarkdownChurnTest, EverySixMinutesStaysAtStreakZero) {
  for (uint8_t s : Simulate(360, 50)) EXPECT_EQ(s, 0);
}

TEST(DecideMarkdownChurnTest, EveryMinuteClimbsToTheCapWithinTenChanges) {
  auto streaks = Simulate(60, 40);
  EXPECT_EQ(streaks[10], kMarkdownWarmMaxStreak);
  EXPECT_EQ(MarkdownWarmFloorS(streaks.back(), 300), 86400);
}

// Properties over random change sequences:
//   - two proactive derives of a page are never closer than the base floor;
//   - a deferred derive is never due before now, and never before the base
//     floor after the previous change;
//   - the streak and the floor stay inside their caps;
//   - corrupting the stored history never lets a change through at once.
TEST(DecideMarkdownChurnTest, PropertyFloorHolds) {
  std::mt19937_64 rng(4052);
  for (int run = 0; run < 200; ++run) {
    std::optional<MarkdownChurnRecord> rec;
    bool had = false;
    int64_t now = kT0;
    std::optional<int64_t> last_derive;
    const int64_t base = 1 + static_cast<int64_t>(rng() % 600);
    for (int i = 0; i < 100; ++i) {
      now += static_cast<int64_t>(rng() % (4 * base));
      MarkdownChurnInput in;
      in.had_content_hash = had;
      in.previous_hash = Hash(static_cast<uint8_t>(i));
      in.previous = rec;
      in.new_hash = Hash(static_cast<uint8_t>(i + 1));
      in.now_s = now;
      in.base_floor_s = base;
      const int64_t prev_change = rec ? rec->last_change_s : 0;
      auto d = DecideMarkdownChurn(in);
      ASSERT_LE(d.record.streak, kMarkdownWarmMaxStreak);
      ASSERT_LE(MarkdownWarmFloorS(d.record.streak, base),
                kMarkdownWarmMaxFloorS);
      if (d.derive_now) {
        if (last_derive.has_value()) ASSERT_GE(now - *last_derive, base);
        last_derive = now;
      } else {
        ASSERT_GT(d.not_before_s, now - 1);
        if (rec.has_value()) ASSERT_GE(d.not_before_s, prev_change + base);
      }
      // Now and then the history is lost or corrupted.
      if (had && rng() % 10 == 0) {
        MarkdownChurnInput bad = in;
        bad.previous = rng() % 2 ? std::nullopt
                                 : std::optional(Rec(0, 0, in.previous_hash));
        ASSERT_FALSE(DecideMarkdownChurn(bad).derive_now);
      }
      rec = d.record;
      had = true;
    }
  }
}

TEST(CheckMarkdownFloorTest, UnchangedContent) {
  // No history for this content: inside the floor.
  auto c = CheckMarkdownFloor(std::nullopt, Hash(1), kT0, 300);
  EXPECT_FALSE(c.derive_now);
  EXPECT_EQ(c.not_before_s, kT0 + 300);
  c = CheckMarkdownFloor(Rec(kT0 - 1000, 0, Hash(2)), Hash(1), kT0, 300);
  EXPECT_FALSE(c.derive_now) << "a record for other content is no history";
  // A change long enough ago: now.
  c = CheckMarkdownFloor(Rec(kT0 - 300, 0), Hash(1), kT0, 300);
  EXPECT_TRUE(c.derive_now);
  // Inside a stretched floor: deferred to its end.
  c = CheckMarkdownFloor(Rec(kT0 - 100, 2), Hash(1), kT0, 300);
  EXPECT_FALSE(c.derive_now);
  EXPECT_TRUE(c.backoff);
  EXPECT_EQ(c.not_before_s, kT0 - 100 + 1200);
}

// ---------------------------------------------------------------------------
// The rate.
// ---------------------------------------------------------------------------

using Clock = MarkdownWarmRateLimiter::Clock;
using std::chrono::milliseconds;

// T4: the bucket allows a burst of two seconds' worth, then the rate.
TEST(MarkdownWarmRateLimiterTest, BurstThenRate) {
  MarkdownWarmRateLimiter limiter(4);
  Clock::time_point t{};
  t += std::chrono::hours(1);
  int started = 0;
  for (int i = 0; i < 8; ++i) {
    ASSERT_EQ(limiter.WaitBefore(t), Clock::duration::zero()) << i;
    limiter.OnStart(t);
    limiter.OnFinish(t, Clock::duration::zero());
    ++started;
  }
  EXPECT_EQ(started, 8);
  auto wait = limiter.WaitBefore(t);
  EXPECT_GT(wait, milliseconds(240));
  EXPECT_LE(wait, milliseconds(251));
  // Over ten simulated seconds at most 4/s more start.
  started = 0;
  const Clock::time_point end = t + std::chrono::seconds(10);
  while (t < end) {
    auto w = limiter.WaitBefore(t);
    if (w == Clock::duration::zero()) {
      limiter.OnStart(t);
      ++started;
    } else {
      t += w;
    }
  }
  EXPECT_GE(started, 39);
  EXPECT_LE(started, 41);
}

// T4: after an extraction of t, nothing starts for 3t.
TEST(MarkdownWarmRateLimiterTest, DutyCycle) {
  MarkdownWarmRateLimiter limiter(100);
  Clock::time_point t{};
  t += std::chrono::hours(1);
  ASSERT_EQ(limiter.WaitBefore(t), Clock::duration::zero());
  limiter.OnStart(t);
  t += milliseconds(40);
  limiter.OnFinish(t, milliseconds(40));
  EXPECT_EQ(limiter.WaitBefore(t), milliseconds(120));
  EXPECT_EQ(limiter.WaitBefore(t + milliseconds(100)), milliseconds(20));
  EXPECT_EQ(limiter.WaitBefore(t + milliseconds(120)), Clock::duration::zero());
}

// Property: over any schedule, extraction time is at most a quarter of wall
// time once the first extraction ends.
TEST(MarkdownWarmRateLimiterTest, PropertyDutyCycleBoundsCpuShare) {
  std::mt19937_64 rng(25);
  MarkdownWarmRateLimiter limiter(100);
  Clock::time_point t{};
  t += std::chrono::hours(1);
  const Clock::time_point begin = t;
  Clock::duration busy{};
  for (int i = 0; i < 2000; ++i) {
    auto w = limiter.WaitBefore(t);
    t += w;
    ASSERT_EQ(limiter.WaitBefore(t), Clock::duration::zero());
    limiter.OnStart(t);
    const auto took = milliseconds(1 + static_cast<int>(rng() % 200));
    t += took;
    busy += took;
    limiter.OnFinish(t, took);
  }
  const double share = std::chrono::duration<double>(busy).count() /
                       std::chrono::duration<double>(t - begin).count();
  EXPECT_LE(share, 0.26);
}

// ---------------------------------------------------------------------------
// Deferred derives.
// ---------------------------------------------------------------------------

// T4d: a key already deferred keeps its time; later changes do not push it
// out.
TEST(MarkdownTrailingHeapTest, OnePerKeyNeverPushedOut) {
  MarkdownTrailingHeap<int> heap(4);
  EXPECT_EQ(heap.Add("a", 100, 1), MarkdownTrailingHeap<int>::Insert::kAdded);
  EXPECT_EQ(heap.Add("a", 50, 2), MarkdownTrailingHeap<int>::Insert::kKept);
  EXPECT_EQ(heap.Add("a", 900, 3), MarkdownTrailingHeap<int>::Insert::kKept);
  EXPECT_EQ(heap.size(), 1u);
  EXPECT_EQ(heap.Earliest(), 100);
  EXPECT_FALSE(heap.PopDue(99).has_value());
  auto due = heap.PopDue(100);
  ASSERT_TRUE(due.has_value());
  EXPECT_EQ(*due, 1);
  EXPECT_EQ(heap.size(), 0u);
}

TEST(MarkdownTrailingHeapTest, BoundedAndOrdered) {
  MarkdownTrailingHeap<int> heap(3);
  EXPECT_EQ(heap.Add("c", 30, 3), MarkdownTrailingHeap<int>::Insert::kAdded);
  EXPECT_EQ(heap.Add("a", 10, 1), MarkdownTrailingHeap<int>::Insert::kAdded);
  EXPECT_EQ(heap.Add("b", 20, 2), MarkdownTrailingHeap<int>::Insert::kAdded);
  EXPECT_EQ(heap.Add("d", 5, 4), MarkdownTrailingHeap<int>::Insert::kFull);
  EXPECT_EQ(*heap.PopDue(100), 1);
  EXPECT_EQ(*heap.PopDue(100), 2);
  EXPECT_EQ(*heap.PopDue(100), 3);
  EXPECT_FALSE(heap.PopDue(100).has_value());
  EXPECT_EQ(heap.Add("d", 5, 4), MarkdownTrailingHeap<int>::Insert::kAdded);
  heap.Clear();
  EXPECT_EQ(heap.size(), 0u);
  EXPECT_FALSE(heap.Earliest().has_value());
}

// ---------------------------------------------------------------------------
// The auto mode's sites (T7).
// ---------------------------------------------------------------------------

TEST(MarkdownWarmSiteTableTest, AgesOutAfterTheWindow) {
  MarkdownWarmSiteTable t;
  EXPECT_FALSE(t.Seen("s", kT0));
  t.Mark("s", kT0);
  EXPECT_TRUE(t.Seen("s", kT0));
  EXPECT_TRUE(t.Seen("s", kT0 + kMarkdownWarmAutoWindowS));
  EXPECT_FALSE(t.Seen("s", kT0 + kMarkdownWarmAutoWindowS + 1));
  t.Mark("s", kT0 + kMarkdownWarmAutoWindowS);
  EXPECT_TRUE(t.Seen("s", kT0 + kMarkdownWarmAutoWindowS + 1));
  EXPECT_FALSE(t.Seen("other", kT0));
}

TEST(MarkdownWarmSiteTableTest, BoundedAt4096ForgettingTheOldest) {
  MarkdownWarmSiteTable t;
  for (size_t i = 0; i < kMarkdownWarmAutoSites; ++i) {
    t.Mark("site-" + std::to_string(i), kT0 + static_cast<int64_t>(i));
  }
  EXPECT_EQ(t.size(), kMarkdownWarmAutoSites);
  t.Mark("new", kT0 + 100000);
  EXPECT_EQ(t.size(), kMarkdownWarmAutoSites);
  EXPECT_FALSE(t.Seen("site-0", kT0 + 100000)) << "the oldest is forgotten";
  EXPECT_TRUE(t.Seen("site-1", kT0 + 100000));
  EXPECT_TRUE(t.Seen("new", kT0 + 100000));
}

TEST(MarkdownWarmSiteTableTest, ARestartForgetsEverySite) {
  MarkdownWarmSiteTable t;
  t.Mark("s", kT0);
  t.Clear();
  EXPECT_FALSE(t.Seen("s", kT0));
}

// ---------------------------------------------------------------------------
// The byte budget.
// ---------------------------------------------------------------------------

TEST(MarkdownWarmByteBudgetTest, ANewBudgetCountsItsWindowAsSpent) {
  MarkdownWarmByteBudget b(1000, 86400);
  EXPECT_EQ(b.Remaining(1'000'000), 0u);
  EXPECT_EQ(b.Remaining(1'000'000 + 86400 / 2), 0u);
  EXPECT_EQ(b.Remaining(1'000'000 + 86400 + 300), 1000u);
}

TEST(MarkdownWarmByteBudgetTest, ChargesAgeOutAfterTheWindow) {
  MarkdownWarmByteBudget b(1000, 86400);
  b.StartEmpty(0);
  b.Charge(0, 600);
  EXPECT_EQ(b.Remaining(10), 400u);
  b.Charge(43200, 400);
  EXPECT_EQ(b.Remaining(43200), 0u);
  // The first charge ages out a window after its slot; the second not yet.
  EXPECT_EQ(b.Remaining(86400 + 300), 600u);
  EXPECT_EQ(b.Remaining(43200 + 86400 + 300), 1000u);
}

TEST(MarkdownWarmByteBudgetTest, AClockStepBackChangesNothing) {
  MarkdownWarmByteBudget b(1000, 86400);
  b.StartEmpty(100000);
  b.Charge(100000, 700);
  EXPECT_EQ(b.Remaining(50), 300u);
  EXPECT_EQ(b.Remaining(100000), 300u);
}

// Property: over random charges that respect Remaining, no window of the
// budget's length ever holds more than the budget.
TEST(MarkdownWarmByteBudgetTest, TheReserveIsChargedOncePerWindow) {
  MarkdownWarmByteBudget b(10000, 86400);
  b.set_reserve(3000);
  b.StartEmpty(0);
  // Before any write, the reserve counts as spent already.
  EXPECT_EQ(b.Remaining(0), 7000u);
  b.Charge(0, 100);  // the reserve and the write; the write not rounded up
  EXPECT_EQ(b.Remaining(0), 6900u);
  b.Charge(3600, 100);  // no second reserve inside the window
  EXPECT_EQ(b.Remaining(3600), 6800u);
  EXPECT_EQ(b.reserves_charged(), 1u);
  // The first charge (and its reserve) ages out; the second is still in.
  // The next write charges the reserve again.
  EXPECT_EQ(b.Remaining(86400 + 300), 10000u - 100 - 3000);
  b.Charge(86400 + 300, 100);
  EXPECT_EQ(b.reserves_charged(), 2u);
  EXPECT_EQ(b.Remaining(86400 + 300), 10000u - 200 - 3000);
}

TEST(MarkdownWarmByteBudgetTest, ABudgetNoLargerThanTheReserveAllowsNothing) {
  for (uint64_t reserve : {10000u, 20000u}) {
    MarkdownWarmByteBudget b(10000, 86400);
    b.set_reserve(reserve);
    b.StartEmpty(0);
    EXPECT_EQ(b.Remaining(0), 0u);
    EXPECT_EQ(b.Remaining(10 * 86400), 0u);
  }
}

TEST(MarkdownWarmByteBudgetTest, PropertyNoWindowExceedsTheBudget) {
  std::mt19937_64 rng(1052);
  for (int round = 0; round < 100; ++round) {
    MarkdownWarmByteBudget b(10000, 86400);
    // Half the rounds hold a reserve: the writes of any window then stay
    // within the budget less one reserve.
    const uint64_t reserve = round % 2 == 0 ? 0 : 1 + rng() % 4000;
    b.set_reserve(reserve);
    int64_t now = 0;
    b.StartEmpty(now);
    std::vector<std::pair<int64_t, uint64_t>> charges;
    for (int i = 0; i < 400; ++i) {
      now += static_cast<int64_t>(rng() % 2000);
      const uint64_t want = 1 + rng() % 3000;
      if (want <= b.Remaining(now)) {
        b.Charge(now, want);
        charges.emplace_back(now, want);
      }
    }
    for (const auto& [t, unused] : charges) {
      uint64_t in_window = 0;
      for (const auto& [u, bytes] : charges) {
        if (u >= t && u < t + 86400 - 300) in_window += bytes;
      }
      EXPECT_LE(in_window, 10000u - reserve);
    }
  }
}

}  // namespace
}  // namespace pagespeed
