// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - SSIMULACRA2 tiled comparison: tile planning, agreement
// with a whole-image comparison, and peak memory.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "lib/base/message_handler.h"
#include "lib/image/image_util.h"
#include "lib/image/quality_verifier.h"
#include "lib/image/read_image.h"
#include "test/lib/image/oversized_image_stubs.h"
#include "test/lib/image/test_utils.h"

namespace pagespeed {
namespace {

using quality_verifier_internal::ComputeSSIMULACRA2Tiled;
using quality_verifier_internal::PlanVerifyTiles;
using quality_verifier_internal::VerifyTile;
using quality_verifier_internal::VerifyTiledScales;

namespace stubs = image_compression::test_stubs;

// Whether comparing images of several megapixels, many times over, fits a
// test's time limit.  The metric is built optimised in every mode except
// on MSVC, where only release builds are.
#if defined(_MSC_VER) && !defined(NDEBUG)
constexpr bool kLargeComparisonsAffordable = false;
#else
constexpr bool kLargeComparisonsAffordable = true;
#endif

// Compares whole, whatever the size.
constexpr uint64_t kWhole = std::numeric_limits<uint64_t>::max();

// ---------------------------------------------------------------------
// Tile planning
// ---------------------------------------------------------------------

// Checks the planner's contract for one image size.
void ExpectValidPlan(uint32_t width, uint32_t height, uint64_t tile_pixels) {
  SCOPED_TRACE(testing::Message()
               << width << "x" << height << " cap " << tile_pixels);
  const std::vector<VerifyTile> tiles =
      PlanVerifyTiles(width, height, tile_pixels);
  ASSERT_FALSE(tiles.empty());
  if (uint64_t{width} * height <= tile_pixels) {
    ASSERT_EQ(1u, tiles.size());
  }

  // Every pixel is covered exactly once.
  std::vector<uint8_t> covered(static_cast<size_t>(width) * height, 0);
  for (const VerifyTile& t : tiles) {
    ASSERT_GT(t.width, 0u);
    ASSERT_GT(t.height, 0u);
    ASSERT_LE(uint64_t{t.x} + t.width, width);
    ASSERT_LE(uint64_t{t.y} + t.height, height);
    // Origins on the 32-pixel grid of the metric's pyramid.
    EXPECT_EQ(0u, t.x % 32);
    EXPECT_EQ(0u, t.y % 32);
    // Each dimension spans the image or is long enough for all six scales.
    EXPECT_TRUE(t.width == width || t.width >= 225) << t.width;
    EXPECT_TRUE(t.height == height || t.height >= 225) << t.height;
    // Within the cap.
    EXPECT_LE(uint64_t{t.width} * t.height,
              std::max<uint64_t>(tile_pixels, uint64_t{width} * height))
        << t.width << "x" << t.height;
    for (uint32_t y = t.y; y < t.y + t.height; ++y) {
      for (uint32_t x = t.x; x < t.x + t.width; ++x) {
        ++covered[(static_cast<size_t>(y) * width) + x];
      }
    }
  }
  EXPECT_EQ(covered.size(), static_cast<size_t>(std::count(
                                covered.begin(), covered.end(), uint8_t{1})));
}

TEST(VerifyTilePlanTest, CoversEveryImageExactlyOnce) {
  const uint32_t sizes[][2] = {
      {4800, 3640}, {7232, 7232}, {65500, 800}, {9000, 200}, {2049, 1024},
      {1920, 1080}, {8448, 288},  {2304, 1536}, {300, 9000}, {8, 8},
      {8193, 4000}, {16384, 300}, {1448, 1449}, {8192, 480}, {65535, 480},
      {12000, 400}, {9000, 260},
  };
  for (const auto& s : sizes) {
    ExpectValidPlan(s[0], s[1], kVerifyTilePixels);
  }
  // Smaller tile sizes.
  ExpectValidPlan(512, 512, 131072);
  ExpectValidPlan(512, 384, 100000);
  ExpectValidPlan(1200, 800, 400000);
}

TEST(VerifyTilePlanTest, ImagesUpToTheCapAreOneTile) {
  // Full HD and exactly 2 MP are compared whole, as before tiling.
  for (const auto& s : std::vector<std::pair<uint32_t, uint32_t>>{
           {1920, 1080}, {2048, 1024}, {1024, 2048}, {9000, 200}}) {
    const auto tiles = PlanVerifyTiles(s.first, s.second, kVerifyTilePixels);
    ASSERT_EQ(1u, tiles.size());
    EXPECT_EQ(s.first, tiles[0].width);
    EXPECT_EQ(s.second, tiles[0].height);
  }
}

TEST(VerifyTilePlanTest, LargeImagesAreFullWidthBands) {
  // 4800 wide: bands of 384 to 416 rows (12 or 13 x 32).
  const auto tiles = PlanVerifyTiles(4800, 3640, kVerifyTilePixels);
  ASSERT_EQ(9u, tiles.size());
  for (const VerifyTile& t : tiles) {
    EXPECT_EQ(0u, t.x);
    EXPECT_EQ(4800u, t.width);
    EXPECT_LE(uint64_t{t.width} * t.height, kVerifyTilePixels);
  }
  // Just over the cap: two bands of 512 rows.
  const auto two = PlanVerifyTiles(2049, 1024, kVerifyTilePixels);
  ASSERT_EQ(2u, two.size());
  EXPECT_EQ(512u, two[0].height);
  EXPECT_EQ(512u, two[1].height);
}

TEST(VerifyTilePlanTest, WideImagesAreSplitIntoColumns) {
  // Columns of at most 8192, bands of at least 256 rows, no tile over the
  // cap: a band that cannot be made shorter gets narrower columns.
  for (const auto& size :
       std::vector<std::pair<uint32_t, uint32_t>>{{65500, 800}, {8192, 480}}) {
    const auto tiles =
        PlanVerifyTiles(size.first, size.second, kVerifyTilePixels);
    ASSERT_GT(tiles.size(), 1u);
    for (const VerifyTile& t : tiles) {
      EXPECT_LE(t.width, 8192u);
      EXPECT_GE(t.width, 256u);
      EXPECT_GE(t.height, 256u);
      EXPECT_LE(uint64_t{t.width} * t.height, kVerifyTilePixels);
    }
  }
  // A short image is one band of columns.
  const auto strip = PlanVerifyTiles(8448, 288, kVerifyTilePixels);
  ASSERT_EQ(2u, strip.size());
  EXPECT_EQ(288u, strip[0].height);
  EXPECT_EQ(288u, strip[1].height);
}

// At most two scales come from tiles: past 16 tiles' worth of pixels the
// downsampled copy grows instead.
TEST(VerifyTilePlanTest, AtMostTwoScalesAreTiled) {
  // Up to 4 tiles' worth: one scale.
  EXPECT_EQ(1, VerifyTiledScales(4096, 2048, kVerifyTilePixels));
  EXPECT_EQ(1, VerifyTiledScales(2304, 1536, kVerifyTilePixels));
  // Up to 16 tiles' worth: two.
  EXPECT_EQ(2, VerifyTiledScales(4096, 2304, kVerifyTilePixels));
  EXPECT_EQ(2, VerifyTiledScales(4800, 3640, kVerifyTilePixels));
  // Beyond: still two, where three would make the copy fit in a tile.
  EXPECT_EQ(2, VerifyTiledScales(7232, 7232, kVerifyTilePixels));
  EXPECT_EQ(3, VerifyTiledScales(7232, 7232, kVerifyTilePixels, 6));
}

TEST(VerifyTilePlanTest, PeakPixels) {
  EXPECT_EQ(1920u * 1080u, VerifyPeakPixels(1920, 1080));
  EXPECT_EQ(kVerifyTilePixels, VerifyPeakPixels(2048, 1024));
  EXPECT_EQ(kVerifyTilePixels, VerifyPeakPixels(4096, 2048));
  EXPECT_EQ(kVerifyTilePixels, VerifyPeakPixels(4800, 3640));
  // The largest gray image the decode budget admits: a sixteenth of it.
  EXPECT_EQ(1808u * 1808u, VerifyPeakPixels(7232, 7232));
  // Never smaller for a larger image, so it bounds any resized copy.
  for (uint64_t w = 256; w <= 12288; w += 256) {
    for (uint64_t h = 256; h <= 12288; h += 256) {
      EXPECT_LE(VerifyPeakPixels(w, h), VerifyPeakPixels(w + 256, h));
      EXPECT_LE(VerifyPeakPixels(w, h), VerifyPeakPixels(w, h + 256));
    }
  }
}

// ---------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------

// Deterministic pseudo-random numbers, the same on every standard library.
class Lcg {
 public:
  explicit Lcg(uint32_t seed) : state_((seed * 2654435761u) + 12345u) {}
  // Roughly N(0, 1).
  float Gaussian() {
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i) {
      state_ = (state_ * 1664525u) + 1013904223u;
      sum += static_cast<float>((state_ >> 8) & 0xFFFF) / 65535.0f;
    }
    return (sum - 2.0f) * 1.7320508f;
  }

