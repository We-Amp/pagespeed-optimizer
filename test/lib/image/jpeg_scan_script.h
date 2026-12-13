// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

// Test helpers that encode small progressive JPEGs with a chosen number of
// scans, for exercising the decoder's scan limit (kMaxJpegScans).

#ifndef PAGESPEED_TEST_LIB_IMAGE_JPEG_SCAN_SCRIPT_H_
#define PAGESPEED_TEST_LIB_IMAGE_JPEG_SCAN_SCRIPT_H_

#include <string>

namespace pagespeed::image_compression {

// The most scans EncodeGrayJpegWithScans can produce. The encoder accepts at
// most 252 AC scans in one image, so a grayscale image tops out at one DC
// first scan plus ten DC refinement scans, and 252 AC scans: 263, which is
// above kMaxJpegScans.
inline constexpr int kMaxEncodableJpegScans = 263;

// Encodes a width x height grayscale progressive JPEG with exactly
// `num_scans` scans (64 <= num_scans <= kMaxEncodableJpegScans), using a
// valid scan script. Returns an empty string if encoding fails or
// `num_scans` is out of range.
std::string EncodeGrayJpegWithScans(int num_scans, int width = 64,
                                    int height = 64);

// Encodes a width x height RGB JPEG with the encoder's standard progressive
// scan script (jpeg_simple_progression). Returns an empty string on failure.
std::string EncodeStandardProgressiveJpeg(int width = 64, int height = 64);

}  // namespace pagespeed::image_compression

#endif  // PAGESPEED_TEST_LIB_IMAGE_JPEG_SCAN_SCRIPT_H_
