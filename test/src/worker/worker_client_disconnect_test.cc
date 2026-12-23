// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// A peer that goes away must cost the daemon one connection, never the
// process.
//
// These tests run the real factory_worker binary as a child process, because
// what they pin is process-level: with SIGPIPE at its default disposition, a
// write to a socket or pipe whose other end has closed terminates the whole
// process.  An in-process Worker would share the test's own signal
// dispositions and prove nothing about the binary.
//
// The child is started with SIGPIPE explicitly reset to the default, whatever
// the test runner did to it, so the binary's own start-up is what decides the
// outcome.  The ordering "the client is gone before the reply is written" is
// forced rather than raced: the worker is stopped (SIGSTOP), the client
// connects, sends its request and closes, and only then is the worker
// resumed -- the same shape as a health check that gave up on a daemon that
// was briefly stalled.

#ifndef _WIN32

#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "gtest/gtest.h"
#include "src/proto/worker_ipc.h"
#include "src/worker/serve_stats.h"
#include "src/worker/shared_config.h"
#include "test/test_util/tcp_client.h"
#include "test/test_util/worker_process.h"

namespace pagespeed {
namespace {

using std::chrono::milliseconds;
using std::chrono::steady_clock;
using test::ConnectUnix;
using test::DescribeWaitStatus;
using test::kHttpHealthRequest;
using test::PickFreeTcpPort;
using test::UnixRoundTrip;

class WorkerClientDisconnectTest : public test::WorkerProcessTest {};

// The reported case: a health check connects while the worker is stalled,
// gives up and closes; the worker then writes its status line to nobody.
TEST_F(WorkerClientDisconnectTest, HealthClientGoneBeforeReply) {
  StartWorker({});
  if (HasFatalFailure()) return;

  Stall();
  if (HasFatalFailure()) return;
  int fd = ConnectUnix(health_path_);
  ASSERT_GE(fd, 0);
  ::close(fd);
  Resume();
  if (HasFatalFailure()) return;

  ExpectStillServing();
  if (HasFatalFailure()) return;
}

TEST_F(WorkerClientDisconnectTest, ManagementSocketClientGoneBeforeReply) {
  StartWorker({});
  if (HasFatalFailure()) return;

  Stall();
  if (HasFatalFailure()) return;
  int fd = ConnectUnix(mgmt_path_);
  ASSERT_GE(fd, 0);
  const std::string command = "STATS\n";
  ASSERT_EQ(test::SocketWrite(fd, command.data(), command.size()),
            static_cast<ssize_t>(command.size()));
  ::close(fd);
  Resume();
  if (HasFatalFailure()) return;

  // The same listener keeps answering the next client.
  std::string stats = UnixRoundTrip(mgmt_path_, "STATS\n");
  EXPECT_NE(stats.find("\"status\":\"ok\""), std::string::npos) << stats;
  ExpectStillServing();
  if (HasFatalFailure()) return;
}

TEST_F(WorkerClientDisconnectTest, ApiSocketClientGoneBeforeReply) {
  const std::string api_path = dir_.path() + "/api.sock";
  StartWorker({"--api-socket", api_path});
  if (HasFatalFailure()) return;

  Stall();
  if (HasFatalFailure()) return;
  int fd = ConnectUnix(api_path);
  ASSERT_GE(fd, 0);
  ASSERT_EQ(
      test::SocketWrite(fd, kHttpHealthRequest, sizeof(kHttpHealthRequest) - 1),
      static_cast<ssize_t>(sizeof(kHttpHealthRequest) - 1));
  ::close(fd);
  Resume();
  if (HasFatalFailure()) return;

  std::string reply = UnixRoundTrip(api_path, kHttpHealthRequest);
  EXPECT_NE(reply.find("200"), std::string::npos) << reply;
  ExpectStillServing();
  if (HasFatalFailure()) return;
}

// Over TCP a short reply to a closed peer is absorbed by the kernel; it takes
// a reply larger than the socket buffer, so that the worker is still writing
// when the peer's reset arrives.  A console asset of several megabytes is
// such a reply, and needs no credential.
TEST_F(WorkerClientDisconnectTest, ApiTcpClientGoneDuringLargeReply) {
  const std::string console_dir = dir_.path() + "/console";
  std::filesystem::create_directories(console_dir);
  {
    std::ofstream index(console_dir + "/index.html");
    index << "<!doctype html><title>console</title>";
    std::ofstream big(console_dir + "/big.js", std::ios::binary);
    const std::string block(1 << 20, 'x');
    for (int i = 0; i < 16; ++i) big << block;
  }
  const int port = PickFreeTcpPort();
  ASSERT_GT(port, 0);
  StartWorker({"--api-port", std::to_string(port), "--api-no-auth",
               "--console-dir", console_dir});
  if (HasFatalFailure()) return;

  // The asset really is served in full to a client that stays.
  const std::string asset_request =
      "GET /console/big.js HTTP/1.1\r\nHost: localhost\r\n"
      "Connection: close\r\n\r\n";
  ASSERT_GT(test::SendRequest(port, asset_request).size(), size_t{16} << 20);

  Stall();
  if (HasFatalFailure()) return;
  int sock = test::ConnectTcp(port);
  ASSERT_GE(sock, 0);
  ASSERT_EQ(test::SocketWrite(sock, asset_request.data(), asset_request.size()),
            static_cast<ssize_t>(asset_request.size()));
  test::CloseSocket(sock);
  Resume();
  if (HasFatalFailure()) return;

  std::string reply = test::SendRequest(port, kHttpHealthRequest);
  EXPECT_NE(reply.find("200"), std::string::npos) << reply;
  ExpectStillServing();
  if (HasFatalFailure()) return;
}

// stdout and stderr are commonly a pipe to a log collector.  When the
// collector goes away, the next log line is a write to a pipe with no reader:
// that must not end the daemon, at run time or while it shuts down.
TEST_F(WorkerClientDisconnectTest, LogReaderGoneDoesNotEndTheWorker) {
  StartWorker({}, /*output_to_pipe=*/true);
  if (HasFatalFailure()) return;
  ::close(log_read_fd_);
  log_read_fd_ = -1;

  // Make the worker log: an accepted notification is announced at the
  // default log level.
  CacheNotification notification;
  notification.url = "http://example.com/page.html";
  notification.hostname = "example.com";
  notification.scheme = "http";
  notification.content_type = ContentType::kHtml;
  notification.capability_mask = 0;
  const std::vector<char> frame = notification.Serialize();
  ASSERT_FALSE(frame.empty());
  int fd = ConnectUnix(socket_path_);
  ASSERT_GE(fd, 0);
  ASSERT_EQ(test::SocketWrite(fd, frame.data(), frame.size()),
            static_cast<ssize_t>(frame.size()));
  ::close(fd);

  ExpectStillServing();
  if (HasFatalFailure()) return;

  // Shutdown logs as well; it must still be an orderly exit, not a death by
  // signal.
  const int status = TerminateAndWait();
  ASSERT_NE(status, -1) << "worker did not exit after SIGTERM";
  EXPECT_TRUE(WIFEXITED(status)) << DescribeWaitStatus(status);
}

// The viewport width flags take 0 (no resize for that viewport class) or
// 160-10000, the same range the config file and PATCH /v1/config accept.
// These live here because this is the suite that runs the real binary, so
// what is checked is main()'s own command-line parsing.  `--version` ends
// the parse; it comes last so that the width flags before it are checked.
TEST_F(WorkerClientDisconnectTest, ViewportWidthFlagsAcceptZero) {
  int status = RunToExit({"--mobile-width", "0", "--tablet-width", "0",
                          "--desktop-width", "0", "--version"});
  ASSERT_NE(status, -1) << "the worker did not exit";
  EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0)
      << DescribeWaitStatus(status);