 private:
  uint32_t state_;
};

uint8_t Clamp(float v) {
  return static_cast<uint8_t>(std::lround(std::min(255.0f, std::max(0.0f, v))));
}

// A photo-like image: smooth gradients, soft shapes with hard edges, fine
// periodic texture and grain.  |bpp| is 1 (gray), 3 (RGB) or 4 (RGBA, with
// an alpha gradient).
std::vector<uint8_t> MakePhotoLike(uint32_t width, uint32_t height, int bpp,
                                   uint32_t seed) {
  const auto channels = static_cast<size_t>(bpp);
  std::vector<uint8_t> out(static_cast<size_t>(width) * height * channels);
  Lcg rng(seed);
  for (uint32_t y = 0; y < height; ++y) {
    const float fy = static_cast<float>(y) / static_cast<float>(height);
    for (uint32_t x = 0; x < width; ++x) {
      const float fx = static_cast<float>(x) / static_cast<float>(width);
      const float dx = fx - 0.4f;
      const float dy = fy - 0.55f;
      const bool in_disc = (dx * dx) + (dy * dy) < 0.04f;
      const bool in_bar = ((x / 97) % 5 == 0) && fy > 0.2f && fy < 0.8f;
      const float texture = 12.0f *
                            std::sin((static_cast<float>(x) * 0.31f) +
                                     (static_cast<float>(y) * 0.17f)) *
                            std::sin(static_cast<float>(y) * 0.05f);
      const float base[3] = {
          50.0f + (130.0f * fx) + (in_disc ? 60.0f : 0.0f),
          70.0f + (110.0f * fy) - (in_bar ? 40.0f : 0.0f),
          150.0f - (70.0f * fx * fy) + (in_bar ? 30.0f : 0.0f)};
      uint8_t* p = &out[((static_cast<size_t>(y) * width) + x) * channels];
      if (bpp == 1) {
        p[0] = Clamp((0.3f * base[0]) + (0.5f * base[1]) + (0.2f * base[2]) +
                     texture + (4.0f * rng.Gaussian()));
      } else {
        for (int c = 0; c < 3; ++c) {
          p[c] = Clamp(base[c] + texture + (4.0f * rng.Gaussian()));
        }
        if (bpp == 4) p[3] = Clamp(255.0f * fx);
      }
    }
  }
  return out;
}

enum class Distortion : uint8_t { kBlur, kBlocking, kNoise };

// |img| distorted at |strength| 1 (mild) to 3 (strong).
std::vector<uint8_t> Distort(const std::vector<uint8_t>& img, uint32_t width,
                             uint32_t height, int bpp, Distortion kind,
                             int strength) {
  std::vector<uint8_t> out = img;
  const auto at = [&](uint32_t x, uint32_t y, int c) {
    return (
        (((static_cast<size_t>(y) * width) + x) * static_cast<size_t>(bpp)) +
        static_cast<size_t>(c));
  };
  switch (kind) {
    case Distortion::kBlur: {
      // A 3x3 box blur, blended in at a quarter per strength step.
      const float weight = 0.25f * static_cast<float>(strength);
      for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
          for (int c = 0; c < bpp; ++c) {
            int sum = 0;
            int n = 0;
            for (int64_t yy = int64_t{y} - 1; yy <= int64_t{y} + 1; ++yy) {
              for (int64_t xx = int64_t{x} - 1; xx <= int64_t{x} + 1; ++xx) {
                if (yy < 0 || yy >= height || xx < 0 || xx >= width) continue;
                sum += img[at(static_cast<uint32_t>(xx),
                              static_cast<uint32_t>(yy), c)];
                ++n;
              }
            }
            const float v = img[at(x, y, c)];
            out[at(x, y, c)] = Clamp(
                v + (weight *
                     ((static_cast<float>(sum) / static_cast<float>(n)) - v)));
          }
        }
      }
      break;
    }
    case Distortion::kBlocking: {
      // Pull every 8x8 block toward its mean, as coarse quantisation does.
      const float keep = 1.0f - (0.15f * static_cast<float>(strength));
      for (uint32_t by = 0; by < height; by += 8) {
        for (uint32_t bx = 0; bx < width; bx += 8) {
          const uint32_t ey = std::min(height, by + 8);
          const uint32_t ex = std::min(width, bx + 8);
          for (int c = 0; c < bpp; ++c) {
            float mean = 0.0f;
            for (uint32_t y = by; y < ey; ++y) {
              for (uint32_t x = bx; x < ex; ++x) {
                mean += static_cast<float>(img[at(x, y, c)]);
              }
            }
            mean /= static_cast<float>((ey - by) * (ex - bx));
            for (uint32_t y = by; y < ey; ++y) {
              for (uint32_t x = bx; x < ex; ++x) {
                out[at(x, y, c)] = Clamp(
                    mean +
                    (keep * (static_cast<float>(img[at(x, y, c)]) - mean)));
              }
            }
          }
        }
      }
      break;
    }
    case Distortion::kNoise: {
      Lcg rng(77u + static_cast<uint32_t>(strength));
      const float sigma = 2.0f * static_cast<float>(1 << (strength - 1));
      for (uint8_t& v : out) {
        v = Clamp(static_cast<float>(v) + (sigma * rng.Gaussian()));
      }
      break;
    }
  }
  return out;
}

