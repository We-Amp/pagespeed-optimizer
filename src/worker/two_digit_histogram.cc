// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/two_digit_histogram.h"

#include <cstddef>
#include <cstdint>

namespace pagespeed::two_digit_buckets {

size_t BucketIndex(uint64_t value, int max_power_of_ten) {
  const size_t last = NumBuckets(max_power_of_ten) - 1;
  if (value < static_cast<uint64_t>(kUnitBuckets)) {
    return static_cast<size_t>(value);
  }
  // Each decade [10^k, 10^(k+1)) for k >= 2 has 90 buckets of width
  // 10^(k-1): the bucket is the value's two leading digits minus 10.
  uint64_t scale = 10;
  size_t base = kUnitBuckets;
  while (value / scale >= 100) {
    scale *= 10;
    base += kBucketsPerDecade;
    if (base > last) {
      return last;
    }
  }
  const size_t index = base + static_cast<size_t>(value / scale) - 10;
  return index > last ? last : index;
}

uint64_t BucketStart(size_t index) {
  if (index < static_cast<size_t>(kUnitBuckets)) {
    return index;
  }
  const size_t above = index - kUnitBuckets;
  uint64_t scale = 10;
  for (size_t i = above / kBucketsPerDecade; i > 0; --i) {
    scale *= 10;
  }
  return (10 + (above % kBucketsPerDecade)) * scale;
}

}  // namespace pagespeed::two_digit_buckets
