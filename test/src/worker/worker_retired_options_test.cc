// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Options that lost their feature must still be accepted: an unchanged unit
// file or container setting that passes one has to keep starting the worker
// after an upgrade.  The options are parsed in order and --help exits 0 when
// it is reached, so "--allow-private-urls --help" shows whether the option is
// accepted without starting anything.  Options whose value decides whether the
// worker starts are checked here in the same way.

#include "gtest/gtest.h"

#ifndef _WIN32

#include <sys/wait.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

struct RunResult {
  int exit_code = -1;
  std::string err;  // stderr only
};

RunResult RunWorker(const std::string& args) {
  RunResult r;
  const char* binary = std::getenv("FACTORY_WORKER");
  if (binary == nullptr) return r;
  const std::string command =
      "'" + std::string(binary) + "' " + args + " 2>&1 >/dev/null";
  FILE* pipe = ::popen(command.c_str(), "r");
  if (pipe == nullptr) return r;
  std::array<char, 4096> buf;
  size_t n = 0;
  while ((n = std::fread(buf.data(), 1, buf.size(), pipe)) > 0) {
    r.err.append(buf.data(), n);
  }
  const int status = ::pclose(pipe);
  if (WIFEXITED(status)) r.exit_code = WEXITSTATUS(status);
  return r;
}

int Count(const std::string& haystack, const std::string& needle) {
  int count = 0;
  for (size_t pos = haystack.find(needle); pos != std::string::npos;
       pos = haystack.find(needle, pos + needle.size())) {
    ++count;
  }
  return count;
}

TEST(WorkerRetiredOptionsTest, AllowPrivateUrlsIsAcceptedWithOneNotice) {
  const RunResult r =
      RunWorker("--allow-private-urls --allow-private-urls --help");
  EXPECT_EQ(r.exit_code, 0) << r.err;
  EXPECT_EQ(Count(r.err, "--allow-private-urls is deprecated and ignored"), 1)
      << r.err;
}

TEST(WorkerRetiredOptionsTest, NoNoticeWithoutTheOption) {
  const RunResult r = RunWorker("--help");
  EXPECT_EQ(r.exit_code, 0) << r.err;
  EXPECT_EQ(Count(r.err, "deprecated and ignored: page captures"), 0) << r.err;
}

// The control: an option the worker does not know still stops it.
TEST(WorkerRetiredOptionsTest, UnknownOptionIsStillRefused) {
  const RunResult r = RunWorker("--allow-private-urlz --help");
  EXPECT_EQ(r.exit_code, 1);
  EXPECT_NE(r.err.find("Unknown option: --allow-private-urlz"),
            std::string::npos)
      << r.err;
}

// --block-purges takes a list of words; a list it cannot read stops the
// worker, because starting without the block would leave purging open.
TEST(WorkerBlockPurgesOptionTest, TakesTheKnownWords) {
  for (const char* value : {"none", "all", "api", "whole",
                            "method,console,api,whole", "' API , whole'"}) {
    const RunResult r =
        RunWorker("--block-purges " + std::string(value) + " --help");
    EXPECT_EQ(r.exit_code, 0) << value << ": " << r.err;
  }
}

TEST(WorkerBlockPurgesOptionTest, RefusesAnythingElse) {
  for (const char* value : {"apis", "''", "api,", "none,api"}) {
    const RunResult r =
        RunWorker("--block-purges " + std::string(value) + " --help");
    EXPECT_EQ(r.exit_code, 1) << value;
    EXPECT_NE(r.err.find("Error: --block-purges: "), std::string::npos)
        << r.err;
  }
}

}  // namespace

#else  // _WIN32

TEST(WorkerRetiredOptionsTest, SkippedOnWindows) {
  GTEST_SKIP() << "uses popen and wait statuses";
}

#endif  // _WIN32
