// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - SSIMULACRA2 Perceptual Quality Verification
//
// Wraps the SSIMULACRA2 metric from the JPEG XL project to measure
// perceptual similarity between original and encoded images.
// Score range: 90+ imperceptible, 70-90 high quality (web),
//              50-70 acceptable, <50 noticeable artifacts.

#ifndef PAGESPEED_LIB_IMAGE_QUALITY_VERIFIER_H_
#define PAGESPEED_LIB_IMAGE_QUALITY_VERIFIER_H_

#include <cstdint>
#include <optional>
#include <vector>

namespace pagespeed {

class MessageHandler;

// Memory of a quality check.  The metric holds up to about
// kVerifyBytesPerPixel bytes for every pixel it compares at once (float
// working images of both inputs, plus the copies this wrapper makes).  Images
// of up to kVerifyTilePixels pixels are compared whole; larger ones are
// compared in parts of at most about that size, so the check needs about
// kVerifyBytesPerPixel * kVerifyTilePixels bytes (about 300 MiB) whatever
// the image size.  The figure covers the largest part: the coarse-scale
// pass on a downsampled copy near the tile size also holds its float
// inputs.  Shared with the worker's memory estimate for a job.
inline constexpr uint64_t kVerifyTilePixels = uint64_t{1} << 21;  // 2 MP
inline constexpr uint64_t kVerifyBytesPerPixel = 150;

// Compute SSIMULACRA2 score between original and encoded images.
// Both buffers must be sRGB uint8 pixels (RGB or RGBA).
//
// Parameters:
//   original  - pointer to original pixel data
//   encoded   - pointer to encoded-then-decoded pixel data
//   width     - image width in pixels
//   height    - image height in pixels
//   bpp       - bytes per pixel (3=RGB, 4=RGBA, 1=Gray)
//   handler   - message handler for logging (may be null)
//
// Returns the SSIMULACRA2 score (higher=better), or nullopt when the
// metric could not run (null buffer, zero/unsupported dimensions or bpp,
// a sub-8x8 image, or an internal computation failure). Typical range:
// 90+ imperceptible, 70-90 high quality, <50 noticeable. Scores can go
// negative for very different images -- a negative return value IS a
// verdict, which is why the error channel has to be a separate sentinel
// rather than a reserved score (#1382): the caller must never read a
// metric failure as a catastrophic measurement, or vice versa.
//
// Images larger than kVerifyTilePixels are compared in parts of at most
// that size (see ComputeSSIMULACRA2Tiled); the score can then differ from a
// whole-image comparison by a few tenths of a point.
std::optional<float> ComputeSSIMULACRA2(const uint8_t* original,
                                        const uint8_t* encoded, uint32_t width,
                                        uint32_t height, int bpp,
                                        MessageHandler* handler);

namespace quality_verifier_internal {

// A rectangle of the image, in pixels.
struct VerifyTile {
  uint32_t x = 0;
  uint32_t y = 0;
  uint32_t width = 0;
  uint32_t height = 0;
};

// Splits a |width| x |height| image into tiles of about |tile_pixels|
// pixels: one tile when the image has at most that many, otherwise bands
// across the full width, split into columns of at most 8192 pixels in wider
// images, and narrower ones where a short image cannot be cut into shorter
// bands.  No tile has more than |tile_pixels| pixels, unless |tile_pixels|
// is below what the shortest runs allow (runs keep at least 8 units of 32
// pixels and can reach 15, so a tile can be up to 480 x 480); at the
// default size every tile fits.  Tile origins are multiples of 32, so the
// metric's 2x2 pyramid sees the same pixel grid at every scale as it does
// on the whole image, and every tile is at least 256 pixels in each
// dimension it does not span, so it yields as many scales as the whole
// image.  Tiles cover the image exactly once, in row-major order.
std::vector<VerifyTile> PlanVerifyTiles(uint32_t width, uint32_t height,
                                        uint64_t tile_pixels);

// ComputeSSIMULACRA2 with the tile size as a parameter.  An image larger
// than |tile_pixels| is compared in two parts, each through the unmodified
// metric: the fine scales tile by tile (PlanVerifyTiles), and the coarse
// scales on the whole image, first downsampled the way the metric does it
// until it fits in one tile.  Every statistic is a mean over the pixels of
// its scale, so the tiles' statistics combine exactly by pixel-weighted
// mean; only the blur near tile edges differs from a whole-image
// comparison, and only at the fine scales.
std::optional<float> ComputeSSIMULACRA2Tiled(const uint8_t* original,
                                             const uint8_t* encoded,
                                             uint32_t width, uint32_t height,
                                             int bpp, uint64_t tile_pixels,
                                             MessageHandler* handler);

}  // namespace quality_verifier_internal

}  // namespace pagespeed

#endif  // PAGESPEED_LIB_IMAGE_QUALITY_VERIFIER_H_
