// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Images that state two sizes.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "lib/base/message_handler.h"
#include "lib/classify/capability_mask.h"
#include "src/worker/image_transcoder.h"
#include "test/lib/image/oversized_image_stubs.h"

namespace {

using pagespeed::CapabilityMask;
using pagespeed::DecodedImage;
using pagespeed::ImageTranscoder;
using pagespeed::ImageTranscoderConfig;
using pagespeed::MultiTranscodeResult;
using pagespeed::NullMessageHandler;

namespace stubs = pagespeed::image_compression::test_stubs;

// Helper to read a test file into a string.
std::string ReadTestFile(const std::string& filename) {
  std::string path = "test/lib/image/testdata/" + filename;
  std::ifstream file(path, std::ios::binary);
  if (!file.is_open()) {
    return "";
  }
  return std::string((std::istreambuf_iterator<char>(file)),
                     std::istreambuf_iterator<char>());
}

constexpr size_t kBudget = ImageTranscoder::kMaxDecodedPixels;

const std::vector<CapabilityMask::ImageFormat> kAllSlots = {
    CapabilityMask::ImageFormat::kOriginal, CapabilityMask::ImageFormat::kWebP,
    CapabilityMask::ImageFormat::kAvif};

// The four bytes of `number`, most significant first.
std::string FourBytes(uint32_t number) {
  return {static_cast<char>(number >> 24), static_cast<char>(number >> 16),
          static_cast<char>(number >> 8), static_cast<char>(number)};
}

// An image with a second size inside the file that contradicts its header is
// refused, without memory in proportion to it.
class ContradictingSizeTest : public testing::Test {
 public:
  ContradictingSizeTest() : transcoder_(ImageTranscoderConfig{}, &handler_) {}

 protected:
  void ExpectRefused(const std::string& image) {
    MultiTranscodeResult result;
    const stubs::CallCost cost = stubs::MeasureCall([&] {
      result = transcoder_.TranscodeMultiResized(
          image, kAllSlots, CapabilityMask::Viewport::kDesktop);
    });
    EXPECT_FALSE(result.webp.success);
    EXPECT_FALSE(result.avif.success);
    EXPECT_LT(cost.peak_resident_growth, kBudget);
    EXPECT_TRUE(transcoder_.DecodeToPixels(image).pixel_buffer.empty());
  }

  NullMessageHandler handler_;
  ImageTranscoder transcoder_;
};

TEST_F(ContradictingSizeTest, JpegWithASecondFrameHeader) {
  const std::string jpeg = ReadTestFile("jpeg/quality100.jpg");
  ASSERT_FALSE(transcoder_.DecodeToPixels(jpeg).pixel_buffer.empty());
  // SOFn: marker(2) length(2) precision(1) height(2) width(2) ...
  size_t at = 2;
  size_t length = 0;
  while (at + 4 < jpeg.size()) {
    const auto marker = static_cast<uint8_t>(jpeg[at + 1]);
    length = 2 + static_cast<size_t>(static_cast<uint8_t>(jpeg[at + 2])) * 256 +
             static_cast<uint8_t>(jpeg[at + 3]);
    if (marker >= 0xc0 && marker <= 0xc2) break;
    at += length;
  }
  ASSERT_LT(at + length, jpeg.size());
  std::string second = jpeg.substr(at, length);
  second.replace(5, 4, std::string("\x3e\x80\x3e\x80", 4));  // 16000x16000
  std::string image = jpeg;
  image.insert(at + length, second);
  ExpectRefused(image);
}

TEST_F(ContradictingSizeTest, PngWithASecondHeader) {
  const std::string png = stubs::MakeZeroFilledPng(16, 16, 8, 2);
  ASSERT_FALSE(transcoder_.DecodeToPixels(png).pixel_buffer.empty());
  std::string chunk = "IHDR" + FourBytes(16000) + FourBytes(16000) +
                      std::string("\x08\x02\x00\x00\x00", 5);
  uint32_t crc = 0xffffffffu;
  for (const char c : chunk) {
    crc ^= static_cast<uint8_t>(c);
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xedb88320u : 0u);
    }
  }
  std::string image = png;
  image.insert(33, FourBytes(13) + chunk + FourBytes(~crc));
  ExpectRefused(image);
}

TEST_F(ContradictingSizeTest, GifWithAFrameLargerThanTheScreen) {
  std::string gif = stubs::MakeTinyFrameGif(16, 16, 1);
  ASSERT_FALSE(transcoder_.DecodeToPixels(gif).pixel_buffer.empty());
  // Image descriptor: 0x2c left(2) top(2) width(2) height(2).
  const size_t at = gif.find('\x2c');
  ASSERT_NE(std::string::npos, at);
  gif.replace(at + 5, 4, std::string("\x80\x3e\x80\x3e", 4));
  ExpectRefused(gif);
}

TEST_F(ContradictingSizeTest, WebpWithACanvasOtherThanTheImage) {
  const MultiTranscodeResult encoded =
      transcoder_.TranscodeMulti(ReadTestFile("jpeg/quality100.jpg"),
                                 {CapabilityMask::ImageFormat::kWebP});
  ASSERT_TRUE(encoded.webp.success);
  const std::string& webp = encoded.webp.output_data;
  ASSERT_EQ("VP8 ", webp.substr(12, 4));
  // VP8X: flags(1) reserved(3) width-1(3) height-1(3).
  const auto extended = [&](uint32_t width, uint32_t height) {
    std::string body("WEBPVP8X\x0a\x00\x00\x00\x00\x00\x00\x00", 16);
    for (const uint32_t side : {width - 1, height - 1}) {
      for (int shift = 0; shift < 24; shift += 8) {
        body.push_back(static_cast<char>((side >> shift) & 0xff));
      }
    }
    body += webp.substr(12);
    std::string size = FourBytes(static_cast<uint32_t>(body.size()));
    std::reverse(size.begin(), size.end());
    return "RIFF" + size + body;
  };
  const DecodedImage plain = transcoder_.DecodeToPixels(webp);
  ASSERT_FALSE(plain.pixel_buffer.empty());
  ASSERT_FALSE(transcoder_.DecodeToPixels(extended(plain.width, plain.height))
                   .pixel_buffer.empty());
  ExpectRefused(extended(16, 16));
}

}  // namespace
