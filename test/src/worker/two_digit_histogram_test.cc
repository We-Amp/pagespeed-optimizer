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

using two_digit_buckets::BucketEnd;
using two_digit_buckets::BucketIndex;
using two_digit_buckets::NumBuckets;

TEST(TwoDigitBucketsTest, UnitBucketsUpToOneHundred) {
  for (uint64_t v = 0; v <= 100; ++v) {
    EXPECT_EQ(BucketIndex(v, 7), v);
    EXPECT_EQ(BucketEnd(v), v);
  }
}

// Above 100 a bucket holds (previous end, end]: a value on a two-digit
// boundary is the top of its bucket, not the bottom of the next one.
TEST(TwoDigitBucketsTest, TwoSignificantDigitsAboveIncludeTheirEnd) {
  EXPECT_EQ(BucketEnd(BucketIndex(101, 7)), 110u);
  EXPECT_EQ(BucketEnd(BucketIndex(110, 7)), 110u);
  EXPECT_EQ(BucketEnd(BucketIndex(111, 7)), 120u);
  EXPECT_EQ(BucketEnd(BucketIndex(999, 7)), 1000u);
  EXPECT_EQ(BucketEnd(BucketIndex(1000, 7)), 1000u);
  EXPECT_EQ(BucketEnd(BucketIndex(1001, 7)), 1100u);
  EXPECT_EQ(BucketEnd(BucketIndex(1100, 7)), 1100u);
  EXPECT_EQ(BucketEnd(BucketIndex(2500, 7)), 2500u);
  EXPECT_EQ(BucketEnd(BucketIndex(2501, 7)), 2600u);
  EXPECT_EQ(BucketEnd(BucketIndex(123456, 7)), 130000u);
  EXPECT_EQ(BucketEnd(BucketIndex(9999999, 7)), 10000000u);
  EXPECT_EQ(BucketEnd(BucketIndex(10000000, 7)), 10000000u);
}

TEST(TwoDigitBucketsTest, BoundsAreContiguousAndNeverWiderThanATenth) {
  const size_t n = NumBuckets(10);
  for (size_t i = 0; i < n; ++i) {
    const uint64_t end = BucketEnd(i);
    EXPECT_EQ(BucketIndex(end, 10), i) << i;
    if (i > 0) {
      const uint64_t prev = BucketEnd(i - 1);
      ASSERT_LT(prev, end) << i;
      EXPECT_EQ(BucketIndex(prev + 1, 10), i) << i;
      if (end > 100) {
        EXPECT_LE((end - prev) * 10, prev) << i;
      }
    }
  }
  EXPECT_EQ(BucketEnd(n - 1), 10000000000u);
}

TEST(TwoDigitBucketsTest, OutOfRangeGoesToTheLastBucket) {
  const size_t last = NumBuckets(7) - 1;
  EXPECT_EQ(BucketIndex(10000001, 7), last);
  EXPECT_EQ(BucketIndex(UINT64_MAX, 7), last);
  EXPECT_EQ(BucketIndex(UINT64_MAX, 18), NumBuckets(18) - 1);
}

TEST(TwoDigitHistogramTest, EmptyReadsZero) {
  TwoDigitHistogram<7> h;
  EXPECT_EQ(h.Count(), 0u);
  EXPECT_EQ(h.Sum(), 0u);
  EXPECT_EQ(h.Max(), 0u);
  EXPECT_EQ(h.Percentile(0.5), 0u);
  EXPECT_EQ(h.CountAtMost(1000), 0u);
}

TEST(TwoDigitHistogramTest, CountSumMaxAndCumulativeCounts) {
  TwoDigitHistogram<7> h;
  for (uint64_t v : {5u, 50u, 120u, 2500u, 40000u}) {
    h.Add(v);
  }
  EXPECT_EQ(h.Count(), 5u);
  EXPECT_EQ(h.Sum(), 42675u);
  EXPECT_EQ(h.Max(), 40000u);
  EXPECT_EQ(h.CountAtMost(4), 0u);
  EXPECT_EQ(h.CountAtMost(5), 1u);
  EXPECT_EQ(h.CountAtMost(100), 2u);
  EXPECT_EQ(h.CountAtMost(2400), 3u);
  EXPECT_EQ(h.CountAtMost(2500), 4u);
  EXPECT_EQ(h.CountAtMost(10000000), 5u);
}

// A value exactly on a bound counts at that bound (Prometheus `le`), one
// above it does not, for the bounds the metrics endpoint exposes.
TEST(TwoDigitHistogramTest, ValuesOnABoundCountAtThatBound) {
  for (uint64_t bound : {10u, 50u, 100u, 250u, 500u, 1000u, 2500u, 5000u,
                         10000u, 30000u, 60000u, 120000u, 300000u}) {
    TwoDigitHistogram<7> h;
    h.Add(bound);
    h.Add(bound + 1);
    EXPECT_EQ(h.CountAtMost(bound - 1), 0u) << bound;
    EXPECT_EQ(h.CountAtMost(bound), 1u) << bound;
  }
  for (uint64_t bound :
       {1000000u, 2000000u, 5000000u, 10000000u, 20000000u, 50000000u,
        100000000u, 200000000u, 500000000u, 1000000000u}) {
    TwoDigitHistogram<10> h;
    h.Add(bound);
    h.Add(bound + 1);
    EXPECT_EQ(h.CountAtMost(bound - 1), 0u) << bound;
    EXPECT_EQ(h.CountAtMost(bound), 1u) << bound;
  }
}

TEST(TwoDigitHistogramTest, PercentilesStayWithinTheRecordedRange) {
  TwoDigitHistogram<7> h;
  for (uint64_t v = 1; v <= 1000; ++v) {
    h.Add(v);
  }
  // The answer is the upper end of the bucket, within 10% of the value.
  EXPECT_EQ(h.Percentile(0.5), 500u);
  EXPECT_EQ(h.Percentile(0.9), 900u);
  EXPECT_EQ(h.Percentile(0.99), 990u);
  EXPECT_EQ(h.Percentile(1.0), 1000u);

  TwoDigitHistogram<7> small;
  small.Add(7);
  small.Add(42);
  EXPECT_EQ(small.Percentile(0.5), 7u);  // Exact up to 100.
  EXPECT_EQ(small.Percentile(1.0), 42u);

  TwoDigitHistogram<7> one;
  one.Add(12345);
  EXPECT_EQ(one.Percentile(0.5), 12345u);  // Clamped to the max.
}

TEST(TwoDigitHistogramTest, ValuesAboveTheRangeReportTheMax) {
  TwoDigitHistogram<3> h;  // Range ends at 1000.
  h.Add(5000);
  EXPECT_EQ(h.Count(), 1u);
  EXPECT_EQ(h.Percentile(0.5), 5000u);
  EXPECT_EQ(h.CountAtMost(1000), 0u);
}

// The sum stops at UINT64_MAX rather than wrapping to a small number.
TEST(TwoDigitHistogramTest, SumSaturates) {
  TwoDigitHistogram<10> h;
  h.Add(UINT64_MAX - 5);
  h.Add(3);
  EXPECT_EQ(h.Sum(), UINT64_MAX - 2);
  h.Add(10);
  EXPECT_EQ(h.Sum(), UINT64_MAX);
  h.Add(UINT64_MAX);
  EXPECT_EQ(h.Sum(), UINT64_MAX);
  EXPECT_EQ(h.Count(), 4u);
  EXPECT_EQ(h.Max(), UINT64_MAX);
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
  EXPECT_EQ(h.CountAtMost(10000000), h.Count());
}

}  // namespace
}  // namespace pagespeed