const char* Name(Distortion kind) {
  switch (kind) {
    case Distortion::kBlur:
      return "blur";
    case Distortion::kBlocking:
      return "blocking";
    case Distortion::kNoise:
      return "noise";
  }
  return "?";
}

// How far a tiled score may rise above the whole-image score for blur and
// blocking, the distortions a codec makes.  Tiles raise the score (their
// edges are blurred as image edges), so a slightly worse candidate could
// pass the quality floor; this bound catches that bias growing.
constexpr float kMaxUpwardBias = 0.15f;

// For each distortion at three strengths: the tiled score is within 0.5
// points of the whole-image score, at most kMaxUpwardBias above it for
// codec-like distortions, and both rank the strengths alike.  With
// |log_uncapped|, the score with every scale it would take tiled (no cap on
// tiled scales) is printed alongside, for comparison.
void ExpectTiledMatchesWhole(const std::vector<uint8_t>& ref, uint32_t width,
                             uint32_t height, int bpp, uint64_t tile_pixels,
                             bool log_uncapped = false) {
  if (!kLargeComparisonsAffordable) {
    GTEST_SKIP() << "the metric is not optimised in this build";
  }
  ASSERT_GT(PlanVerifyTiles(width, height, tile_pixels).size(), 1u)
      << "the fixture must actually be tiled";
  NullMessageHandler handler;
  for (Distortion kind :
       {Distortion::kBlur, Distortion::kBlocking, Distortion::kNoise}) {
    std::vector<float> whole_scores;
    std::vector<float> tiled_scores;
    for (int strength = 1; strength <= 3; ++strength) {
      SCOPED_TRACE(testing::Message()
                   << width << "x" << height << " bpp " << bpp << " "
                   << Name(kind) << " " << strength);
      const std::vector<uint8_t> dist =
          Distort(ref, width, height, bpp, kind, strength);
      const std::optional<float> whole = ComputeSSIMULACRA2Tiled(
          ref.data(), dist.data(), width, height, bpp, kWhole, &handler);
      const std::optional<float> tiled = ComputeSSIMULACRA2Tiled(
          ref.data(), dist.data(), width, height, bpp, tile_pixels, &handler);
      ASSERT_TRUE(whole.has_value());
      ASSERT_TRUE(tiled.has_value());
      const float delta = *tiled - *whole;
      std::cout << width << "x" << height << " bpp " << bpp << " tile "
                << tile_pixels << " " << Name(kind) << " " << strength
                << ": whole " << *whole << " tiled " << *tiled
                << " delta(tiled-whole) " << delta;
      if (log_uncapped) {
        const std::optional<float> uncapped =
            ComputeSSIMULACRA2Tiled(ref.data(), dist.data(), width, height, bpp,
                                    tile_pixels, &handler, 6);
        ASSERT_TRUE(uncapped.has_value());
        std::cout << " uncapped delta " << (*uncapped - *whole);
      }
      std::cout << "\n";
      EXPECT_NEAR(*whole, *tiled, 0.5f);
      if (kind != Distortion::kNoise) {
        EXPECT_LE(delta, kMaxUpwardBias);
      }
      whole_scores.push_back(*whole);
      tiled_scores.push_back(*tiled);
    }
    for (size_t i = 1; i < whole_scores.size(); ++i) {
      EXPECT_EQ(whole_scores[i] < whole_scores[i - 1],
                tiled_scores[i] < tiled_scores[i - 1])
          << Name(kind) << " strength " << i + 1;
    }
  }
}

