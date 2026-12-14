// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "test/lib/image/oversized_image_stubs.h"

#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#if defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#if defined(__linux__)
#include <fcntl.h>
#endif
#if defined(__GLIBC__)
#include <malloc.h>
#endif

namespace pagespeed::image_compression::test_stubs {

namespace {

void AppendBigEndian16(std::string* out, uint32_t value) {
  out->push_back(static_cast<char>((value >> 8) & 0xff));
  out->push_back(static_cast<char>(value & 0xff));
}

void AppendBigEndian32(std::string* out, uint32_t value) {
  AppendBigEndian16(out, value >> 16);
  AppendBigEndian16(out, value & 0xffff);
}

void AppendLittleEndian16(std::string* out, uint32_t value) {
  out->push_back(static_cast<char>(value & 0xff));
  out->push_back(static_cast<char>((value >> 8) & 0xff));
}

// A JPEG marker segment: FF <marker> <length> <payload>.
void AppendJpegSegment(std::string* out, uint8_t marker,
                       const std::string& payload) {
  out->push_back(static_cast<char>(0xff));
  out->push_back(static_cast<char>(marker));
  AppendBigEndian16(out, static_cast<uint32_t>(payload.size() + 2));
  out->append(payload);
}

// A Huffman table with two one- and two-bit codes for symbols 0 and 1.
std::string MinimalHuffmanTable(uint8_t table_class) {
  std::string payload(1, static_cast<char>(table_class << 4));
  payload.push_back(1);  // One code of length 1.
  payload.push_back(1);  // One code of length 2.
  payload.append(14, '\0');
  payload.push_back(0);  // Symbols.
  payload.push_back(1);
  return payload;
}

void AppendPngChunk(std::string* out, std::string_view type,
                    std::string_view data) {
  AppendBigEndian32(out, static_cast<uint32_t>(data.size()));
  const size_t type_offset = out->size();
  out->append(type);
  out->append(data);
  uLong crc = crc32(0L, Z_NULL, 0);
  crc = crc32(crc, reinterpret_cast<const Bytef*>(out->data() + type_offset),
              static_cast<uInt>(type.size() + data.size()));
  AppendBigEndian32(out, static_cast<uint32_t>(crc));
}

int PngChannels(int color_type) {
  switch (color_type) {
    case 2:  // RGB
      return 3;
    case 4:  // Gray + alpha
      return 2;
    case 6:  // RGBA
      return 4;
    default:  // Gray, palette
      return 1;
  }
}

}  // namespace

std::string MakeHeaderOnlyJpeg(uint16_t width, uint16_t height,
                               bool progressive) {
  std::string out("\xff\xd8", 2);  // SOI

  std::string dqt(1, '\0');  // 8-bit table 0.
  dqt.append(64, '\x01');
  AppendJpegSegment(&out, 0xdb, dqt);

  std::string sof(1, '\x08');  // 8-bit samples.
  AppendBigEndian16(&sof, height);
  AppendBigEndian16(&sof, width);
  sof.push_back(3);
  const char components[3][3] = {{1, 0x22, 0}, {2, 0x11, 0}, {3, 0x11, 0}};
  for (const auto& component : components) {
    sof.append(component, 3);
  }
  AppendJpegSegment(&out, progressive ? 0xc2 : 0xc0, sof);

  AppendJpegSegment(&out, 0xc4, MinimalHuffmanTable(0));
  AppendJpegSegment(&out, 0xc4, MinimalHuffmanTable(1));

  std::string sos(1, '\x03');
  for (char id = 1; id <= 3; ++id) {
    sos.push_back(id);
    sos.push_back(0);  // DC and AC table 0.
  }
  sos.push_back(0);                     // Ss
  sos.push_back(progressive ? 0 : 63);  // Se: DC-first when progressive
  sos.push_back(0);                     // Ah/Al
  AppendJpegSegment(&out, 0xda, sos);

  out.append("\xff\xd9", 2);  // EOI, with no scan data before it.
  return out;
}

std::string MakeTinyFrameGif(uint16_t width, uint16_t height, int frames) {
  std::string out("GIF89a");
  AppendLittleEndian16(&out, width);
  AppendLittleEndian16(&out, height);
  out.push_back(static_cast<char>(0x80));  // Global color table, 2 entries.
  out.push_back(0);                        // Background color index.
  out.push_back(0);                        // Pixel aspect ratio.
  out.append("\x00\x00\x00\xff\xff\xff", 6);
  if (frames > 1) {
    out.append("\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00", 19);
  }
  for (int i = 0; i < frames; ++i) {
    if (frames > 1) {
      // Graphic control extension: 10 ms delay.
      out.append("\x21\xf9\x04\x00\x01\x00\x00\x00", 8);
    }
    out.push_back(0x2c);  // Image descriptor.
    AppendLittleEndian16(&out, static_cast<uint32_t>(i % width));
    AppendLittleEndian16(&out, 0);
    AppendLittleEndian16(&out, 1);
    AppendLittleEndian16(&out, 1);
    out.push_back(0);
    // LZW minimum code size 2, one sub-block holding clear, 0, end.
    out.append("\x02\x02\x44\x01\x00", 5);
  }
  out.push_back(0x3b);  // Trailer.
  return out;
}

std::string MakeZeroFilledPng(uint32_t width, uint32_t height, int bit_depth,
                              int color_type) {
  const uint64_t row_bytes =
      (static_cast<uint64_t>(width) * PngChannels(color_type) * bit_depth + 7) /
      8;
  uint64_t remaining = (row_bytes + 1) * height;  // Filter byte per row.

  z_stream stream = {};
  if (deflateInit(&stream, Z_BEST_COMPRESSION) != Z_OK) {
    return {};
  }
  const std::vector<Bytef> zeros(1 << 16, 0);
  std::vector<Bytef> chunk(1 << 16);
  std::string idat;
  int flush = Z_NO_FLUSH;
  do {
    const auto take =
        static_cast<uInt>(std::min<uint64_t>(remaining, zeros.size()));
    remaining -= take;
    flush = remaining == 0 ? Z_FINISH : Z_NO_FLUSH;
    stream.next_in = const_cast<Bytef*>(zeros.data());
    stream.avail_in = take;
    do {
      stream.next_out = chunk.data();
      stream.avail_out = static_cast<uInt>(chunk.size());
      deflate(&stream, flush);
      idat.append(reinterpret_cast<const char*>(chunk.data()),
                  chunk.size() - stream.avail_out);
    } while (stream.avail_out == 0);
  } while (flush != Z_FINISH);
  deflateEnd(&stream);

  std::string ihdr;
  AppendBigEndian32(&ihdr, width);
  AppendBigEndian32(&ihdr, height);
  ihdr.push_back(static_cast<char>(bit_depth));
  ihdr.push_back(static_cast<char>(color_type));
  ihdr.append(3, '\0');  // Deflate, adaptive filtering, no interlace.

  std::string out("\x89PNG\r\n\x1a\n", 8);
  AppendPngChunk(&out, "IHDR", ihdr);
  AppendPngChunk(&out, "IDAT", idat);
  AppendPngChunk(&out, "IEND", std::string_view());
  return out;
}

uint64_t PeakResidentBytes() {
#if defined(__linux__) || defined(__APPLE__)
  struct rusage usage = {};
  if (getrusage(RUSAGE_SELF, &usage) != 0) {
    return 0;
  }
#if defined(__APPLE__)
  return static_cast<uint64_t>(usage.ru_maxrss);  // Bytes.
#else
  return static_cast<uint64_t>(usage.ru_maxrss) * 1024;  // Kilobytes.
#endif
#else
  return 0;
#endif
}

#if defined(__linux__) || defined(__APPLE__)
namespace {

// In a freshly forked child: returns heap the parent freed but still holds
// to the system, so that the call cannot reuse it unseen, and restarts the
// peak resident size from what the child now holds.  Returns false where
// the peak could not be restarted; the growth reported can then be lower
// than the call's own.
bool ForgetInheritedPeak() {
#if defined(__GLIBC__)
  malloc_trim(0);
#endif
#if defined(__linux__)
  const int fd = open("/proc/self/clear_refs", O_WRONLY | O_CLOEXEC);
  if (fd < 0) return false;
  // "5" resets the peak resident size to the current one.
  const bool reset = write(fd, "5", 1) == 1;
  close(fd);
  return reset;
#else
  return false;
#endif
}

}  // namespace
#endif

CallCost MeasureInChild(const std::function<void()>& fn) {
  CallCost cost;
#if defined(__linux__) || defined(__APPLE__)
  int fds[2];
  if (pipe(fds) == 0) {
    const pid_t pid = fork();
    if (pid == 0) {
      close(fds[0]);
      const bool peak_reset = ForgetInheritedPeak();
      const uint64_t peak_before = PeakResidentBytes();
      const auto start = std::chrono::steady_clock::now();
      fn();
      CallCost child;
      child.seconds = std::chrono::duration<double>(
                          std::chrono::steady_clock::now() - start)
                          .count();
      const uint64_t peak_after = PeakResidentBytes();
      child.peak_resident_growth =
          peak_after > peak_before ? peak_after - peak_before : 0;
      child.memory_measured = true;
      child.peak_reset = peak_reset;
      const ssize_t written = write(fds[1], &child, sizeof(child));
      _exit(written == static_cast<ssize_t>(sizeof(child)) ? 0 : 1);
    }
    close(fds[1]);
    if (pid > 0) {
      CallCost child;
      const ssize_t got = read(fds[0], &child, sizeof(child));
      int status = 0;
      waitpid(pid, &status, 0);
      close(fds[0]);
      if (got == static_cast<ssize_t>(sizeof(child)) && WIFEXITED(status) &&
          WEXITSTATUS(status) == 0) {
        return child;
      }
      cost.seconds = std::numeric_limits<double>::infinity();
      cost.peak_resident_growth = std::numeric_limits<uint64_t>::max();
      cost.memory_measured = true;
      cost.peak_reset = true;  // The maximum must fail the bounds.
      return cost;
    }
    close(fds[0]);
  }
#endif
  const auto start = std::chrono::steady_clock::now();
  fn();
  cost.seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start)
          .count();
  return cost;
}

}  // namespace pagespeed::image_compression::test_stubs
