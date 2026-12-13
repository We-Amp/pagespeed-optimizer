// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/two_digit_histogram.h"

#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

using two_digit_buckets::BucketIndex;
using two_digit_buckets::BucketStart;
using two_digit_buckets::NumBuckets;

TEST(TwoDigitBucketsTest, UnitBucketsBelowOneHundred) {
  for (uint64_t v = 0; v < 100; ++v) {
    EXPECT_EQ(BucketIndex(v, 7), v);
    EXPECT_EQ(BucketStart(v), v);
  }
}

TEST(TwoDigitBucketsTest, TwoSignificantDigitsAbove) {
  EXPECT_EQ(BucketStart(BucketIndex(100, 7)), 100u);
  EXPECT_EQ(BucketStart(BucketIndex(109, 7)), 100u);
  EXPECT_EQ(BucketStart(BucketIndex(110, 7)), 110u);
  EXPECT_EQ(BucketStart(BucketIndex(999, 7)), 990u);
  EXPECT_EQ(BucketStart(BucketIndex(1000, 7)), 1000u);
  EXPECT_EQ(BucketStart(BucketIndex(1099, 7)), 1000u);
  EXPECT_EQ(BucketStart(BucketIndex(1100, 7)), 1100u);
  EXPECT_EQ(BucketStart(BucketIndex(2500, 7)), 2500u);
  EXPECT_EQ(BucketStart(BucketIndex(123456, 7)), 120000u);
  EXPECT_EQ(BucketStart(BucketIndex(9999999, 7)), 9900000u);
}

TEST(TwoDigitBucketsTest, BoundsAreContiguousAndNeverWiderThanATenth) {
  const size_t n = NumBuckets(10);
  for (size_t i = 0; i < n; ++i) {
    const uint64_t start = BucketStart(i);
    const uint64_t end = BucketStart(i + 1);
    ASSERT_LT(start, end) << i;
    EXPECT_EQ(BucketIndex(start, 10), i);
    EXPECT_EQ(BucketIndex(end - 1, 10), i);
    if (start >= 100) {
      EXPECT_LE((end - start) * 10, start) << i;
    }
  }
  EXPECT_EQ(BucketStart(n), 10000000000u);
}

TEST(TwoDigitBucketsTest, OutOfRangeGoesToTheLastBucket) {
  const size_t last = NumBuckets(7) - 1;
  EXPECT_EQ(BucketIndex(10000000, 7), last);
  EXPECT_EQ(BucketIndex(UINT64_MAX, 7), last);
  EXPECT_EQ(BucketIndex(UINT64_MAX, 18), NumBuckets(18) - 1);
}

TEST(TwoDigitHistogramTest, EmptyReadsZero) {
  TwoDigitHistogram<7> h;
  EXPECT_EQ(h.Count(), 0u);
  EXPECT_EQ(h.Sum(), 0u);
  EXPECT_EQ(h.Max(), 0u);
  EXPECT_EQ(h.Percentile(0.5), 0u);
  EXPECT_EQ(h.CountBelow(1000), 0u);
}

TEST(TwoDigitHistogramTest, CountSumMaxAndCumulativeCounts) {
  TwoDigitHistogram<7> h;
  for (uint64_t v : {5u, 50u, 120u, 2500u, 40000u}) {
    h.Add(v);
  }
  EXPECT_EQ(h.Count(), 5u);
  EXPECT_EQ(h.Sum(), 42675u);
  EXPECT_EQ(h.Max(), 40000u);
  EXPECT_EQ(h.CountBelow(10), 1u);
  EXPECT_EQ(h.CountBelow(100), 2u);
  EXPECT_EQ(h.CountBelow(2500), 3u);
  EXPECT_EQ(h.CountBelow(2600), 4u);
  EXPECT_EQ(h.CountBelow(10000000), 5u);
}

TEST(TwoDigitHistogramTest, PercentilesStayWithinTheRecordedRange) {
  TwoDigitHistogram<7> h;
  for (uint64_t v = 1; v <= 1000; ++v) {
    h.Add(v);
  }
  // The answer is the upper bound of the bucket, within 10% of the value.
  EXPECT_EQ(h.Percentile(0.5), 510u);
  EXPECT_EQ(h.Percentile(0.9), 910u);
  EXPECT_EQ(h.Percentile(0.99), 1000u);  // Bucket end 1000, max 1000.
  EXPECT_EQ(h.Percentile(1.0), 1000u);

  TwoDigitHistogram<7> one;
  one.Add(12345);
  EXPECT_EQ(one.Percentile(0.5), 12345u);  // Clamped to the max.
}

TEST(TwoDigitHistogramTest, ValuesAboveTheRangeReportTheMax) {
  TwoDigitHistogram<3> h;  // Range ends at 1000.
  h.Add(5000);
  EXPECT_EQ(h.Count(), 1u);
  EXPECT_EQ(h.Percentile(0.5), 5000u);
  EXPECT_EQ(h.CountBelow(1000), 0u);
}

TEST(TwoDigitHistogramTest, ConcurrentAddsAreAllCounted) {
  TwoDigitHistogram<7> h;
  constexpr int kThreads = 8;
  constexpr int kPerThread = 10000;
  std::vector<std::thread> threads;
  threads.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t) {
    threads.emplace_back([&h, t] {
      for (int i = 0; i < kPerThread; ++i) {
        h.Add((static_cast<uint64_t>(t) * kPerThread) +
              static_cast<uint64_t>(i));
      }
    });
  }
  for (auto& th : threads) {
    th.join();
  }
  EXPECT_EQ(h.Count(), static_cast<uint64_t>(kThreads) * kPerThread);
  EXPECT_EQ(h.Max(), (static_cast<uint64_t>(kThreads) * kPerThread) - 1);
  EXPECT_EQ(h.CountBelow(10000000), h.Count());
}

}  // namespace
}  // namespace pagespeed
