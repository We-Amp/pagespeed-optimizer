// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "test/lib/image/jpeg_scan_script.h"

#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

extern "C" {
#include "jpeglib.h"  // NOLINT
}

namespace pagespeed::image_compression {

namespace {

constexpr int kDctCoefficients = 64;
constexpr int kMaxRefinementBit = 10;
// The encoder refuses an image with more AC scans than this.
constexpr int kMaxAcScans = 252;

void EncoderErrorExit(j_common_ptr cinfo) {
  longjmp(*static_cast<jmp_buf*>(cinfo->client_data), 1);
}

void EncoderOutputMessage(j_common_ptr /*cinfo*/) {}

jpeg_scan_info SingleComponentScan(int component, int ss, int se, int ah,
                                   int al) {
  jpeg_scan_info scan{};
  scan.comps_in_scan = 1;
  scan.component_index[0] = component;
  scan.Ss = ss;
  scan.Se = se;
  scan.Ah = ah;
  scan.Al = al;
  return scan;
}

// Successive approximation: a first scan at bit `bits` followed by `bits`
// refinement scans, one bit each, over coefficients ss..se of `component`.
void AppendSuccessiveApproximation(int component, int ss, int se, int bits,
                                   std::vector<jpeg_scan_info>* script) {
  script->push_back(SingleComponentScan(component, ss, se, 0, bits));
  for (int bit = bits; bit > 0; --bit) {
    script->push_back(SingleComponentScan(component, ss, se, bit, bit - 1));
  }
}

// Per component a DC scan and one spectral-selection scan per AC coefficient
// (64 scans each), plus refinement scans, DC first, until the total is
// exactly num_scans. Every DC scan precedes every AC scan.
std::vector<jpeg_scan_info> BuildScanScript(int num_scans, int components) {
  int extra = num_scans - (components * kDctCoefficients);
  auto take = [&extra](int most) {
    const int bits = extra < most ? extra : most;
    extra -= bits;
    return bits;
  };
  std::vector<jpeg_scan_info> script;
  for (int c = 0; c < components; ++c) {
    AppendSuccessiveApproximation(c, 0, 0, take(kMaxRefinementBit), &script);
  }
  int ac_refinements_left = kMaxAcScans - (components * (kDctCoefficients - 1));
  for (int c = 0; c < components; ++c) {
    for (int k = 1; k < kDctCoefficients; ++k) {
      const int bits =
          take(ac_refinements_left < kMaxRefinementBit ? ac_refinements_left
                                                       : kMaxRefinementBit);
      ac_refinements_left -= bits;
      AppendSuccessiveApproximation(c, k, k, bits, &script);
    }
  }
  if (extra != 0) {
    return {};
  }
  return script;
}

// Encodes width x height pixels of `components` channels. A null script
// selects jpeg_simple_progression().
std::string Encode(int width, int height, int components,
                   const std::vector<jpeg_scan_info>* script) {
  std::vector<JSAMPLE> pixels(static_cast<size_t>(width) * height * components);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width * components; ++x) {
      // A pattern with energy in many AC coefficients.
      pixels[(static_cast<size_t>(y) * width * components) + x] =
          static_cast<JSAMPLE>(((x * 37) ^ (y * 91)) + (x * y));
    }
  }

  jpeg_compress_struct cinfo{};
  jpeg_error_mgr jerr{};
  unsigned char* out = nullptr;
  unsigned long out_size = 0;  // NOLINT(runtime/int): libjpeg API type.
  jmp_buf env;
  if (setjmp(env)) {
    jpeg_destroy_compress(&cinfo);
    free(out);
    return {};
  }
  cinfo.err = jpeg_std_error(&jerr);
  jerr.error_exit = &EncoderErrorExit;
  jerr.output_message = &EncoderOutputMessage;
  jpeg_create_compress(&cinfo);
  cinfo.client_data = static_cast<void*>(&env);
  jpeg_mem_dest(&cinfo, &out, &out_size);

  cinfo.image_width = width;
  cinfo.image_height = height;
  cinfo.input_components = components;
  cinfo.in_color_space = components == 1 ? JCS_GRAYSCALE : JCS_RGB;
  jpeg_set_defaults(&cinfo);
  jpeg_set_quality(&cinfo, 95, TRUE);
  if (script == nullptr) {
    jpeg_simple_progression(&cinfo);
  } else {
    cinfo.scan_info = script->data();
    cinfo.num_scans = static_cast<int>(script->size());
  }

  jpeg_start_compress(&cinfo, TRUE);
  while (cinfo.next_scanline < cinfo.image_height) {
    JSAMPROW row =
        &pixels[static_cast<size_t>(cinfo.next_scanline) * width * components];
    jpeg_write_scanlines(&cinfo, &row, 1);
  }
  jpeg_finish_compress(&cinfo);
  jpeg_destroy_compress(&cinfo);

  std::string result(reinterpret_cast<const char*>(out), out_size);
  free(out);
  return result;
}

}  // namespace

std::string EncodeGrayJpegWithScans(int num_scans, int width, int height) {
  if (num_scans < kDctCoefficients || num_scans > kMaxEncodableJpegScans) {
    return {};
  }
  const std::vector<jpeg_scan_info> script = BuildScanScript(num_scans, 1);
  return Encode(width, height, /*components=*/1, &script);
}

std::string EncodeColorJpegWithScans(int num_scans, int width, int height) {
  if (num_scans < kMinEncodableColorJpegScans ||
      num_scans > kMaxEncodableColorJpegScans) {
    return {};
  }
  const std::vector<jpeg_scan_info> script = BuildScanScript(num_scans, 3);
  if (script.empty()) {
    return {};
  }
  return Encode(width, height, /*components=*/3, &script);
}

std::string EncodeStandardProgressiveJpeg(int width, int height) {
  return Encode(width, height, /*components=*/3, /*script=*/nullptr);
}

}  // namespace pagespeed::image_compression
