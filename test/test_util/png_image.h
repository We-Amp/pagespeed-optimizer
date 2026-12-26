// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// In-memory PNG helpers for tests that feed the visual-regression path.
// Extracted from visual_regression_gate_test.cc so the critical-CSS validator
// tests can build the same synthetic screenshots without a second copy.

#ifndef TEST_TEST_UTIL_PNG_IMAGE_H_
#define TEST_TEST_UTIL_PNG_IMAGE_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "png.h"  // NOLINT

namespace pagespeed {
namespace test {

// Encode RGBA pixel data into a PNG in memory.  Returns {} on failure.
inline std::vector<uint8_t> EncodePng(const std::vector<uint8_t>& rgba,
                                      uint32_t width, uint32_t height) {
  std::vector<uint8_t> output;

  png_structp png =
      png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
  if (!png) return {};

  png_infop info = png_create_info_struct(png);
  if (!info) {
    png_destroy_write_struct(&png, nullptr);
    return {};
  }

  if (setjmp(png_jmpbuf(png))) {
    png_destroy_write_struct(&png, &info);
    return {};
  }

  struct WriteState {
    std::vector<uint8_t>* vec;
  };
  WriteState state{&output};

  png_set_write_fn(
      png, &state,
      [](png_structp p, png_bytep data, png_size_t len) {
        auto* s = static_cast<WriteState*>(png_get_io_ptr(p));
        s->vec->insert(s->vec->end(), data, data + len);
      },
      [](png_structp) {});

  png_set_IHDR(png, info, width, height, 8, PNG_COLOR_TYPE_RGBA,
               PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
               PNG_FILTER_TYPE_DEFAULT);

  png_write_info(png, info);

  std::vector<png_bytep> row_ptrs(height);
  for (uint32_t y = 0; y < height; ++y) {
    row_ptrs[y] =
        const_cast<png_bytep>(rgba.data() + static_cast<size_t>(y) * width * 4);
  }

  png_write_image(png, row_ptrs.data());
  png_write_end(png, nullptr);
  png_destroy_write_struct(&png, &info);

  return output;
}

// Makes an animated PNG with two frames, which both look like |png|.
inline std::string MakeAnimatedPng(std::string_view png) {
  auto append = [](std::string* out, uint32_t value, int num_bytes) {
    for (int shift = 8 * (num_bytes - 1); shift >= 0; shift -= 8) {
      out->push_back(static_cast<char>((value >> shift) & 0xFF));
    }
  };
  auto chunk = [&append](std::string_view type, std::string_view data) {
    std::string type_and_data(type);
    type_and_data.append(data);
    uint32_t crc = 0xFFFFFFFFu;
    for (const char c : type_and_data) {
      crc ^= static_cast<uint8_t>(c);
      for (int bit = 0; bit < 8; ++bit) {
        crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xEDB88320u : 0);
      }
    }
    std::string out;
    append(&out, static_cast<uint32_t>(data.size()), 4);
    out += type_and_data;
    append(&out, ~crc, 4);
    return out;
  };
  // Sequence number, size, offset, delay of 1/10 s, dispose and blend.
  auto frame_control = [&](uint32_t sequence) {
    std::string data;
    append(&data, sequence, 4);
    data.append(png.substr(16, 8));
    data.append(8, '\0');
    append(&data, 1, 2);
    append(&data, 10, 2);
    data.append(2, '\0');
    return chunk("fcTL", data);
  };
  std::string control;  // Two frames, repeated for ever.
  append(&control, 2, 4);
  append(&control, 0, 4);
  std::string frame_data;
  append(&frame_data, 2, 4);
  constexpr size_t kIhdrEnd = 8 + 25;
  size_t pos = kIhdrEnd;
  while (png.substr(pos + 4, 4) != "IEND") {
    uint32_t size = 0;
    for (size_t i = 0; i < 4; ++i) {
      size = (size << 8) | static_cast<uint8_t>(png[pos + i]);
    }
    if (png.substr(pos + 4, 4) == "IDAT") {
      frame_data.append(png.substr(pos + 8, size));
    }
    pos += 12 + size;
  }
  std::string out(png.substr(0, kIhdrEnd));
  out += chunk("acTL", control);
  out += frame_control(0);
  out += png.substr(kIhdrEnd, pos - kIhdrEnd);
  out += frame_control(1);
  out += chunk("fdAT", frame_data);
  out += png.substr(pos);
  return out;
}

// Solid-color RGBA image.
inline std::vector<uint8_t> MakeSolidImage(uint32_t width, uint32_t height,
                                           uint8_t r, uint8_t g, uint8_t b,
                                           uint8_t a = 255) {
  std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
  for (size_t i = 0; i < pixels.size(); i += 4) {
    pixels[i] = r;
    pixels[i + 1] = g;
    pixels[i + 2] = b;
    pixels[i + 3] = a;
  }
  return pixels;
}

}  // namespace test
}  // namespace pagespeed

#endif  // TEST_TEST_UTIL_PNG_IMAGE_H_