// ---------------------------------------------------------------------
// Agreement with a whole-image comparison
// ---------------------------------------------------------------------

// Below the cap, the tiled entry point is the whole-image comparison.
TEST(QualityVerifierTilingTest, UpToTheCapScoresAreUnchanged) {
  const uint32_t w = 1920;
  const uint32_t h = 1080;
  const auto ref = MakePhotoLike(w, h, 3, 1);
  const auto dist = Distort(ref, w, h, 3, Distortion::kNoise, 2);
  NullMessageHandler handler;
  const std::optional<float> whole = ComputeSSIMULACRA2Tiled(
      ref.data(), dist.data(), w, h, 3, kWhole, &handler);
  const std::optional<float> capped =
      ComputeSSIMULACRA2(ref.data(), dist.data(), w, h, 3, &handler);
  ASSERT_TRUE(whole.has_value());
  ASSERT_TRUE(capped.has_value());
  EXPECT_EQ(*whole, *capped);
}

// Bands across the full width, at the default tile size.
TEST(QualityVerifierTilingTest, BandsMatchWholeImage) {
  const uint32_t w = 2304;
  const uint32_t h = 1536;
  ExpectTiledMatchesWhole(MakePhotoLike(w, h, 3, 2), w, h, 3,
                          kVerifyTilePixels);
}

