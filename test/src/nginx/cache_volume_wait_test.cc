// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for the nginx module's wait for the optimizer to create the cache
// volume (src/nginx/cache_volume_wait.h): the check cadence, the log-once
// bookkeeping: a wait and a failure to look are each reported when they
// start and again every report interval.
//
// NOT covered here (module wiring): that GetCache consults it before any open
// attempt and that the per-request "failed to open cache" lines stay quiet
// while it waits.  Whether a volume exists is PageSpeedCache::
// ProbeUnsizedVolume, covered in test/lib/cache/cache_test.cc.

#include "src/nginx/cache_volume_wait.h"

#include <chrono>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

using Clock = CacheVolumeWait::Clock;
using std::chrono::milliseconds;
using std::chrono::seconds;

TEST(CacheVolumeWaitTest, ChecksEveryTimeWhenNotWaiting) {
  CacheVolumeWait wait(seconds(1), seconds(60));
  const Clock::time_point t0 = Clock::now();
  EXPECT_FALSE(wait.reporting());
  EXPECT_TRUE(wait.ShouldCheck(t0));
  EXPECT_TRUE(wait.ShouldCheck(t0));
}

TEST(CacheVolumeWaitTest, ChecksAtMostOncePerIntervalWhileWaiting) {
  CacheVolumeWait wait(seconds(1), seconds(60));
  const Clock::time_point t0 = Clock::now();
  wait.NoteNoVolume(t0);
  EXPECT_TRUE(wait.reporting());
  EXPECT_FALSE(wait.ShouldCheck(t0));
  EXPECT_FALSE(wait.ShouldCheck(t0 + milliseconds(999)));
  EXPECT_TRUE(wait.ShouldCheck(t0 + seconds(1)));

  // The next miss restarts the interval from that check.
  wait.NoteNoVolume(t0 + seconds(1));
  EXPECT_FALSE(wait.ShouldCheck(t0 + milliseconds(1500)));
  EXPECT_TRUE(wait.ShouldCheck(t0 + seconds(2)));
}

TEST(CacheVolumeWaitTest, WaitIsReportedAgainEveryReportInterval) {
  CacheVolumeWait wait(seconds(1), seconds(60));
  const Clock::time_point t0 = Clock::now();
  EXPECT_TRUE(wait.NoteNoVolume(t0)) << "the first miss starts the wait";
  EXPECT_FALSE(wait.NoteNoVolume(t0 + seconds(1)));
  EXPECT_FALSE(wait.NoteNoVolume(t0 + seconds(59)));
  EXPECT_TRUE(wait.NoteNoVolume(t0 + seconds(60)))
      << "an optimizer that never comes up must stay visible in the log";
  EXPECT_FALSE(wait.NoteNoVolume(t0 + seconds(61)));
  EXPECT_TRUE(wait.NoteNoVolume(t0 + seconds(120)));

  // Once the volume is there the wait is over and the next open is not
  // delayed; a later loss of the volume is a new wait and is logged at once.
  wait.NoteVolumePresent();
  EXPECT_FALSE(wait.reporting());
  EXPECT_TRUE(wait.ShouldCheck(t0 + seconds(120)));
  EXPECT_TRUE(wait.NoteNoVolume(t0 + seconds(121)));
}

// A failure to look (unlistable directory, wrong path) is a configuration
// problem: checked at the same cadence, reported under its own message when
// it starts and again every report interval while it lasts.
TEST(CacheVolumeWaitTest, CheckErrorIsReportedAgainEveryReportInterval) {
  CacheVolumeWait wait(seconds(1), seconds(60));
  const Clock::time_point t0 = Clock::now();
  EXPECT_TRUE(wait.NoteCheckError(t0)) << "the first failure is reported";
  EXPECT_TRUE(wait.reporting());
  EXPECT_FALSE(wait.ShouldCheck(t0 + milliseconds(999)));
  EXPECT_TRUE(wait.ShouldCheck(t0 + seconds(1)));
  EXPECT_FALSE(wait.NoteCheckError(t0 + seconds(1)));
  EXPECT_FALSE(wait.NoteCheckError(t0 + seconds(59)));
  EXPECT_TRUE(wait.NoteCheckError(t0 + seconds(60)))
      << "a failure that lasts is reported again after the interval";
  EXPECT_FALSE(wait.NoteCheckError(t0 + seconds(61)));
  EXPECT_TRUE(wait.NoteCheckError(t0 + seconds(120)));
}

// Moving between "cannot look" and "not there yet" reports the new state at
// once, in both directions, and finding the volume ends either.
TEST(CacheVolumeWaitTest, SwitchingBetweenErrorAndWaitReportsTheNewState) {
  CacheVolumeWait wait(seconds(1), seconds(60));
  const Clock::time_point t0 = Clock::now();
  EXPECT_TRUE(wait.NoteCheckError(t0));
  EXPECT_TRUE(wait.NoteNoVolume(t0 + seconds(1)))
      << "the error was fixed and the wait proper starts: say so";
  EXPECT_TRUE(wait.NoteCheckError(t0 + seconds(2)))
      << "looking fails again: report it at once, not a minute later";
  wait.NoteVolumePresent();
  EXPECT_FALSE(wait.reporting());
  EXPECT_TRUE(wait.ShouldCheck(t0 + seconds(2)));
  EXPECT_TRUE(wait.NoteCheckError(t0 + seconds(3)));
}

}  // namespace
}  // namespace pagespeed
