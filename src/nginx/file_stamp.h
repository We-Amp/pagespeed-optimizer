// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_FILE_STAMP_H_
#define PAGESPEED_SRC_NGINX_FILE_STAMP_H_

// Tells whether a file the optimizer publishes has changed since it was read.
//
// The modification time in whole seconds is not enough: a file written twice
// within one second keeps it, and the second version would go unread until
// the next change.  The optimizer replaces these files by renaming a new one
// over them, so the inode changes with nearly every write; the size and the
// times in nanoseconds cover a reused inode and a file written in place.
//
// Take the stamp BEFORE reading the file.  A change during the read then
// shows as a different stamp at the next check, and the file is read again.
//
// Pure C++ (no nginx headers), so it is testable without an nginx build.

#include <sys/stat.h>

#include <cstdint>

namespace pagespeed {

struct FileStamp {
  int64_t device = 0;
  int64_t inode = 0;
  int64_t size = 0;
  int64_t modified_ns = 0;
  // Unlike the modification time, no tool can set this one back.
  int64_t changed_ns = 0;

  // The default stamp is that of no file: it differs from every real one.
  bool operator==(const FileStamp&) const = default;

  static FileStamp Of(const struct stat& st) {
    FileStamp stamp;
    stamp.device = static_cast<int64_t>(st.st_dev);
    stamp.inode = static_cast<int64_t>(st.st_ino);
    stamp.size = static_cast<int64_t>(st.st_size);
#if defined(_WIN32)
    stamp.modified_ns = Nanoseconds(st.st_mtime, 0);
    stamp.changed_ns = Nanoseconds(st.st_ctime, 0);
#elif defined(__APPLE__)
    stamp.modified_ns =
        Nanoseconds(st.st_mtimespec.tv_sec, st.st_mtimespec.tv_nsec);
    stamp.changed_ns =
        Nanoseconds(st.st_ctimespec.tv_sec, st.st_ctimespec.tv_nsec);
#else
    stamp.modified_ns = Nanoseconds(st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
    stamp.changed_ns = Nanoseconds(st.st_ctim.tv_sec, st.st_ctim.tv_nsec);
#endif
    return stamp;
  }

 private:
  static int64_t Nanoseconds(int64_t seconds, int64_t nanoseconds) {
    return seconds * 1'000'000'000 + nanoseconds;
  }
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_FILE_STAMP_H_
