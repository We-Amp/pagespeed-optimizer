// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "test/lib/image/oversized_image_stubs.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

#include "gtest/gtest.h"

namespace {

namespace stubs = pagespeed::image_compression::test_stubs;

constexpr size_t kMiB = size_t{1} << 20;

// Allocates |bytes| and touches every page, so it counts as resident.
void HoldResident(size_t bytes) {
  std::unique_ptr<char[]> block(new char[bytes]);
  std::memset(block.get(), 1, bytes);
  // Keep the stores observable.
  volatile char sink = block[bytes - 1];
  (void)sink;
}

// The memory bound the decode-budget tests assert is only meaningful if the
// measurement sees a call's own allocation even after this process has
// already peaked higher, which is the normal state of a shared test binary.
TEST(OversizedImageStubsTest, MeasureCallSeesTheCallsOwnPeak) {
  HoldResident(256 * kMiB);  // Raise this process's lifetime peak first.
  const stubs::CallCost cost =
      stubs::MeasureCall([] { HoldResident(64 * kMiB); });
  if (!cost.memory_measured) {
    GTEST_SKIP() << "no child-process memory measurement on this platform";
  }
  EXPECT_GE(cost.peak_resident_growth, 60 * kMiB);
  EXPECT_LT(cost.peak_resident_growth, 200 * kMiB);

  const stubs::CallCost idle = stubs::MeasureCall([] {});
  EXPECT_LT(idle.peak_resident_growth, 16 * kMiB);
}

// The result a measured call captures is visible to the caller.
TEST(OversizedImageStubsTest, MeasureCallKeepsTheCallersResult) {
  int calls = 0;
  stubs::MeasureCall([&] { ++calls; });
  EXPECT_GE(calls, 1);
}

}  // namespace