// Columns side by side, at the default tile size.
TEST(QualityVerifierTilingTest, ColumnsMatchWholeImage) {
  const uint32_t w = 8448;
  const uint32_t h = 288;
  ExpectTiledMatchesWhole(MakePhotoLike(w, h, 3, 3), w, h, 3,
                          kVerifyTilePixels);
}

// Gray input is expanded to RGB per tile.
TEST(QualityVerifierTilingTest, GrayBandsMatchWholeImage) {
  const uint32_t w = 2304;
  const uint32_t h = 1536;
  ExpectTiledMatchesWhole(MakePhotoLike(w, h, 1, 4), w, h, 1,
                          kVerifyTilePixels);
}

// RGBA input: the metric reads only the colour channels, in the tiles and
// in the downsampled whole image alike.
TEST(QualityVerifierTilingTest, RgbaBandsMatchWholeImage) {
  const uint32_t w = 2304;
  const uint32_t h = 1536;
  ExpectTiledMatchesWhole(MakePhotoLike(w, h, 4, 7), w, h, 4,
                          kVerifyTilePixels);
}

// Above 8 MP: the two finest scales come from tiles.
TEST(QualityVerifierTilingTest, TwoTiledScalesMatchWholeImage) {
  const uint32_t w = 4096;
  const uint32_t h = 2304;
  ASSERT_EQ(2, VerifyTiledScales(w, h, kVerifyTilePixels));
  ExpectTiledMatchesWhole(MakePhotoLike(w, h, 3, 8), w, h, 3,
                          kVerifyTilePixels);
}

