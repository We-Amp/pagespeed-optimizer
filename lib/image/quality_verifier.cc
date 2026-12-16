// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - SSIMULACRA2 Perceptual Quality Verification

#include "lib/image/quality_verifier.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "lib/base/message_handler.h"
#include "lib/base/rect.h"
#include "lib/cms/cms_interface.h"
#include "lib/cms/color_encoding_internal.h"
#include "lib/extras/codestream_header.h"
#include "lib/extras/image.h"
#include "lib/extras/image_color_transform.h"
#include "lib/extras/packed_image.h"
#include "lib/extras/packed_image_convert.h"
#include "tools/no_memory_manager.h"
#include "tools/ssimulacra2.h"

// The metric's default colour management, declared in lib/cms/cms.h.  That
// header also includes an export header the build generates, which tools
// reading the sources alone (the linter) cannot find, so the one function
// used here is declared directly; the generated export macro is empty.
extern "C" const JxlCmsInterface* JxlGetDefaultCms();

namespace pagespeed {

namespace {

using quality_verifier_internal::VerifyHalved;
using quality_verifier_internal::VerifyTile;

// Tile origins are multiples of this many pixels: the metric halves the
// image five times, so a 32-aligned origin keeps every scale's 2x2 grid in
// step with the whole image's.
constexpr uint32_t kTileAlign = 32;
// The metric stops at a scale that has fewer than 8 rows or columns; a
// tile of at least 8 alignment units (256 pixels, or 225 for the last,
// partial unit) has all six scales, as does any image that large.
constexpr uint32_t kMinTileUnits = 8;

// Splits |extent| pixels into runs of whole alignment units (the last one
// partial), at most |max_units| units each where that leaves every run at
// least kMinTileUnits; otherwise into as many runs of at least that size as
// fit.  Longer runs come first, so the run that ends in the partial unit is
// one of the shorter ones.
std::vector<std::pair<uint32_t, uint32_t>> SplitExtent(uint32_t extent,
                                                       uint64_t max_units) {
  const uint64_t units = (uint64_t{extent} + kTileAlign - 1) / kTileAlign;
  if (units <= max_units) return {{0, extent}};
  uint64_t count = (units + max_units - 1) / max_units;
  if (units / count < kMinTileUnits) {
    count = std::max<uint64_t>(1, units / kMinTileUnits);
  }
  const uint64_t base = units / count;
  const uint64_t extra = units % count;
  std::vector<std::pair<uint32_t, uint32_t>> runs;
  runs.reserve(count);
  uint64_t start = 0;
  for (uint64_t i = 0; i < count; ++i) {
    const uint64_t run_units = base + (i < extra ? 1 : 0);
    const uint64_t end =
        std::min<uint64_t>(extent, start + (run_units * kTileAlign));
    runs.emplace_back(static_cast<uint32_t>(start),
                      static_cast<uint32_t>(end - start));
    start = end;
  }
  return runs;
}

// Build a PackedPixelFile from a |width| x |height| rectangle of raw sRGB
// uint8 pixels whose rows are |stride| bytes apart.
// Returns false on failure.
bool BuildPPF(const uint8_t* pixels, size_t stride, uint32_t width,
              uint32_t height, int bpp, jxl::extras::PackedPixelFile* ppf) {
  // Only RGB (3) and RGBA (4) are supported by SSIMULACRA2.
  // For grayscale (1), we expand to RGB.
  uint32_t num_channels = (bpp == 1) ? 3 : static_cast<uint32_t>(bpp);
  bool has_alpha = (bpp == 4);

  JxlPixelFormat format;
  format.num_channels = num_channels;
  format.data_type = JXL_TYPE_UINT8;
  format.endianness = JXL_NATIVE_ENDIAN;
  format.align = 0;

  auto image_or = jxl::extras::PackedImage::Create(width, height, format);
  if (!image_or.ok()) return false;
  auto image = std::move(image_or).value_();

  auto* dst = static_cast<uint8_t*>(image.pixels());
  const size_t dst_row = static_cast<size_t>(width) * num_channels;
  for (uint32_t y = 0; y < height; ++y) {
    const uint8_t* src_row = pixels + (y * stride);
    uint8_t* dst_px = dst + (y * dst_row);
    if (bpp == 1) {
      // Expand grayscale to RGB.
      for (uint32_t x = 0; x < width; ++x) {
        const uint8_t gray = src_row[x];
        dst_px[(x * 3) + 0] = gray;
        dst_px[(x * 3) + 1] = gray;
        dst_px[(x * 3) + 2] = gray;
      }
    } else {
      memcpy(dst_px, src_row, dst_row);
    }
  }

  // Set up basic info.
  memset(&ppf->info, 0, sizeof(ppf->info));
  ppf->info.xsize = width;
  ppf->info.ysize = height;
  ppf->info.bits_per_sample = 8;
  ppf->info.exponent_bits_per_sample = 0;
  ppf->info.num_color_channels = 3;
  ppf->info.num_extra_channels = has_alpha ? 1 : 0;
  ppf->info.alpha_bits = has_alpha ? 8 : 0;

  // sRGB color encoding (set manually since JxlColorEncodingSetToSRGB
  // may not be available as a free function).
  memset(&ppf->color_encoding, 0, sizeof(ppf->color_encoding));
  ppf->color_encoding.color_space = JXL_COLOR_SPACE_RGB;
  ppf->color_encoding.white_point = JXL_WHITE_POINT_D65;
  ppf->color_encoding.primaries = JXL_PRIMARIES_SRGB;
  ppf->color_encoding.transfer_function = JXL_TRANSFER_FUNCTION_SRGB;
  ppf->color_encoding.rendering_intent = JXL_RENDERING_INTENT_PERCEPTUAL;

  // Add the frame.
  ppf->frames.clear();
  jxl::extras::PackedFrame frame(std::move(image));
  ppf->frames.push_back(std::move(frame));

  return true;
}

// The metric's per-scale statistics for one rectangle of both images.
std::optional<Msssim> ComputeTileStatistics(const uint8_t* original,
                                            const uint8_t* encoded,
                                            size_t stride, const VerifyTile& t,
                                            int bpp, MessageHandler* handler) {
  const size_t offset =
      (static_cast<size_t>(t.y) * stride) + (static_cast<size_t>(t.x) * bpp);
  jxl::extras::PackedPixelFile orig_ppf;
  jxl::extras::PackedPixelFile dist_ppf;

  if (!BuildPPF(original + offset, stride, t.width, t.height, bpp, &orig_ppf)) {
    if (handler != nullptr) {
      handler->Warning("SSIMULACRA2: failed to build original PPF");
    }
    return std::nullopt;
  }

  if (!BuildPPF(encoded + offset, stride, t.width, t.height, bpp, &dist_ppf)) {
    if (handler != nullptr) {
      handler->Warning("SSIMULACRA2: failed to build distorted PPF");
    }
    return std::nullopt;
  }

  // Call the global ::ComputeSSIMULACRA2 from jpegli tools.
  auto result = ::ComputeSSIMULACRA2(orig_ppf, dist_ppf);
  if (!result.ok()) {
    if (handler != nullptr) {
      handler->Warning("SSIMULACRA2: computation failed");
    }
    return std::nullopt;
  }
  return std::move(result).value_();
}

// The metric's scales: the image is halved this many times at most.
constexpr int kMetricScales = 6;

// 8-bit sRGB to linear light, per colour channel, exactly as the metric
// converts its 8-bit input: the same conversion and colour transform,
// run on every 8-bit value once.  The metric's own linear values carry the
// rounding of its colour code on this machine; a downsampled copy built
// from them is bit for bit the image the metric downsamples itself, so the
// coarse scales match a whole-image comparison exactly instead of drawing
// their own rounding noise.  Empty when the conversion fails.
using LinearTable = std::array<std::array<float, 256>, 3>;
const std::optional<LinearTable>& MetricSrgbToLinear() {
  static const std::optional<LinearTable> table =
      []() -> std::optional<LinearTable> {
    std::array<uint8_t, size_t{256} * 3> ramp{};
    for (size_t i = 0; i < 256; ++i) {
      for (size_t c = 0; c < 3; ++c) {
        ramp[(i * 3) + c] = static_cast<uint8_t>(i);
      }
    }
    jxl::extras::PackedPixelFile ppf;
    if (!BuildPPF(ramp.data(), ramp.size(), 256, 1, 3, &ppf)) {
      return std::nullopt;
    }
    auto image_or =
        jxl::Image3F::Create(jpegxl::tools::NoMemoryManager(), 256, 1);
    if (!image_or.ok()) return std::nullopt;
    jxl::Image3F image = std::move(image_or).value_();
    if (!jxl::extras::ConvertPackedPixelFileToImage3F(ppf, &image, nullptr)) {
      return std::nullopt;
    }
    jxl::ColorEncoding current;
    if (!jxl::extras::GetColorEncoding(ppf, &current)) return std::nullopt;
    const jxl::ColorEncoding& linear = jxl::ColorEncoding::LinearSRGB(false);
    if (!current.SameColorEncoding(linear) &&
        !jxl::ApplyColorTransform(current,
                                  jxl::extras::GetIntensityTarget(ppf, current),
                                  image, nullptr, jxl::Rect(image), linear,
                                  *JxlGetDefaultCms(), nullptr, &image)) {
      return std::nullopt;
    }
    LinearTable t{};
    for (size_t c = 0; c < 3; ++c) {
      const float* row = image.ConstPlaneRow(c, 0);
      std::copy_n(row, 256, t[c].begin());
    }
    return t;
  }();
  return table;
}

// One 2x2 box downsampling of a planar float image of |width| x |height|
// held in |planes| (rows |width| apart), in place, exactly as the metric
// does it: the last row and column are repeated at odd edges, and the four
// samples are summed in the same order.  Updates the dimensions.
void DownsampleInPlace(std::array<std::vector<float>, 3>& planes,
                       uint64_t* width, uint64_t* height) {
  const uint64_t in_w = *width;
  const uint64_t in_h = *height;
  const uint64_t out_w = (in_w + 1) / 2;
  const uint64_t out_h = (in_h + 1) / 2;
  for (std::vector<float>& plane : planes) {
    for (uint64_t oy = 0; oy < out_h; ++oy) {
      for (uint64_t ox = 0; ox < out_w; ++ox) {
        float sum = 0.0f;
        for (uint64_t iy = 0; iy < 2; ++iy) {
          for (uint64_t ix = 0; ix < 2; ++ix) {
            const uint64_t x = std::min((ox * 2) + ix, in_w - 1);
            const uint64_t y = std::min((oy * 2) + iy, in_h - 1);
            sum += plane[(y * in_w) + x];
          }
        }
        // Rows only move up and left, so nothing unread is overwritten.
        plane[(oy * out_w) + ox] = sum * 0.25f;
      }
    }
  }
  *width = out_w;
  *height = out_h;
}

// The whole image, converted to linear light and downsampled |levels|
// times as the metric does it, as a float linear-sRGB PackedPixelFile:
// given to the metric, its scales are the whole image's scales |levels|
// and up.  Built a block of rows and columns at a time, at most
// |tile_pixels| pixels, so the image is never held at full resolution in
// float.  Like the metric, which reads only the colour channels
// (ConvertPackedPixelFileToImage3F), it ignores alpha.
bool BuildDownsampledPPF(const uint8_t* pixels, uint32_t width, uint32_t height,
                         int bpp, int levels, uint64_t tile_pixels,
                         jxl::extras::PackedPixelFile* ppf) {
  // Multiples of 2^levels, so that interior blocks halve evenly; only the
  // last block in each direction holds the image's own edge.
  constexpr uint32_t kBlockRows = 32;
  const auto block_columns = static_cast<uint32_t>(std::min<uint64_t>(
      width, std::max<uint64_t>(kTileAlign, tile_pixels / kBlockRows /
                                                kTileAlign * kTileAlign)));
  const uint64_t out_w = VerifyHalved(width, levels);
  const uint64_t out_h = VerifyHalved(height, levels);

  JxlPixelFormat format;
  format.num_channels = 3;
  format.data_type = JXL_TYPE_FLOAT;
  format.endianness = JXL_NATIVE_ENDIAN;
  format.align = 0;
  auto image_or = jxl::extras::PackedImage::Create(out_w, out_h, format);
  if (!image_or.ok()) return false;
  auto image = std::move(image_or).value_();
  auto* out = static_cast<float*>(image.pixels());

  const std::optional<LinearTable>& linear = MetricSrgbToLinear();
  if (!linear.has_value()) return false;
  const size_t stride = static_cast<size_t>(width) * bpp;
  std::array<std::vector<float>, 3> block;
  for (std::vector<float>& plane : block) {
    plane.resize(static_cast<size_t>(block_columns) * kBlockRows);
  }
  for (uint32_t y0 = 0; y0 < height; y0 += kBlockRows) {
    const uint32_t rows = std::min(kBlockRows, height - y0);
    const uint64_t out_y0 = VerifyHalved(y0, levels);
    for (uint32_t x0 = 0; x0 < width; x0 += block_columns) {
      const uint32_t columns = std::min(block_columns, width - x0);
      for (uint32_t y = 0; y < rows; ++y) {
        const uint8_t* src = pixels + ((static_cast<size_t>(y0) + y) * stride) +
                             (static_cast<size_t>(x0) * bpp);
        for (uint32_t x = 0; x < columns; ++x) {
          const size_t at = (static_cast<size_t>(y) * columns) + x;
          const uint8_t* px = src + (static_cast<size_t>(x) * bpp);
          for (size_t c = 0; c < 3; ++c) {
            block[c][at] = (*linear)[c][px[bpp == 1 ? 0 : c]];
          }
        }
      }
      uint64_t w = columns;
      uint64_t h = rows;
      for (int i = 0; i < levels; ++i) DownsampleInPlace(block, &w, &h);
      const uint64_t out_x0 = VerifyHalved(x0, levels);
      for (uint64_t y = 0; y < h; ++y) {
        float* dst = out + ((((out_y0 + y) * out_w) + out_x0) * 3);
        for (uint64_t x = 0; x < w; ++x) {
          for (size_t c = 0; c < 3; ++c) {
            dst[(x * 3) + c] = block[c][(y * w) + x];
          }
        }
      }
    }
  }

  memset(&ppf->info, 0, sizeof(ppf->info));
  ppf->info.xsize = out_w;
  ppf->info.ysize = out_h;
  ppf->info.bits_per_sample = 32;
  ppf->info.exponent_bits_per_sample = 8;
  ppf->info.num_color_channels = 3;

  memset(&ppf->color_encoding, 0, sizeof(ppf->color_encoding));
  ppf->color_encoding.color_space = JXL_COLOR_SPACE_RGB;
  ppf->color_encoding.white_point = JXL_WHITE_POINT_D65;
  ppf->color_encoding.primaries = JXL_PRIMARIES_SRGB;
  ppf->color_encoding.transfer_function = JXL_TRANSFER_FUNCTION_LINEAR;
  ppf->color_encoding.rendering_intent = JXL_RENDERING_INTENT_PERCEPTUAL;

  ppf->frames.clear();
  jxl::extras::PackedFrame frame(std::move(image));
  ppf->frames.push_back(std::move(frame));
  return true;
}

// Running pixel-weighted sums of the per-scale statistics of several tiles.
// Each statistic is a mean over the pixels of its scale: odd entries are
// 4-norms, mean(d^4)^(1/4), and are summed as d^4 so that the combination
// is exact; even entries are plain means.
class TileStatisticsSum {
 public:
  // Adds the first |max_scales| scales of one tile's statistics.  Returns
  // false when the tile has a different number of them from the tiles
  // before it.
  bool Add(const Msssim& m, const VerifyTile& t, size_t max_scales) {
    const size_t scales = std::min(m.scales.size(), max_scales);
    if (sums_.empty()) {
      sums_.resize(scales);
      pixels_.assign(scales, 0.0);
    } else if (scales != sums_.size()) {
      return false;
    }
    uint64_t w = t.width;
    uint64_t h = t.height;
    for (size_t s = 0; s < scales; ++s) {
      const auto n = static_cast<double>(w * h);
      pixels_[s] += n;
      AddEntries(m.scales[s].avg_ssim, sums_[s].avg_ssim, n);
      AddEntries(m.scales[s].avg_edgediff, sums_[s].avg_edgediff, n);
      w = (w + 1) / 2;
      h = (h + 1) / 2;
    }
    return true;
  }

