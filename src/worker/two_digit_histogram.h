// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// A lock-free histogram for whole-number values that span several orders of
// magnitude, such as job durations and memory sizes.
//
// Every bucket includes its upper end.  Up to 100 each bucket holds one
// value: {0}, {1}, ..., {100}.  Above 100 the buckets are two significant
// digits wide up to 10^kMaxPowerOfTen: (100, 110], (110, 120], ...,
// (990, 1000], (1000, 1100], and so on.  A bucket above 100 is never wider
// than a tenth of its lower end, so a percentile read from the buckets is
// exact up to 100 and within 10% of the recorded value above, inside the
// range.  Values above the range go to the last bucket, where a percentile
// reports the largest value recorded.
//
// Because a bucket includes its upper end, the number of values at or below
// any bucket end is exact: this is what a Prometheus `le` bucket counts.
//
// Add() is safe from any thread (relaxed atomics).  Readers see each counter
// atomically but not the set as one snapshot; a reader racing a writer may
// see the count and a bucket differ by the in-flight Add, which is fine for
// statistics.  The sum saturates at UINT64_MAX instead of wrapping.

#ifndef SRC_WORKER_TWO_DIGIT_HISTOGRAM_H_
#define SRC_WORKER_TWO_DIGIT_HISTOGRAM_H_

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace pagespeed {

// Bucket arithmetic, shared by every TwoDigitHistogram size.
namespace two_digit_buckets {

// One bucket per value from 0 to 100 inclusive.
inline constexpr int kUnitBuckets = 101;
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
// 10^max_power_of_ten; values above that bound map to the last bucket.
size_t BucketIndex(uint64_t value, int max_power_of_ten);

// Upper end of bucket `index`, the largest value it holds; the bucket holds
// the values above BucketEnd(index - 1) up to this.  For the last bucket
// this is the top of the range, 10^max_power_of_ten, though that bucket also
// holds the values above it.
uint64_t BucketEnd(size_t index);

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
    uint64_t sum = sum_.load(std::memory_order_relaxed);
    uint64_t next = 0;
    do {
      next = std::numeric_limits<uint64_t>::max() - sum < value
                 ? std::numeric_limits<uint64_t>::max()
                 : sum + value;
    } while (!sum_.compare_exchange_weak(sum, next, std::memory_order_relaxed));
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

  // Number of recorded values at or below `bound`.  Exact for every bucket
  // end (any whole number up to 100, any two-significant-digit number from
  // there up) strictly below the top of the range; otherwise it counts the
  // values in the buckets that end at or below `bound`.  The last bucket
  // also holds the values above the range, so it is never counted.
  [[nodiscard]] uint64_t CountAtMost(uint64_t bound) const {
    uint64_t total = 0;
    for (size_t i = 0; i + 1 < kNumBuckets; ++i) {
      if (two_digit_buckets::BucketEnd(i) > bound) {
        break;
      }
      total += buckets_[i].load(std::memory_order_relaxed);
    }
    return total;
  }

  // The value at quantile `q` (0..1): the upper end of the bucket that holds
  // it, never above the largest value recorded.  0 when empty.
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
        const uint64_t end = two_digit_buckets::BucketEnd(i);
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
