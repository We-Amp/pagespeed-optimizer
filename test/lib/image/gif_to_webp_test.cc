// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "lib/base/message_handler.h"
#include "lib/image/image_converter.h"
#include "lib/image/image_util.h"
#include "lib/image/scanline_utils.h"
#include "lib/image/webp_optimizer.h"
#include "test/lib/image/oversized_image_stubs.h"
#include "test/lib/image/test_utils.h"

namespace {

using pagespeed::NullMessageHandler;
using pagespeed::image_compression::ImageConverter;
using pagespeed::image_compression::kGifTestDir;
using pagespeed::image_compression::kMaxDecodedImageBytes;
using pagespeed::image_compression::ReadTestFileWithExt;
using pagespeed::image_compression::WebpConfiguration;

// One frame of a GIF made by MakeAnimatedGif: a canvas filled with one color.
struct GifTestFrame {
  int color;        // 0 to 3.
  int duration_ms;  // A multiple of 10.
};

// Returns an animated GIF with the given frames.
std::string MakeAnimatedGif(const std::vector<GifTestFrame>& frames) {
  // 8 x 8 pixels, a global color table of 4 entries, played for ever.
  std::string out("GIF89a\x08\x00\x08\x00\x81\x00\x00", 13);
  out.append("\x00\x00\x00\xff\x00\x00\x00\xff\x00\x00\x00\xff", 12);
  out.append("\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00", 19);
  for (const GifTestFrame& frame : frames) {
    // Graphic control extension; the delay is in units of 10 ms.
    const int delay = frame.duration_ms / 10;
    out.append("\x21\xf9\x04\x04", 4);
    out.push_back(static_cast<char>(delay & 0xff));
    out.push_back(static_cast<char>(delay >> 8));
    out.append("\x00\x00", 2);
    // Image descriptor: the whole canvas, no local color table.
    out.append("\x2c\x00\x00\x00\x00\x08\x00\x08\x00\x00", 10);
    // LZW data in codes of 3 bits.  A clear code before every second pixel
    // keeps the code size at 3.
    const int kClear = 4;
    const int kEnd = 5;
    std::string data;
    int bits = 0;
    int bit_count = 0;
    auto append_code = [&](int code) {
      bits |= code << bit_count;
      bit_count += 3;
      if (bit_count >= 8) {
        data.push_back(static_cast<char>(bits & 0xff));
        bits >>= 8;
        bit_count -= 8;
      }
    };
    for (int i = 0; i < 8 * 8 / 2; ++i) {
      append_code(kClear);
      append_code(frame.color);
      append_code(frame.color);
    }
    append_code(kEnd);
    data.push_back(static_cast<char>(bits));
    out.push_back(2);  // LZW minimum code size.
    out.push_back(static_cast<char>(data.size()));
    out.append(data);
    out.push_back(0);
  }
  out.push_back(0x3b);  // Trailer.
  return out;
}

// Returns how long a browser shows frames with these durations in total: 10 ms
// or less is shown for 100 ms.
int ShownMs(const std::vector<int>& durations_ms) {
  int shown_ms = 0;
  for (const int duration_ms : durations_ms) {
    shown_ms += duration_ms <= 10 ? 100 : duration_ms;
  }
  return shown_ms;
}

// Returns the duration of each frame of an animated WebP file.
std::vector<int> WebpFrameDurations(const std::string& webp) {
  std::vector<int> durations_ms;
  auto byte_at = [&](size_t pos) {
    return static_cast<uint32_t>(static_cast<uint8_t>(webp[pos]));
  };
  size_t pos = 12;  // Skips "RIFF", the size and "WEBP".
  while (pos + 8 <= webp.size()) {
    const uint32_t size = byte_at(pos + 4) | byte_at(pos + 5) << 8 |
                          byte_at(pos + 6) << 16 | byte_at(pos + 7) << 24;
    if (webp.compare(pos, 4, "ANMF") == 0 && pos + 24 <= webp.size()) {
      durations_ms.push_back(static_cast<int>(byte_at(pos + 20) |
                                              byte_at(pos + 21) << 8 |
                                              byte_at(pos + 22) << 16));
    }
    pos += 8 + static_cast<size_t>(size) + (size & 1);
  }
  return durations_ms;
}

class GifToWebpTest : public ::testing::Test {
 protected:
  NullMessageHandler handler_;
};

// Test converting a static (single-frame) GIF to WebP.
TEST_F(GifToWebpTest, StaticGifToWebp) {
  std::string gif_data;
  ASSERT_TRUE(ReadTestFileWithExt(kGifTestDir, "interlaced.gif", &gif_data));
  ASSERT_GT(gif_data.size(), 0u);

  std::string webp_data;
  WebpConfiguration config;
  EXPECT_TRUE(ImageConverter::ConvertGifToWebp(gif_data, config, &webp_data,
                                               &handler_));
  EXPECT_GT(webp_data.size(), 0u);
  // WebP files start with "RIFF"
  ASSERT_GE(webp_data.size(), 4u);
  EXPECT_EQ('R', webp_data[0]);
  EXPECT_EQ('I', webp_data[1]);
  EXPECT_EQ('F', webp_data[2]);
  EXPECT_EQ('F', webp_data[3]);
}

// Test converting an animated GIF to WebP.
TEST_F(GifToWebpTest, AnimatedGifToWebp) {
  std::string gif_data;
  ASSERT_TRUE(ReadTestFileWithExt(kGifTestDir, "animated.gif", &gif_data));
  ASSERT_GT(gif_data.size(), 0u);

  std::string webp_data;
  WebpConfiguration config;
  EXPECT_TRUE(ImageConverter::ConvertGifToWebp(gif_data, config, &webp_data,
                                               &handler_));
  EXPECT_GT(webp_data.size(), 0u);
  // WebP files start with "RIFF"
  ASSERT_GE(webp_data.size(), 4u);
  EXPECT_EQ('R', webp_data[0]);
  EXPECT_EQ('I', webp_data[1]);
  EXPECT_EQ('F', webp_data[2]);
  EXPECT_EQ('F', webp_data[3]);
}

// Test converting a looping animated GIF.
TEST_F(GifToWebpTest, LoopingAnimatedGifToWebp) {
  std::string gif_data;
  ASSERT_TRUE(ReadTestFileWithExt(kGifTestDir, "full2loop.gif", &gif_data));
  ASSERT_GT(gif_data.size(), 0u);

  std::string webp_data;
  WebpConfiguration config;
  EXPECT_TRUE(ImageConverter::ConvertGifToWebp(gif_data, config, &webp_data,
                                               &handler_));
  EXPECT_GT(webp_data.size(), 0u);
}

// Test that invalid GIF data returns failure.
TEST_F(GifToWebpTest, InvalidGifData) {
  std::string bad_data = "not a gif";
  std::string webp_data;
  WebpConfiguration config;
  EXPECT_FALSE(ImageConverter::ConvertGifToWebp(bad_data, config, &webp_data,
                                                &handler_));
}

// Test that empty GIF data returns failure.
TEST_F(GifToWebpTest, EmptyGifData) {
  std::string empty_data;
  std::string webp_data;
  WebpConfiguration config;
  EXPECT_FALSE(ImageConverter::ConvertGifToWebp(empty_data, config, &webp_data,
                                                &handler_));
}

namespace stubs = pagespeed::image_compression::test_stubs;

// The WebP writer holds and encodes the whole canvas for every frame,
// however small the frames are.  A canvas beyond the decode budget is
// refused before anything is allocated.
TEST_F(GifToWebpTest, CanvasBeyondDecodeBudgetRefused) {
  const std::string gif_data = stubs::MakeTinyFrameGif(16383, 6400, 1);
  std::string webp_data;
  WebpConfiguration config;
  bool converted = true;
  const stubs::CallCost cost = stubs::MeasureCall([&] {
    converted = ImageConverter::ConvertGifToWebp(gif_data, config, &webp_data,
                                                 &handler_);
  });
  EXPECT_FALSE(converted);
  EXPECT_LT(cost.seconds, stubs::kHeaderRefusalSeconds);
  EXPECT_LT(cost.peak_resident_growth, kMaxDecodedImageBytes);
}

// The encoder's work grows with frames x canvas: a canvas that fits the
// decode budget, repeated over enough frames to exceed the animation
// budget, is refused too.
TEST_F(GifToWebpTest, FramesTimesCanvasBeyondAnimationBudgetRefused) {
  const std::string gif_data = stubs::MakeTinyFrameGif(2048, 1536, 200);
  std::string webp_data;
  WebpConfiguration config;
  bool converted = true;
  const stubs::CallCost cost = stubs::MeasureCall([&] {
    converted = ImageConverter::ConvertGifToWebp(gif_data, config, &webp_data,
                                                 &handler_);
  });
  EXPECT_FALSE(converted);
  EXPECT_LT(cost.seconds, stubs::kHeaderRefusalSeconds);
  EXPECT_LT(cost.peak_resident_growth, kMaxDecodedImageBytes);
}

// Non-vacuity for the two tests above: the same construction within both
// budgets converts.
TEST_F(GifToWebpTest, TinyFrameGifWithinBudgetsConverts) {
  for (const int frames : {1, 5}) {
    SCOPED_TRACE(frames);
    const std::string gif_data = stubs::MakeTinyFrameGif(64, 48, frames);
    std::string webp_data;
    WebpConfiguration config;
    EXPECT_TRUE(ImageConverter::ConvertGifToWebp(gif_data, config, &webp_data,
                                                 &handler_));
    EXPECT_FALSE(webp_data.empty());
  }
}

// Browsers show a frame of 10 ms or less for 100 ms.  The encoder joins equal
// frames, and the joined frame must be shown as long as they were.
TEST_F(GifToWebpTest, JoinedShortFramesKeepTheirPlaySpeed) {
  for (const int short_ms : {0, 10}) {
    SCOPED_TRACE(short_ms);
    std::vector<GifTestFrame> frames;
    for (int run = 0; run < 2; ++run) {
      frames.push_back({0, 300});
      frames.insert(frames.end(), 5, {1, short_ms});
    }
    WebpConfiguration config;
    std::string webp;
    ASSERT_TRUE(ImageConverter::ConvertGifToWebp(MakeAnimatedGif(frames),
                                                 config, &webp, &handler_));
    const std::vector<int> durations_ms = WebpFrameDurations(webp);
    EXPECT_EQ(4u, durations_ms.size());
    EXPECT_EQ(1600, ShownMs(durations_ms));
  }
}

// Without equal neighbors nothing is joined.
TEST_F(GifToWebpTest, DifferentShortFramesKeepTheirPlaySpeed) {
  const std::vector<int> kGifMs = {0, 10, 50, 0, 10, 100, 20, 0, 10, 50, 10, 0};
  std::vector<GifTestFrame> frames;
  frames.reserve(kGifMs.size());
  for (size_t i = 0; i < kGifMs.size(); ++i) {
    frames.push_back({static_cast<int>(i % 4), kGifMs[i]});
  }
  WebpConfiguration config;
  std::string webp;
  ASSERT_TRUE(ImageConverter::ConvertGifToWebp(MakeAnimatedGif(frames), config,
                                               &webp, &handler_));
  const std::vector<int> durations_ms = WebpFrameDurations(webp);
  EXPECT_EQ(kGifMs.size(), durations_ms.size());
  EXPECT_EQ(1020, ShownMs(kGifMs));
  EXPECT_EQ(1020, ShownMs(durations_ms));
}

// Times above 10 ms are written as they are, also when frames are joined.
TEST_F(GifToWebpTest, LongerFrameTimesAreUnchanged) {
  WebpConfiguration config;
  std::string webp;
  ASSERT_TRUE(ImageConverter::ConvertGifToWebp(
      MakeAnimatedGif(
          {{0, 20}, {1, 30}, {2, 90}, {3, 100}, {0, 110}, {1, 2000}}),
      config, &webp, &handler_));
  EXPECT_EQ((std::vector<int>{20, 30, 90, 100, 110, 2000}),
            WebpFrameDurations(webp));

  ASSERT_TRUE(ImageConverter::ConvertGifToWebp(
      MakeAnimatedGif({{0, 300}, {1, 20}, {1, 20}, {1, 20}, {2, 50}}), config,
      &webp, &handler_));
  EXPECT_EQ((std::vector<int>{300, 60, 50}), WebpFrameDurations(webp));
}

}  // namespace
