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
// compared in parts: the finest scales (at most kVerifyMaxTiledScales of
// them) in tiles of at most about kVerifyTilePixels pixels, and the coarser
// scales on one copy of the whole image downsampled that many times or until
// it fits in a tile, whichever comes first.  VerifyPeakPixels gives the
// largest part.  Up to 16 tiles' worth of pixels (about 33.5 MP) the check
// needs about kVerifyBytesPerPixel * kVerifyTilePixels bytes (about 350 MiB);
// beyond that the downsampled copy, a sixteenth of the image, is the largest
// part: about 3.3 MP and 550 MiB for the largest gray image the decode
// budget admits.  The figure per pixel covers the downsampled pass, which
// also holds its float inputs and measures about 155 bytes per pixel.
// Shared with the worker's memory estimate for a job.
inline constexpr uint64_t kVerifyTilePixels = uint64_t{1} << 21;  // 2 MP
inline constexpr uint64_t kVerifyBytesPerPixel = 175;
// The most scales taken from tiles.  Each tile is scored as an image of its
// own, so the blur near its edges differs slightly from the whole image's;
// the error grows at the coarser scales, where a seam is a larger part of
// the tile, and it raises the score.  Two scales keep it to about a tenth
// of a point.
inline constexpr int kVerifyMaxTiledScales = 2;

namespace quality_verifier_internal {

// Pixels along one dimension after |levels| 2x2 halvings, rounding up as
// the metric's downsampling does.
constexpr uint64_t VerifyHalved(uint64_t extent, int levels) {
  for (int i = 0; i < levels; ++i) extent = (extent + 1) / 2;
  return extent;
}

// For an image larger than |tile_pixels|: how many of its finest scales
// come from tiles, and so how many times the whole image is downsampled
// for the coarser ones.  The fewest that make the downsampled copy fit in a
// tile, but at most |max_tiled_scales|.
constexpr int VerifyTiledScales(uint64_t width, uint64_t height,
                                uint64_t tile_pixels,
                                int max_tiled_scales = kVerifyMaxTiledScales) {
  int levels = 1;
  while (levels < max_tiled_scales &&
         VerifyHalved(width, levels) * VerifyHalved(height, levels) >
             tile_pixels) {
    ++levels;
  }
  return levels;
}

}  // namespace quality_verifier_internal

// The most pixels a quality check of a |width| x |height| image compares at
// once: the whole image up to |tile_pixels|, otherwise the larger of a tile
// and the downsampled copy.  Never smaller for a larger image in either
// dimension, so it bounds the check of any resized copy too.
constexpr uint64_t VerifyPeakPixels(uint64_t width, uint64_t height,
                                    uint64_t tile_pixels = kVerifyTilePixels) {
  const uint64_t pixels = width * height;
  if (pixels <= tile_pixels) return pixels;
  const int levels =
      quality_verifier_internal::VerifyTiledScales(width, height, tile_pixels);
  const uint64_t coarse =
      quality_verifier_internal::VerifyHalved(width, levels) *
      quality_verifier_internal::VerifyHalved(height, levels);
  return coarse > tile_pixels ? coarse : tile_pixels;
}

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
// Images larger than kVerifyTilePixels are compared in parts (see
// ComputeSSIMULACRA2Tiled); the score can then differ very slightly from a
// whole-image comparison.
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
// metric: the finest VerifyTiledScales scales tile by tile
// (PlanVerifyTiles), and the coarser scales on the whole image, first
// converted to linear light by the metric's own colour code and
// downsampled that many times the way the metric does it, so those scales
// are bit for bit the whole-image comparison's.  The per-scale
// statistics are means and 4-norms over the pixels of their scale; the
// tiles' means combine exactly as pixel-weighted means, and their 4-norms
// exactly as pixel-weighted means of fourth powers, before the root.  Only
// the blur near tile edges differs from a whole-image comparison, and only
// at the tiled scales.  |max_tiled_scales| is for tests; callers keep the
// default.
std::optional<float> ComputeSSIMULACRA2Tiled(
    const uint8_t* original, const uint8_t* encoded, uint32_t width,
    uint32_t height, int bpp, uint64_t tile_pixels, MessageHandler* handler,
    int max_tiled_scales = kVerifyMaxTiledScales);

}  // namespace quality_verifier_internal

}  // namespace pagespeed

#endif  // PAGESPEED_LIB_IMAGE_QUALITY_VERIFIER_H_
