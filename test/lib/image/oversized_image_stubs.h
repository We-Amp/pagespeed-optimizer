// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Small synthetic images that declare dimensions far larger than the bytes
// they carry, for the decode-budget regression tests.  A path that sizes its
// buffers from the header, rather than refusing first, shows up in the
// elapsed time and in the peak resident memory of the test.

#ifndef PAGESPEED_TEST_LIB_IMAGE_OVERSIZED_IMAGE_STUBS_H_
#define PAGESPEED_TEST_LIB_IMAGE_OVERSIZED_IMAGE_STUBS_H_

#include <chrono>
#include <cstdint>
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

// What a call cost: its wall time, and how far it raised the peak resident
// memory of the process.  The peak never goes down, so the growth is a lower
// bound on what the call itself held at once; a call that allocates in
// proportion to a giant declared size still shows up in it.
struct CallCost {
  double seconds = 0;
  uint64_t peak_resident_growth = 0;
};

// A generous wall-time bound for a refusal that reads only a header, loose
// enough for sanitizer and emulated builds.
inline constexpr double kHeaderRefusalSeconds = 5.0;

template <typename Fn>
CallCost MeasureCall(Fn&& fn) {
  const uint64_t peak_before = PeakResidentBytes();
  const auto start = std::chrono::steady_clock::now();
  std::forward<Fn>(fn)();
  CallCost cost;
  cost.seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start)
          .count();
  const uint64_t peak_after = PeakResidentBytes();
  cost.peak_resident_growth =
      peak_after > peak_before ? peak_after - peak_before : 0;
  return cost;
}

}  // namespace pagespeed::image_compression::test_stubs

#endif  // PAGESPEED_TEST_LIB_IMAGE_OVERSIZED_IMAGE_STUBS_H_