  for (const char* flag :
       {"--mobile-width", "--tablet-width", "--desktop-width"}) {
    for (const char* value : {"159", "10001"}) {
      status = RunToExit({flag, value, "--version"});
      ASSERT_NE(status, -1) << "the worker did not exit";
      EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 1)
          << flag << " " << value << ": " << DescribeWaitStatus(status);
    }
    status = RunToExit({flag, "160", "--version"});
    ASSERT_NE(status, -1) << "the worker did not exit";
    EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0)
        << flag << " 160: " << DescribeWaitStatus(status);
  }
}

// A width of 0 given on the command line is the width the running worker
// uses: GET /v1/config reports the live configuration, the same one the
// image transcoder reads its viewport widths from.  That 0 then means no
// resize is pinned by WorkerTest.ImageViewportWidthZeroKeepsOriginalSize.
TEST_F(WorkerClientDisconnectTest, ViewportWidthZeroReachesLiveConfig) {
  const std::string api_path = dir_.path() + "/api.sock";
  StartWorker({"--mobile-width", "0", "--tablet-width", "0", "--desktop-width",
               "0", "--api-socket", api_path});
  if (HasFatalFailure()) return;

  const std::string reply =
      UnixRoundTrip(api_path,
                    "GET /v1/config HTTP/1.1\r\nHost: localhost\r\n"
                    "Connection: close\r\n\r\n");
  ASSERT_NE(reply.find(" 200 "), std::string::npos) << reply;
  for (const char* key : {"mobile_width", "tablet_width", "desktop_width"}) {
    const std::string field = std::string("\"") + key + "\":";
    const size_t at = reply.find(field);
    ASSERT_NE(at, std::string::npos) << key << " missing: " << reply;
    const size_t value = at + field.size();
    EXPECT_EQ(reply.substr(value, 1), "0") << key << ": " << reply;
    EXPECT_TRUE(value + 1 < reply.size() &&
                (reply[value + 1] == ',' || reply[value + 1] == '}'))
        << key << ": " << reply;
  }
}

