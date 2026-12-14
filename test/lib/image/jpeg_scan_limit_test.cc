// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

// The JPEG decoders refuse an image with more than kMaxJpegScans scans, on
// every decode path: the scanline reader, whole-image ReadImage, the
// lossless (DCT coefficient) optimizer and the lossy optimizer.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "gtest/gtest.h"
#include "lib/base/message_handler.h"
#include "lib/image/image_util.h"
#include "lib/image/jpeg_optimizer.h"
#include "lib/image/jpeg_reader.h"
#include "lib/image/read_image.h"
#include "test/lib/image/jpeg_scan_script.h"

namespace {

using pagespeed::NullMessageHandler;
using pagespeed::image_compression::EncodeColorJpegWithScans;
using pagespeed::image_compression::EncodeGrayJpegWithScans;
using pagespeed::image_compression::EncodeStandardProgressiveJpeg;
using pagespeed::image_compression::IMAGE_JPEG;
using pagespeed::image_compression::JpegCompressionOptions;
using pagespeed::image_compression::JpegScanlineReader;
using pagespeed::image_compression::kMaxEncodableColorJpegScans;
using pagespeed::image_compression::kMaxEncodableJpegScans;
using pagespeed::image_compression::kMaxJpegScans;
using pagespeed::image_compression::OptimizeJpeg;
using pagespeed::image_compression::OptimizeJpegWithOptions;
using pagespeed::image_compression::PixelFormat;
using pagespeed::image_compression::ReadImage;

// Counts the SOS markers of a JPEG by walking its marker segments and
// skipping the entropy-coded data after each SOS.
int CountScans(const std::string& jpeg) {
  const auto* data = reinterpret_cast<const uint8_t*>(jpeg.data());
  const size_t size = jpeg.size();
  int scans = 0;
  size_t pos = 2;  // Past SOI.
  while (pos + 4 <= size && data[pos] == 0xFF) {
    const uint8_t marker = data[pos + 1];
    if (marker == 0xD9) {  // EOI
      break;
    }
    const size_t length = (static_cast<size_t>(data[pos + 2]) << 8) |
                          static_cast<size_t>(data[pos + 3]);
    pos += 2 + length;
    if (marker != 0xDA) {  // Not SOS.
      continue;
    }
    ++scans;
    // Entropy-coded data ends at the first marker that is neither a stuffed
    // zero byte nor a restart marker.
    while (pos + 1 < size &&
           (data[pos] != 0xFF || data[pos + 1] == 0x00 ||
            (data[pos + 1] >= 0xD0 && data[pos + 1] <= 0xD7))) {
      ++pos;
    }
  }
  return scans;
}

// Decodes every scanline with a fresh JpegScanlineReader.
bool DecodeWithScanlineReader(const std::string& jpeg) {
  NullMessageHandler handler;
  JpegScanlineReader reader(&handler);
  if (!reader.Initialize(jpeg.data(), jpeg.size())) {
    return false;
  }
  while (reader.HasMoreScanLines()) {
    void* scanline = nullptr;
    if (!reader.ReadNextScanline(&scanline)) {
      return false;
    }
  }
  return true;
}

bool DecodeWholeImage(const std::string& jpeg) {
  NullMessageHandler handler;
  void* pixels = nullptr;
  PixelFormat pixel_format = pagespeed::image_compression::UNSUPPORTED;
  size_t width = 0;
  size_t height = 0;
  size_t stride = 0;
  const bool ok = ReadImage(IMAGE_JPEG, jpeg.data(), jpeg.size(), &pixels,
                            &pixel_format, &width, &height, &stride, &handler);
  free(pixels);
  return ok && width > 0 && height > 0;
}

bool OptimizeLossless(const std::string& jpeg) {
  NullMessageHandler handler;
  std::string out;
  return OptimizeJpeg(jpeg, &out, &handler) && !out.empty();
}

bool OptimizeLossy(const std::string& jpeg) {
  NullMessageHandler handler;
  JpegCompressionOptions options;
  options.lossy = true;
  options.progressive = true;
  std::string out;
  return OptimizeJpegWithOptions(jpeg, &out, options, &handler) && !out.empty();
}

void ExpectAllPathsDecode(const std::string& jpeg) {
  EXPECT_TRUE(DecodeWithScanlineReader(jpeg));
  EXPECT_TRUE(DecodeWholeImage(jpeg));
  EXPECT_TRUE(OptimizeLossless(jpeg));
  EXPECT_TRUE(OptimizeLossy(jpeg));
}

void ExpectAllPathsRefuse(const std::string& jpeg) {
  EXPECT_FALSE(DecodeWithScanlineReader(jpeg));
  EXPECT_FALSE(DecodeWholeImage(jpeg));
  EXPECT_FALSE(OptimizeLossless(jpeg));
  EXPECT_FALSE(OptimizeLossy(jpeg));
}

TEST(JpegScanLimitTest, LimitIs256) { EXPECT_EQ(256, kMaxJpegScans); }

TEST(JpegScanLimitTest, FixturesHaveTheRequestedScanCount) {
  for (const int scans :
       {64, kMaxJpegScans, kMaxJpegScans + 1, kMaxEncodableJpegScans}) {
    const std::string jpeg = EncodeGrayJpegWithScans(scans);
    ASSERT_FALSE(jpeg.empty()) << scans;
    EXPECT_EQ(scans, CountScans(jpeg));
  }
}

TEST(JpegScanLimitTest, StandardProgressiveDecodes) {
  const std::string jpeg = EncodeStandardProgressiveJpeg();
  ASSERT_FALSE(jpeg.empty());
  EXPECT_GT(CountScans(jpeg), 1);
  EXPECT_LE(CountScans(jpeg), 16);
  ExpectAllPathsDecode(jpeg);
}

TEST(JpegScanLimitTest, SixtyFourScansDecode) {
  const std::string jpeg = EncodeGrayJpegWithScans(64);
  ASSERT_FALSE(jpeg.empty());
  ExpectAllPathsDecode(jpeg);
}

TEST(JpegScanLimitTest, ExactlyAtLimitDecodes) {
  const std::string jpeg = EncodeGrayJpegWithScans(kMaxJpegScans);
  ASSERT_FALSE(jpeg.empty());
  ExpectAllPathsDecode(jpeg);
}

TEST(JpegScanLimitTest, OneOverLimitIsRefused) {
  const std::string jpeg = EncodeGrayJpegWithScans(kMaxJpegScans + 1);
  ASSERT_FALSE(jpeg.empty());
  ExpectAllPathsRefuse(jpeg);
}

TEST(JpegScanLimitTest, ManyScansAreRefused) {
  const std::string jpeg = EncodeGrayJpegWithScans(kMaxEncodableJpegScans);
  ASSERT_FALSE(jpeg.empty());
  ExpectAllPathsRefuse(jpeg);
}

TEST(JpegScanLimitTest, ColorFixturesHaveTheRequestedScanCount) {
  for (const int scans :
       {kMaxJpegScans, kMaxJpegScans + 1, kMaxEncodableColorJpegScans}) {
    const std::string jpeg = EncodeColorJpegWithScans(scans);
    ASSERT_FALSE(jpeg.empty()) << scans;
    EXPECT_EQ(scans, CountScans(jpeg));
  }
}

TEST(JpegScanLimitTest, ColorExactlyAtLimitDecodes) {
  const std::string jpeg = EncodeColorJpegWithScans(kMaxJpegScans);
  ASSERT_FALSE(jpeg.empty());
  ExpectAllPathsDecode(jpeg);
}

TEST(JpegScanLimitTest, ColorOverLimitIsRefused) {
  const std::string jpeg = EncodeColorJpegWithScans(kMaxJpegScans + 1);
  ASSERT_FALSE(jpeg.empty());
  ExpectAllPathsRefuse(jpeg);
}

// Reset() clears the reader's libjpeg state and jpeg_create_decompress()
// clears the progress monitor, so a reused reader must install the limit
// again on every Initialize().
TEST(JpegScanLimitTest, ReusedScanlineReaderKeepsTheLimit) {
  const std::string under = EncodeGrayJpegWithScans(64);
  const std::string over = EncodeGrayJpegWithScans(kMaxJpegScans + 1);
  ASSERT_FALSE(under.empty());
  ASSERT_FALSE(over.empty());

  NullMessageHandler handler;
  JpegScanlineReader reader(&handler);

  auto decode_all = [&reader](const std::string& jpeg) {
    if (!reader.Initialize(jpeg.data(), jpeg.size())) {
      return false;
    }
    while (reader.HasMoreScanLines()) {
      void* scanline = nullptr;
      if (!reader.ReadNextScanline(&scanline)) {
        return false;
      }
    }
    return true;
  };

  // A completed decode, then the over-limit file through the Reset() path.
  EXPECT_TRUE(decode_all(under));
  EXPECT_FALSE(decode_all(over));
  // After the refusal, both files again: the limit holds and a valid file
  // still decodes.
  EXPECT_FALSE(decode_all(over));
  EXPECT_TRUE(decode_all(under));
  EXPECT_FALSE(decode_all(over));
}

}  // namespace
