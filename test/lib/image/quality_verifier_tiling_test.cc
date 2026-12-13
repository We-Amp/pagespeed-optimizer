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
    // Within the cap, except where a run had to be kept at the minimum
    // length (fewer than 16 units of 32 pixels) rather than split.
    if (tiles.size() > 1) {
      EXPECT_TRUE(uint64_t{t.width} * t.height <= tile_pixels ||
                  t.width < 512 || t.height < 512)
          << t.width << "x" << t.height;
    }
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
      {8193, 4000}, {16384, 300}, {1448, 1449},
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
  // Columns of at most 8192, in bands of at least 256 rows.
  const auto wide = PlanVerifyTiles(65500, 800, kVerifyTilePixels);
  ASSERT_EQ(24u, wide.size());
  for (const VerifyTile& t : wide) {
    EXPECT_LE(t.width, 8192u);
    EXPECT_GE(t.height, 256u);
  }
  // A short image is one band of columns.
  const auto strip = PlanVerifyTiles(8448, 288, kVerifyTilePixels);
  ASSERT_EQ(2u, strip.size());
  EXPECT_EQ(288u, strip[0].height);
  EXPECT_EQ(288u, strip[1].height);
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
// periodic texture and grain.  |bpp| is 1 (gray) or 3 (RGB).
std::vector<uint8_t> MakePhotoLike(uint32_t width, uint32_t height, int bpp,
                                   uint32_t seed) {
  std::vector<uint8_t> out(static_cast<size_t>(width) * height * bpp);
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
      uint8_t* p = &out[((static_cast<size_t>(y) * width) + x) * bpp];
      if (bpp == 1) {
        p[0] = Clamp((0.3f * base[0]) + (0.5f * base[1]) + (0.2f * base[2]) +
                     texture + (4.0f * rng.Gaussian()));
      } else {
        for (int c = 0; c < 3; ++c) {
          p[c] = Clamp(base[c] + texture + (4.0f * rng.Gaussian()));
        }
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
    return ((static_cast<size_t>(y) * width) + x) * bpp + c;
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

// For each distortion at three strengths: the tiled score is within 0.5
// points of the whole-image score, and both rank the strengths alike.
void ExpectTiledMatchesWhole(const std::vector<uint8_t>& ref, uint32_t width,
                             uint32_t height, int bpp, uint64_t tile_pixels) {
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
      std::cout << width << "x" << height << " bpp " << bpp << " " << Name(kind)
                << " " << strength << ": whole " << *whole << " tiled "
                << *tiled << " delta " << (*tiled - *whole) << "\n";
      EXPECT_NEAR(*whole, *tiled, 0.5f);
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

// |src| repeated, mirrored at every edge so that the content stays
// continuous, to fill |width| x |height|.
std::vector<uint8_t> MirrorTile(const std::vector<uint8_t>& src,
                                uint32_t src_width, uint32_t src_height,
                                int bpp, uint32_t width, uint32_t height) {
  std::vector<uint8_t> out(static_cast<size_t>(width) * height * bpp);
  const auto fold = [](uint32_t v, uint32_t n) {
    const uint32_t m = v % (2 * n);
    return m < n ? m : (2 * n) - 1 - m;
  };
  for (uint32_t y = 0; y < height; ++y) {
    const uint32_t sy = fold(y, src_height);
    for (uint32_t x = 0; x < width; ++x) {
      const uint32_t sx = fold(x, src_width);
      std::copy_n(&src[((static_cast<size_t>(sy) * src_width) + sx) * bpp], bpp,
                  &out[((static_cast<size_t>(y) * width) + x) * bpp]);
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
uint64_t MeasureComparisonPeak(const std::vector<uint8_t>& ref,
                               const std::vector<uint8_t>& dist, uint32_t width,
                               uint32_t height, int bpp) {
  const stubs::CallCost cost = stubs::MeasureInChild([&] {
    NullMessageHandler handler;
    const std::optional<float> score = ComputeSSIMULACRA2(
        ref.data(), dist.data(), width, height, bpp, &handler);
    if (!score.has_value()) std::_Exit(3);
  });
  return cost.memory_measured ? cost.peak_resident_growth : 0;
}

// The largest RGB image the decode budget admits (about 17.5 MP).
TEST(QualityVerifierMemoryTest, LargeRgbPeakIsBounded) {
  if (stubs::kResidentMemoryInflated) {
    GTEST_SKIP() << "resident memory is inflated by the sanitizer";
  }
  if (!stubs::kMemoryMeasurable) {
    GTEST_SKIP() << "memory is not measured on this platform";
  }
  const uint32_t w = 4800;
  const uint32_t h = 3640;
  const auto ref = MakePhotoLike(w, h, 3, 5);
  const auto dist = Distort(ref, w, h, 3, Distortion::kNoise, 1);
  const uint64_t peak = MeasureComparisonPeak(ref, dist, w, h, 3);
  std::cout << "RGB " << w << "x" << h << " peak growth " << peak / kMiB
            << " MiB\n";
  EXPECT_LT(peak, 400 * kMiB);
}

// The largest gray image the decode budget admits (about 52 MP): gray is
// compared as RGB, so per byte of input it is the costliest case.
TEST(QualityVerifierMemoryTest, LargeGrayPeakIsBounded) {
  if (stubs::kResidentMemoryInflated) {
    GTEST_SKIP() << "resident memory is inflated by the sanitizer";
  }
  if (!stubs::kMemoryMeasurable) {
    GTEST_SKIP() << "memory is not measured on this platform";
  }
  const uint32_t w = 7232;
  const uint32_t h = 7232;
  const auto ref = MakePhotoLike(w, h, 1, 6);
  const auto dist = Distort(ref, w, h, 1, Distortion::kNoise, 1);
  const uint64_t peak = MeasureComparisonPeak(ref, dist, w, h, 1);
  std::cout << "gray " << w << "x" << h << " peak growth " << peak / kMiB
            << " MiB\n";
  EXPECT_LT(peak, 400 * kMiB);
}

}  // namespace
}  // namespace pagespeed