// --reset-serve-counters resets the counters a running worker and web server
// have mapped, starts no worker of its own, and fails where there is no file.
TEST_F(WorkerClientDisconnectTest, ResetServeCountersUnderALiveWorker) {
  const std::string api_path = dir_.path() + "/api.sock";
  StartWorker({"--api-socket", api_path});
  if (HasFatalFailure()) return;
  const std::string stats_path = dir_.path() + "/cache/.pagespeed-serve-stats";
  ServeStats* front = OpenServeStats(stats_path);
  ASSERT_NE(front, nullptr) << stats_path;
  RecordServeHit(front, ContentType::kCss, 1000, 200, 0, "www.example.com");
  const uint64_t since = ReadCountersSinceMs(front);
  EXPECT_NE(since, 0u);
  std::this_thread::sleep_for(milliseconds(20));

  int status = RunToExitBesideWorker(
      {"--reset-serve-counters", "--cache-dir", dir_.path() + "/cache"});
  EXPECT_TRUE(status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0)
      << DescribeWaitStatus(status);
  EXPECT_EQ(front->css_optimized_hits, 0u);
  const uint64_t reset_at = ReadCountersSinceMs(front);
  EXPECT_GT(reset_at, since);

  // The running worker reports the new period, and counting goes on.
  RecordServeHit(front, ContentType::kCss, 1000, 200, 0, "www.example.com");
  EXPECT_EQ(front->css_optimized_hits, 1u);
  CloseServeStats(front);
  const std::string reply =
      UnixRoundTrip(api_path,
                    "GET /v1/stats HTTP/1.1\r\nHost: localhost\r\n"
                    "Connection: close\r\n\r\n");
  EXPECT_NE(reply.find("\"counters_since_ms\":" + std::to_string(reset_at)),
            std::string::npos)
      << reply;

  status = RunToExitBesideWorker(
      {"--reset-serve-counters", "--cache-dir", dir_.path() + "/no-such"});
  EXPECT_TRUE(status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 1)
      << DescribeWaitStatus(status);
  EXPECT_FALSE(std::filesystem::exists(dir_.path() + "/no-such"));
  ExpectStillServing();
}

// Beside the directory of an earlier generation, a start carries the saved
// settings over; the one-shot leaves that to the start.
TEST_F(WorkerClientDisconnectTest, ResetServeCountersCarriesNoSettingsOver) {
  const std::string old_dir =
      dir_.path() + "/v" + std::to_string(kCacheDirGeneration - 1);
  const std::string own_dir =
      dir_.path() + "/v" + std::to_string(kCacheDirGeneration);
  std::filesystem::create_directory(old_dir);
  std::filesystem::create_directory(own_dir);
  std::ofstream(old_dir + "/pagespeed.json") << "{}";
  ServeStats* stats = CreateServeStats(own_dir + "/.pagespeed-serve-stats");
  ASSERT_NE(stats, nullptr);
  RecordServeHit(stats, ContentType::kCss, 1000, 200, 0, "www.example.com");

  const int status =
      RunToExit({"--reset-serve-counters", "--cache-dir", own_dir});
  EXPECT_TRUE(status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0)
      << DescribeWaitStatus(status);
  EXPECT_EQ(stats->css_optimized_hits, 0u);
  CloseServeStats(stats);
  EXPECT_FALSE(std::filesystem::exists(own_dir + "/pagespeed.json"));
}

}  // namespace
}  // namespace pagespeed

#else  // _WIN32

#include "gtest/gtest.h"

// Windows has no SIGPIPE: a write to a closed pipe or socket there is an
// ordinary error return.
TEST(WorkerClientDisconnectTest, NotApplicableOnWindows) { SUCCEED(); }

#endif  // _WIN32
