// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Small synthetic images that declare dimensions far larger than the bytes
// they carry, for the decode-budget regression tests.  A path that sizes its
// buffers from the header, rather than refusing first, shows up in the
// elapsed time and in the peak resident memory of the test.

#ifndef PAGESPEED_TEST_LIB_IMAGE_OVERSIZED_IMAGE_STUBS_H_
#define PAGESPEED_TEST_LIB_IMAGE_OVERSIZED_IMAGE_STUBS_H_

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace pagespeed::image_compression::test_stubs {

// A 4:2:0 YCbCr JPEG with a complete header (DQT, SOF, DHT, SOS) and no scan
// data.  |progressive| selects SOF2 with a DC-first scan instead of SOF0.
std::string MakeHeaderOnlyJpeg(uint16_t width, uint16_t height,
                               bool progressive);

// A GIF89a with a logical screen of |width| x |height| and |frames| frames,
// each a single pixel.
std::string MakeTinyFrameGif(uint16_t width, uint16_t height, int frames);

// A valid PNG whose every pixel is zero.  The IDAT is deflated as it is
// generated, so neither the result nor building it needs memory in
// proportion to the image.
std::string MakeZeroFilledPng(uint32_t width, uint32_t height, int bit_depth,
                              int color_type);

// Peak resident set size of this process so far, in bytes; 0 where the
// platform does not report it.
uint64_t PeakResidentBytes();

// What a call cost: its wall time, and how much its peak resident memory
// rose while it ran.
struct CallCost {
  double seconds = 0;
  uint64_t peak_resident_growth = 0;
  // False where the platform cannot measure memory in a child process
  // (peak_resident_growth is then 0 and says nothing).
  bool memory_measured = false;
  // True where the child could drop the heap and peak it inherited, so
  // that peak_resident_growth is the call's own and not an underestimate.
  bool peak_reset = false;
};

// True in a build whose sanitizer inflates resident memory (shadow memory,
// allocation quarantine), where a tight bound on peak growth says nothing
// about the code under test.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
inline constexpr bool kResidentMemoryInflated = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || \
    __has_feature(memory_sanitizer) || __has_feature(hwaddress_sanitizer)
inline constexpr bool kResidentMemoryInflated = true;
#else
inline constexpr bool kResidentMemoryInflated = false;
#endif
#else
inline constexpr bool kResidentMemoryInflated = false;
#endif

// True where MeasureInChild measures memory (it forks a child).
#if defined(__linux__) || defined(__APPLE__)
inline constexpr bool kMemoryMeasurable = true;
#else
inline constexpr bool kMemoryMeasurable = false;
#endif

// True where MeasureInChild must be able to reset the child's inherited
// peak (Linux, through /proc/self/clear_refs).  A failed reset there is an
// error in the test environment, not a reason to skip a memory bound.
#if defined(__linux__)
inline constexpr bool kPeakResetExpected = true;
#else
inline constexpr bool kPeakResetExpected = false;
#endif

// A wall-time bound for a refusal, set far above any build's run time so
// it cannot flake on a slow or loaded machine.  It only catches a hang; the
// peak resident memory bound is what tells a refusal from a decode.
inline constexpr double kHeaderRefusalSeconds = 120.0;

// Runs |fn| in a forked child and reports its cost.  The peak resident
// size of a process only ever rises, so in a test binary that has already
// run other tests it says nothing about one call; a fresh child starts its
// peak at what it currently holds, so the growth it reports is the call's
// own.  A child that crashes or is killed reports the maximum cost, so the
// caller's bounds fail.  Where fork() is unavailable the call runs in this
// process and only the time is measured.
CallCost MeasureInChild(const std::function<void()>& fn);

// Measures |fn| in a child (MeasureInChild), then runs it once more in this
// process so the results it captures are visible to the caller.
template <typename Fn>
CallCost MeasureCall(Fn&& fn) {
  const CallCost cost = MeasureInChild(fn);
  std::forward<Fn>(fn)();
  return cost;
}

}  // namespace pagespeed::image_compression::test_stubs

#endif  // PAGESPEED_TEST_LIB_IMAGE_OVERSIZED_IMAGE_STUBS_H_
