// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// A lock-free histogram for values that span several orders of magnitude,
// such as job durations and memory sizes.
//
// Buckets are one unit wide below 100 and two significant digits wide from
// there up to 10^kMaxPowerOfTen: [0, 1), ..., [99, 100), [100, 110),
// [110, 120), ..., [1000, 1100), and so on.  A bucket is never wider than a
// tenth of its lower bound, so a percentile read from the buckets is within
// 10% of the recorded value.  Values at or above the upper bound go to the
// last bucket.  This is the layout of the two-digit histograms elsewhere in
// PageSpeed, so the numbers read the same way.
//
// Add() is safe from any thread (relaxed atomics).  Readers see each counter
// atomically but not the set as one snapshot; a reader racing a writer may
// see the count and a bucket differ by the in-flight Add, which is fine for
// statistics.

#ifndef SRC_WORKER_TWO_DIGIT_HISTOGRAM_H_
#define SRC_WORKER_TWO_DIGIT_HISTOGRAM_H_

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace pagespeed {

// Bucket arithmetic, shared by every TwoDigitHistogram size.
namespace two_digit_buckets {

inline constexpr int kUnitBuckets = 100;
inline constexpr int kBucketsPerDecade = 90;
inline constexpr int kMinPowerOfTen = 2;
// Whole numbers up to 10^18 fit in a uint64_t.
inline constexpr int kMaxPowerOfTen = 18;

constexpr size_t NumBuckets(int max_power_of_ten) {
  return static_cast<size_t>(kUnitBuckets) +
         (static_cast<size_t>(kBucketsPerDecade) *
          static_cast<size_t>(max_power_of_ten - kMinPowerOfTen));
}

// Index of the bucket for `value` in a layout that ends at
// 10^max_power_of_ten; values at or above that bound map to the last bucket.
size_t BucketIndex(uint64_t value, int max_power_of_ten);

// Lower bound of bucket `index`.  For the index one past the last bucket this
// is the upper bound of the range, 10^max_power_of_ten.
uint64_t BucketStart(size_t index);

}  // namespace two_digit_buckets

template <int kMaxPowerOfTen>
class TwoDigitHistogram {
  static_assert(kMaxPowerOfTen >= two_digit_buckets::kMinPowerOfTen &&
                    kMaxPowerOfTen <= two_digit_buckets::kMaxPowerOfTen,
                "unsupported two-digit histogram range");

 public:
  static constexpr size_t kNumBuckets =
      two_digit_buckets::NumBuckets(kMaxPowerOfTen);

  void Add(uint64_t value) {
    buckets_[two_digit_buckets::BucketIndex(value, kMaxPowerOfTen)].fetch_add(
        1, std::memory_order_relaxed);
    count_.fetch_add(1, std::memory_order_relaxed);
    sum_.fetch_add(value, std::memory_order_relaxed);
    uint64_t seen = max_.load(std::memory_order_relaxed);
    while (value > seen && !max_.compare_exchange_weak(
                               seen, value, std::memory_order_relaxed)) {
    }
  }

  [[nodiscard]] uint64_t Count() const {
    return count_.load(std::memory_order_relaxed);
  }
  [[nodiscard]] uint64_t Sum() const {
    return sum_.load(std::memory_order_relaxed);
  }
  [[nodiscard]] uint64_t Max() const {
    return max_.load(std::memory_order_relaxed);
  }

  // Number of recorded values below `bound`.  Exact when `bound` is a bucket
  // boundary (any whole number below 100, any two-significant-digit number
  // from there up) below the top of the range; otherwise it counts the
  // values in the buckets that end at or below `bound`.  The last bucket
  // also holds the values above the range, so it is never counted.
  [[nodiscard]] uint64_t CountBelow(uint64_t bound) const {
    uint64_t total = 0;
    for (size_t i = 0; i + 1 < kNumBuckets; ++i) {
      if (two_digit_buckets::BucketStart(i + 1) > bound) {
        break;
      }
      total += buckets_[i].load(std::memory_order_relaxed);
    }
    return total;
  }

  // The value at quantile `q` (0..1): the upper bound of the bucket that
  // holds it, never above the largest value recorded.  0 when empty.
  [[nodiscard]] uint64_t Percentile(double q) const {
    const uint64_t n = Count();
    if (n == 0) {
      return 0;
    }
    if (q < 0) {
      q = 0;
    }
    if (q > 1) {
      q = 1;
    }
    // Rank of the value, 1-based: the smallest r with r >= q * n.
    auto rank = static_cast<uint64_t>(q * static_cast<double>(n));
    if (static_cast<double>(rank) < q * static_cast<double>(n)) {
      ++rank;
    }
    if (rank == 0) {
      rank = 1;
    }
    uint64_t seen = 0;
    const uint64_t max = Max();
    for (size_t i = 0; i < kNumBuckets; ++i) {
      seen += buckets_[i].load(std::memory_order_relaxed);
      if (seen >= rank) {
        if (i + 1 == kNumBuckets) {
          return max;  // The last bucket also holds the values above it.
        }
        const uint64_t end = two_digit_buckets::BucketStart(i + 1);
        return end < max ? end : max;
      }
    }
    return max;
  }

 private:
  std::array<std::atomic<uint64_t>, kNumBuckets> buckets_{};
  std::atomic<uint64_t> count_{0};
  std::atomic<uint64_t> sum_{0};
  std::atomic<uint64_t> max_{0};
};

}  // namespace pagespeed

#endif  // SRC_WORKER_TWO_DIGIT_HISTOGRAM_H_