// An image that would take three scales from tiles without the cap (gray
// above about 33.5 MP at the default tile size), reproduced at a small tile
// size: tiles 256 wide and 256 or 288 rows tall, so at the third scale
// they are 64 or 72 rows tall, as the default size's 288-row bands are in
// a 7232-wide image.  With the
// cap the score stays as close to the whole-image score as with two scales
// at the default size.
TEST(QualityVerifierTilingTest, CappedThreeScaleCaseMatchesWholeImage) {
  const uint32_t w = 1280;
  const uint32_t h = 1088;
  constexpr uint64_t kTile = uint64_t{1} << 16;
  ASSERT_EQ(3, VerifyTiledScales(w, h, kTile, 6));
  ASSERT_EQ(2, VerifyTiledScales(w, h, kTile));
  ExpectTiledMatchesWhole(MakePhotoLike(w, h, 1, 9), w, h, 1, kTile,
                          /*log_uncapped=*/true);
}

// |src| repeated, mirrored at every edge so that the content stays
// continuous, to fill |width| x |height|.
std::vector<uint8_t> MirrorTile(const std::vector<uint8_t>& src,
                                uint32_t src_width, uint32_t src_height,
                                int bpp, uint32_t width, uint32_t height) {
  const auto channels = static_cast<size_t>(bpp);
  std::vector<uint8_t> out(static_cast<size_t>(width) * height * channels);
  const auto fold = [](uint32_t v, uint32_t n) {
    const uint32_t m = v % (2 * n);
    return m < n ? m : (2 * n) - 1 - m;
  };
  for (uint32_t y = 0; y < height; ++y) {
    const uint32_t sy = fold(y, src_height);
    for (uint32_t x = 0; x < width; ++x) {
      const uint32_t sx = fold(x, src_width);
      std::copy_n(&src[((static_cast<size_t>(sy) * src_width) + sx) * channels],
                  channels,
                  &out[((static_cast<size_t>(y) * width) + x) * channels]);
    }
  }
  return out;
}

// A real photograph from the test data, mirrored to fill an image above
// the tile size, so the tile seams cross photographic content.
void ExpectPhotoTiledMatchesWhole(const char* name) {
  SCOPED_TRACE(name);
  std::string jpeg;
  ASSERT_TRUE(image_compression::ReadTestFileWithExt(
      image_compression::kJpegTestDir, name, &jpeg));
  void* pixels = nullptr;
  image_compression::PixelFormat format = image_compression::UNSUPPORTED;
  size_t width = 0;
  size_t height = 0;
  size_t stride = 0;
  NullMessageHandler handler;
  ASSERT_TRUE(image_compression::ReadImage(
      image_compression::IMAGE_JPEG, jpeg.data(), jpeg.size(), &pixels, &format,
      &width, &height, &stride, &handler));
  const int bpp = format == image_compression::GRAY_8 ? 1 : 3;
  ASSERT_TRUE(format == image_compression::GRAY_8 ||
              format == image_compression::RGB_888);
  std::vector<uint8_t> photo(width * height * bpp);
  for (size_t y = 0; y < height; ++y) {
    std::copy_n(static_cast<const uint8_t*>(pixels) + (y * stride), width * bpp,
                photo.begin() + static_cast<std::ptrdiff_t>(y * width * bpp));
  }
  free(pixels);  // NOLINT(cppcoreguidelines-no-malloc): ReadImage's buffer
  constexpr uint32_t kWidth = 2400;
  constexpr uint32_t kHeight = 1600;
  ExpectTiledMatchesWhole(
      MirrorTile(photo, static_cast<uint32_t>(width),
                 static_cast<uint32_t>(height), bpp, kWidth, kHeight),
      kWidth, kHeight, bpp, kVerifyTilePixels);
}

TEST(QualityVerifierTilingTest, DetailedPhotoMatchesWholeImage) {
  ExpectPhotoTiledMatchesWhole("sjpeg6.jpg");
}

TEST(QualityVerifierTilingTest, PhotoMatchesWholeImage) {
  ExpectPhotoTiledMatchesWhole("sjpeg4.jpg");
}

TEST(QualityVerifierTilingTest, GrayPhotoMatchesWholeImage) {
  ExpectPhotoTiledMatchesWhole("sjpeg3.jpg");
}

TEST(QualityVerifierTilingTest, PlasmaMatchesWholeImage) {
  ExpectPhotoTiledMatchesWhole("plasma_1200x800_q95.jpg");
}

// ---------------------------------------------------------------------
// Peak memory
// ---------------------------------------------------------------------