  // The statistics of the union of the tiles added.
  [[nodiscard]] Msssim Combined() const {
    Msssim out;
    out.scales.resize(sums_.size());
    for (size_t s = 0; s < sums_.size(); ++s) {
      Normalize(sums_[s].avg_ssim, out.scales[s].avg_ssim, pixels_[s]);
      Normalize(sums_[s].avg_edgediff, out.scales[s].avg_edgediff, pixels_[s]);
    }
    return out;
  }

 private:
  template <size_t N>
  static void AddEntries(const double (&in)[N], double (&sum)[N], double n) {
    for (size_t i = 0; i < N; ++i) {
      const double v = in[i];
      sum[i] += n * ((i % 2 == 1) ? v * v * v * v : v);
    }
  }

  template <size_t N>
  static void Normalize(const double (&sum)[N], double (&out)[N], double n) {
    for (size_t i = 0; i < N; ++i) {
      const double mean = n > 0 ? sum[i] / n : 0.0;
      out[i] = (i % 2 == 1) ? std::sqrt(std::sqrt(mean)) : mean;
    }
  }

  std::vector<MsssimScale> sums_;
  std::vector<double> pixels_;
};

bool ValidArguments(const uint8_t* original, const uint8_t* encoded,
                    uint32_t width, uint32_t height, int bpp,
                    MessageHandler* handler) {
  if (original == nullptr || encoded == nullptr) {
    if (handler != nullptr) {
      handler->Warning("SSIMULACRA2: null pixel buffer");
    }
    return false;
  }
  if (width == 0 || height == 0) {
    if (handler != nullptr) {
      handler->Warning("SSIMULACRA2: zero dimensions");
    }
    return false;
  }
  if (bpp != 1 && bpp != 3 && bpp != 4) {
    if (handler != nullptr) {
      handler->Warning("SSIMULACRA2: unsupported bpp=%d", bpp);
    }
    return false;
  }

  // SSIMULACRA2 requires at least 8x8 pixels.
  if (width < 8 || height < 8) {
    if (handler != nullptr) {
      handler->Info("SSIMULACRA2: image too small (%ux%u), skipping", width,
                    height);
    }
    return false;
  }

  // Dimensions whose buffers could not exist in memory.
  if (uint64_t{width} * height >
      std::numeric_limits<size_t>::max() / 8 / static_cast<size_t>(bpp)) {
    if (handler != nullptr) {
      handler->Warning("SSIMULACRA2: image too large (%ux%u)", width, height);
    }
    return false;
  }
  return true;
}

}  // namespace

namespace quality_verifier_internal {

std::vector<VerifyTile> PlanVerifyTiles(uint32_t width, uint32_t height,
                                        uint64_t tile_pixels) {
  if (width == 0 || height == 0) return {};
  if (uint64_t{width} * height <= tile_pixels) {
    return {{0, 0, width, height}};
  }
  // Columns only where a band of the minimum height would exceed the tile
  // size: 8192 pixels wide at the default size.  A short image whose bands
  // cannot be made shorter (every band keeps at least 8 units) gets
  // narrower columns instead, until every tile fits.
  uint64_t max_column_units = std::max<uint64_t>(
      kMinTileUnits,
      tile_pixels / (uint64_t{kMinTileUnits} * kTileAlign) / kTileAlign);
  std::vector<std::pair<uint32_t, uint32_t>> columns;
  std::vector<std::pair<uint32_t, uint32_t>> rows;
  while (true) {
    columns = SplitExtent(width, max_column_units);
    uint32_t widest = 0;
    for (const auto& c : columns) widest = std::max(widest, c.second);
    const uint64_t max_row_units =
        std::max<uint64_t>(kMinTileUnits, tile_pixels / widest / kTileAlign);
    rows = SplitExtent(height, max_row_units);
    uint32_t tallest = 0;
    for (const auto& r : rows) tallest = std::max(tallest, r.second);
    if (uint64_t{widest} * tallest <= tile_pixels ||
        max_column_units <= kMinTileUnits) {
      break;
    }
    max_column_units = std::max<uint64_t>(
        kMinTileUnits,
        std::min(max_column_units - 1, tile_pixels / tallest / kTileAlign));
  }

  std::vector<VerifyTile> tiles;
  tiles.reserve(columns.size() * rows.size());
  for (const auto& r : rows) {
    for (const auto& c : columns) {
      tiles.push_back({c.first, r.first, c.second, r.second});
    }
  }
  return tiles;
}

std::optional<float> ComputeSSIMULACRA2Tiled(const uint8_t* original,
                                             const uint8_t* encoded,
                                             uint32_t width, uint32_t height,
                                             int bpp, uint64_t tile_pixels,
                                             MessageHandler* handler,
                                             int max_tiled_scales) {
  if (!ValidArguments(original, encoded, width, height, bpp, handler)) {
    return std::nullopt;
  }
  const size_t stride = static_cast<size_t>(width) * bpp;
  const std::vector<VerifyTile> tiles =
      PlanVerifyTiles(width, height, tile_pixels);
  if (tiles.size() == 1) {
    std::optional<Msssim> whole = ComputeTileStatistics(
        original, encoded, stride, tiles.front(), bpp, handler);
    if (!whole.has_value()) return std::nullopt;
    return static_cast<float>(whole->Score());
  }

  // The coarse scales come from the whole image, downsampled first as the
  // metric would (so they are the whole-image values), at the first scale
  // whose image fits in a tile but after at most max_tiled_scales halvings;
  // only the finer scales are taken from the tiles.  A tile's seams then
  // touch only the scales at which they are a small part of it.
  const int levels =
      VerifyTiledScales(width, height, tile_pixels,
                        std::clamp(max_tiled_scales, 1, kMetricScales));

  TileStatisticsSum sum;
  for (const VerifyTile& t : tiles) {
    std::optional<Msssim> stats =
        ComputeTileStatistics(original, encoded, stride, t, bpp, handler);
    if (!stats.has_value()) return std::nullopt;
    if (!sum.Add(*stats, t, static_cast<size_t>(levels))) {
      if (handler != nullptr) {
        handler->Warning("SSIMULACRA2: tiles disagree on the scale count");
      }
      return std::nullopt;
    }
  }
  Msssim combined = sum.Combined();
  if (levels < kMetricScales &&
      combined.scales.size() == static_cast<size_t>(levels)) {
    jxl::extras::PackedPixelFile orig_ppf;
    jxl::extras::PackedPixelFile dist_ppf;
    if (!BuildDownsampledPPF(original, width, height, bpp, levels, tile_pixels,
                             &orig_ppf) ||
        !BuildDownsampledPPF(encoded, width, height, bpp, levels, tile_pixels,
                             &dist_ppf)) {
      if (handler != nullptr) {
        handler->Warning("SSIMULACRA2: failed to build downsampled PPF");
      }
      return std::nullopt;
    }
    auto coarse = ::ComputeSSIMULACRA2(orig_ppf, dist_ppf);
    if (!coarse.ok()) {
      if (handler != nullptr) {
        handler->Warning("SSIMULACRA2: computation failed");
      }
      return std::nullopt;
    }
    // The downsampled image can yield scales beyond the metric's last.
    for (const MsssimScale& scale : std::move(coarse).value_().scales) {
      if (combined.scales.size() == static_cast<size_t>(kMetricScales)) break;
      combined.scales.push_back(scale);
    }
  }
  return static_cast<float>(combined.Score());
}

}  // namespace quality_verifier_internal

std::optional<float> ComputeSSIMULACRA2(const uint8_t* original,
                                        const uint8_t* encoded, uint32_t width,
                                        uint32_t height, int bpp,
                                        MessageHandler* handler) {
  return quality_verifier_internal::ComputeSSIMULACRA2Tiled(
      original, encoded, width, height, bpp, kVerifyTilePixels, handler);
}

}  // namespace pagespeed
