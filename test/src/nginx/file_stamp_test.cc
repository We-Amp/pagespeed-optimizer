// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for noticing a changed file (src/nginx/file_stamp.h).  Each case sets
// the modification time back to the same second, so that a comparison of whole
// seconds would see no change.  The module's use of it is covered by
// t/117-same-second-change.t.

#include "src/nginx/file_stamp.h"

#include "gtest/gtest.h"

#ifndef _WIN32

#include <fcntl.h>
#include <sys/stat.h>

#include <cstdio>
#include <fstream>
#include <string>

#include "test/test_util/temp_dir.h"

namespace pagespeed {
namespace {

class FileStampTest : public ::testing::Test {
 protected:
  // Writes in place, then sets the modification time to a fixed second.
  static void Write(const std::string& path, const std::string& text,
                    long nanoseconds = 0) {
    std::ofstream(path, std::ios::trunc) << text;
    const struct timespec times[2] = {{1700000000, nanoseconds},
                                      {1700000000, nanoseconds}};
    ASSERT_EQ(::utimensat(AT_FDCWD, path.c_str(), times, 0), 0);
  }

  struct stat Stat() const {
    struct stat st{};
    EXPECT_EQ(::stat(path_.c_str(), &st), 0);
    return st;
  }

  test::TempDir dir_;
  const std::string path_ = dir_.path() + "/published.conf";
};

TEST_F(FileStampTest, AnUntouchedFileKeepsItsStamp) {
  Write(path_, "a=1\n");
  const FileStamp stamp = FileStamp::Of(Stat());
  EXPECT_EQ(FileStamp::Of(Stat()), stamp);
  EXPECT_NE(stamp, FileStamp{}) << "a file that was never read must be read";
}

TEST_F(FileStampTest, AReplacedFileWithTheSameTimeAndSizeDiffers) {
  Write(path_, "a=1\n");
  const struct stat before = Stat();
  Write(path_ + ".tmp", "a=2\n");
  ASSERT_EQ(std::rename((path_ + ".tmp").c_str(), path_.c_str()), 0);
  const struct stat after = Stat();
  ASSERT_EQ(after.st_mtime, before.st_mtime);
  ASSERT_EQ(after.st_size, before.st_size);
  EXPECT_NE(FileStamp::Of(after), FileStamp::Of(before));
}

TEST_F(FileStampTest, EachPartCounts) {
  Write(path_, "a=1\n");
  const FileStamp stamp = FileStamp::Of(Stat());
  for (int64_t FileStamp::* part :
       {&FileStamp::device, &FileStamp::inode, &FileStamp::size,
        &FileStamp::modified_ns, &FileStamp::changed_ns}) {
    FileStamp other = stamp;
    other.*part += 1;
    EXPECT_NE(other, stamp);
  }
}

TEST_F(FileStampTest, ReadsPartsOfASecond) {
  Write(path_, "a=1\n", 5'000'000);
  const FileStamp first = FileStamp::Of(Stat());
  Write(path_, "a=2\n", 9'000'000);
  EXPECT_EQ(FileStamp::Of(Stat()).modified_ns - first.modified_ns, 4'000'000);
}

}  // namespace
}  // namespace pagespeed

#else  // _WIN32

// The nginx module is not built there; the header only has to compile.
TEST(FileStampTest, NotApplicableOnWindows) { SUCCEED(); }

#endif  // _WIN32