constexpr uint64_t kMiB = uint64_t{1} << 20;

// Peak resident growth of one comparison of |ref| and |dist|, measured in a
// child process.  The child exits non-zero, which MeasureInChild reports as
// the maximum cost, when the comparison produces no score, so a bound
// cannot be met by not comparing.
stubs::CallCost MeasureComparison(const std::vector<uint8_t>& ref,
                                  const std::vector<uint8_t>& dist,
                                  uint32_t width, uint32_t height, int bpp) {
  return stubs::MeasureInChild([&] {
    NullMessageHandler handler;
    const std::optional<float> score = ComputeSSIMULACRA2(
        ref.data(), dist.data(), width, height, bpp, &handler);
    if (!score.has_value()) std::_Exit(3);
  });
}

// The check's share of a job's memory estimate.
uint64_t VerifyEstimate(uint32_t width, uint32_t height) {
  return kVerifyBytesPerPixel * VerifyPeakPixels(width, height);
}

// Compares a photo-like |width| x |height| pair in a child and checks its
// peak against |bound| and the check's memory estimate.
void ExpectComparisonPeakWithin(uint32_t width, uint32_t height, int bpp,
                                uint64_t bound) {
  SCOPED_TRACE(testing::Message() << width << "x" << height << " bpp " << bpp);
  const auto ref = MakePhotoLike(width, height, bpp, width + height);
  const auto dist = Distort(ref, width, height, bpp, Distortion::kNoise, 1);
  const stubs::CallCost cost = MeasureComparison(ref, dist, width, height, bpp);
  std::cout << width << "x" << height << " bpp " << bpp << " peak growth "
            << cost.peak_resident_growth / kMiB << " MiB, estimate "
            << VerifyEstimate(width, height) / kMiB << " MiB\n";
  if (!cost.peak_reset) {
    if (stubs::kPeakResetExpected) {
      FAIL() << "the child could not reset its peak (/proc/self/clear_refs)";
    }
    GTEST_SKIP() << "the child could not reset its peak";
  }
  EXPECT_LT(cost.peak_resident_growth, bound)
      << "the maximum means the comparison failed";
  EXPECT_LE(cost.peak_resident_growth, VerifyEstimate(width, height));
}

bool MemoryTestsApply() {
  return !stubs::kResidentMemoryInflated && stubs::kMemoryMeasurable;
}

// The largest RGB image the decode budget admits (about 17.5 MP).
TEST(QualityVerifierMemoryTest, LargeRgbPeakIsBounded) {
  if (!MemoryTestsApply()) GTEST_SKIP() << "memory is not measured here";
  ExpectComparisonPeakWithin(4800, 3640, 3, 400 * kMiB);
}

// The largest gray image the decode budget admits (about 52 MP): gray is
// compared as RGB, so per byte of input it is the costliest case, and its
// downsampled copy (1808 x 1808, about 3.3 MP) is larger than a tile.
TEST(QualityVerifierMemoryTest, LargeGrayPeakIsBounded) {
  if (!MemoryTestsApply()) GTEST_SKIP() << "memory is not measured here";
  ExpectComparisonPeakWithin(7232, 7232, 1, 600 * kMiB);
}

// An image whose downsampled copy is exactly a tile (2048 x 1024).
TEST(QualityVerifierMemoryTest, DownsampledAtTheTileSizePeakIsBounded) {
  if (!MemoryTestsApply()) GTEST_SKIP() << "memory is not measured here";
  ExpectComparisonPeakWithin(4096, 2048, 3, 400 * kMiB);
  ExpectComparisonPeakWithin(4096, 2048, 1, 400 * kMiB);
}

// Wide, short images, whose bands cannot be cut shorter: the columns are
// narrowed instead, so no part exceeds the tile size.
TEST(QualityVerifierMemoryTest, WideShortPeaksAreBounded) {
  if (!MemoryTestsApply()) GTEST_SKIP() << "memory is not measured here";
  ExpectComparisonPeakWithin(8192, 480, 3, 400 * kMiB);
  // Past 16 tiles' worth: the downsampled copy (16375 x 200) is the
  // largest part.
  ExpectComparisonPeakWithin(65500, 800, 3, 600 * kMiB);
}

}  // namespace
}  // namespace pagespeed
