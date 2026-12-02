// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for the nginx module's wait for the optimizer to create the cache
// volume (src/nginx/cache_volume_wait.h): the check cadence and the log-once
// bookkeeping.
//
// NOT covered here (module wiring): that GetCache consults it before any open
// attempt and that the per-request "failed to open cache" lines stay quiet
// while it waits.  Whether a volume exists is PageSpeedCache::
// UnsizedVolumeExists, covered in test/lib/cache/cache_test.cc.

#include "src/nginx/cache_volume_wait.h"

#include <chrono>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

using Clock = CacheVolumeWait::Clock;
using std::chrono::milliseconds;
using std::chrono::seconds;

TEST(CacheVolumeWaitTest, ChecksEveryTimeWhenNotWaiting) {
  CacheVolumeWait wait(seconds(1));
  const Clock::time_point t0 = Clock::now();
  EXPECT_FALSE(wait.waiting());
  EXPECT_TRUE(wait.ShouldCheck(t0));
  EXPECT_TRUE(wait.ShouldCheck(t0));
}

TEST(CacheVolumeWaitTest, ChecksAtMostOncePerIntervalWhileWaiting) {
  CacheVolumeWait wait(seconds(1));
  const Clock::time_point t0 = Clock::now();
  wait.NoteNoVolume(t0);
  EXPECT_TRUE(wait.waiting());
  EXPECT_FALSE(wait.ShouldCheck(t0));
  EXPECT_FALSE(wait.ShouldCheck(t0 + milliseconds(999)));
  EXPECT_TRUE(wait.ShouldCheck(t0 + seconds(1)));

  // The next miss restarts the interval from that check.
  wait.NoteNoVolume(t0 + seconds(1));
  EXPECT_FALSE(wait.ShouldCheck(t0 + milliseconds(1500)));
  EXPECT_TRUE(wait.ShouldCheck(t0 + seconds(2)));
}

TEST(CacheVolumeWaitTest, LogsOncePerWait) {
  CacheVolumeWait wait(seconds(1));
  const Clock::time_point t0 = Clock::now();
  EXPECT_TRUE(wait.NoteNoVolume(t0)) << "the first miss starts the wait";
  EXPECT_FALSE(wait.NoteNoVolume(t0 + seconds(1)));
  EXPECT_FALSE(wait.NoteNoVolume(t0 + seconds(2)));

  // Once the volume is there the wait is over and the next open is not
  // delayed; a later loss of the volume is a new wait and is logged again.
  wait.NoteVolumePresent();
  EXPECT_FALSE(wait.waiting());
  EXPECT_TRUE(wait.ShouldCheck(t0 + milliseconds(2001)));
  EXPECT_TRUE(wait.NoteNoVolume(t0 + seconds(3)));
}

}  // namespace
}  // namespace pagespeed
