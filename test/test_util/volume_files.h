// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Test helpers for cache volume files: copies of a volume under another name,
// and the lock a process holds while it opens one.

#ifndef TEST_TEST_UTIL_VOLUME_FILES_H_
#define TEST_TEST_UTIL_VOLUME_FILES_H_

#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "volume.hpp"

namespace pagespeed::test {

// The file name of a volume configured as "<stem><ext>", for the cache format
// `delta` away from this build's.
inline std::string OtherFormatVolumeName(const std::string& stem,
                                         const std::string& ext, int delta) {
  return stem + "-" +
         std::to_string(cyclone::VolumeHeader::kFormatVersionMajor + delta) +
         "-0123456789abcdef" + ext;
}

// Copies the start of the volume `from`, with its header, to `to`.  Returns
// false when that fails.
inline bool CopyVolumeStart(const std::string& from, const std::string& to) {
  std::vector<char> start(size_t{64} * 1024);
  const auto size = static_cast<std::streamsize>(start.size());
  std::ifstream in(from, std::ios::binary);
  in.read(start.data(), size);
  if (in.gcount() != size) return false;
  std::ofstream out(to, std::ios::binary);
  out.write(start.data(), size);
  out.close();
  return out.good();
}

#ifndef _WIN32
// Holds the lock a process holds while it opens a volume, for as long as the
// object lives.  The byte is Cyclone's kInitLockByte (src/core/volume.cpp);
// where open-file-description locks are missing, Cyclone uses flock.
class HeldVolumeOpenLock {
 public:
  explicit HeldVolumeOpenLock(const std::string& path)
      : fd_(::open(path.c_str(), O_RDWR | O_CLOEXEC)) {
    if (fd_ < 0) return;
#if defined(F_OFD_SETLK)
    struct flock lock = {};
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    lock.l_start = static_cast<off_t>(0x7FFFFFFFFFFFFFFELL);
    lock.l_len = 1;
    held_ = ::fcntl(fd_, F_OFD_SETLK, &lock) == 0;
#else
    held_ = ::flock(fd_, LOCK_EX | LOCK_NB) == 0;
#endif
  }
  ~HeldVolumeOpenLock() {
    if (fd_ >= 0) ::close(fd_);
  }
  HeldVolumeOpenLock(const HeldVolumeOpenLock&) = delete;
  HeldVolumeOpenLock& operator=(const HeldVolumeOpenLock&) = delete;
  bool held() const { return held_; }

 private:
  int fd_ = -1;
  bool held_ = false;
};
#endif  // !_WIN32

}  // namespace pagespeed::test

#endif  // TEST_TEST_UTIL_VOLUME_FILES_H_
