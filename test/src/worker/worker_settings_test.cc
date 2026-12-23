// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// How the worker reads its command line, with the real binary.
//
// The size of the cache is one agreement between three programs: the worker
// opens a volume of that size, publishes the size in pagespeed-shared.conf,
// and the web server attaches to the volume by the published number.  So a
// size written with a unit is followed here from the command line to an
// attached cache.

#ifndef _WIN32

#include <sys/wait.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "lib/cache/cache.h"
#include "lib/pagespeed/pagespeed.h"
#include "src/nginx/cache_generation_check.h"
#include "src/worker/shared_config.h"
#include "test/test_util/worker_process.h"

namespace pagespeed {
namespace {

constexpr uint64_t kGiB = uint64_t{1} << 30;

class WorkerSettingsTest : public test::WorkerProcessTest {
 protected:
  std::string CachePath() const { return dir_.path() + "/cache/cache"; }

  SharedConfig Published() const {
    return ReadSharedConfigFile(dir_.path() + "/cache/pagespeed-shared.conf");
  }

  // Attaches as a web server with libpagespeed does.
  ps_error_t AttachThroughLibrary(uint64_t size) const {
    const std::string path = CachePath();
    ps_cache_config_t config;
    ps_cache_config_init(&config);
    config.volume_path = path.c_str();
    config.volume_size = size;
    ps_cache_t* cache = nullptr;
    const ps_error_t error = ps_cache_attach(&config, 0, &cache);
    ps_cache_close(cache);
    return error;
  }

  // Runs the option parser only.
  bool Accepts(const std::string& flag, const std::string& value) {
    const int status = RunToExit({flag, value, "--version"});
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
  }
};

TEST_F(WorkerSettingsTest, ACacheSizeWithAUnitReachesTheWebServerAsBytes) {
  StartWorker({"--cache-size", "2G"});
  if (HasFatalFailure()) return;

  const SharedConfig shared = Published();
  EXPECT_EQ(shared.volume_size, 2 * kGiB);

  // What a module on libpagespeed does.
  EXPECT_EQ(ps_read_shared_config_volume_size(CachePath().c_str()), 2 * kGiB);
  EXPECT_EQ(AttachThroughLibrary(2 * kGiB), PS_OK) << ps_last_error_message();
  EXPECT_EQ(AttachThroughLibrary(kGiB), PS_ERR_NOT_FOUND)
      << "the volume has another size than the published one";

  // What the optimizer's nginx module does (MakeNginxCacheConfig).
  PageSpeedCacheConfig config;
  config.volume_path = CachePath();
  config.volume_size =
      VolumeSizeToAttach(shared.cache_dir_generation, shared.volume_size,
                         ModuleCacheDirGeneration());
  config.attach_only = true;
  EXPECT_EQ(config.volume_size, 2 * kGiB);
  EXPECT_TRUE(PageSpeedCache::Create(config).has_value());
}

// The worker started with this value before, without a cache.
TEST_F(WorkerSettingsTest, ACacheSizeThatCannotWorkIsReplacedAndPublished) {
  StartWorker({"--cache-size", "2T"});  // after the fixture's 67108864
  if (HasFatalFailure()) return;

  EXPECT_EQ(Published().volume_size, 67108864U);
  EXPECT_EQ(AttachThroughLibrary(67108864), PS_OK) << ps_last_error_message();
  EXPECT_NE(Output().find("Warning: --cache-size (CACHE_SIZE) \"2T\""),
            std::string::npos);
  EXPECT_NE(Output().find("using 67108864 bytes"), std::string::npos);
}

TEST_F(WorkerSettingsTest, EverySettingWithANumberIsNamedInItsError) {
  for (const char* flag : {
           "--api-port",
           "--cache-size",
           "--ram-cache-size",
           "--read-lease-duration",
           "--lease-wrap-ceiling",
           "--num-threads",
           "--max-connections",
           "--max-buffer-size",
           "--connection-timeout",
           "--shutdown-timeout",
           "--async-css-min-coverage",
           "--async-css-min-deferred-bytes",
           "--target-ssimulacra2",
           "--ssimulacra2-tolerance",
           "--savedata-score-reduction",
           "--gzip-level",
           "--brotli-level",
           "--mobile-width",
           "--tablet-width",
           "--desktop-width",
           "--jpeg-quality",
           "--webp-quality",
           "--avif-quality",
           "--savedata-jpeg-quality",
           "--savedata-webp-quality",
           "--savedata-avif-quality",
           "--max-url-length",
           "--max-html-size",
           "--max-css-size",
           "--max-js-size",
           "--max-image-size",
           "--chrome-recycle-interval",
           "--chrome-page-timeout",
           "--chrome-max-memory",
           "--chrome-startup-timeout",
           "--browser-queue-size",
           "--browser-profile-ttl",
           "--agent-optimize-llms-summary-fetch-cap",
           "--agent-optimize-cache-ttl",
           "--svg-candidacy-threshold",
           "--svg-max-pixels",
           "--svg-max-paths",
           "--svg-fidelity-threshold",
           "--svg-timeout-ms",
           "--svg-preset",
           "--svg-color-precision",
           "--svg-filter-speckle",
           "--svg-max-svg-bytes",
       }) {
    std::filesystem::remove(log_path_);
    EXPECT_FALSE(Accepts(flag, "none")) << flag;
    const std::string output = Output();
    EXPECT_EQ(output.find(std::string("Error: ") + flag), 0U)
        << flag << " printed: " << output;
    EXPECT_NE(output.find("\"none\""), std::string::npos)
        << flag << " printed: " << output;
  }
}

// Values that started the worker before still do.
TEST_F(WorkerSettingsTest, ValuesThatAreNotQuiteRightStillStart) {
  struct Case {
    const char* flag;
    const char* value;
    const char* warning;
  };
  for (const Case& c : {
           Case{"--cache-size", "2", "using 1073741824 bytes"},
           Case{"--ram-cache-size", "64", "using 64 bytes"},
           Case{"--max-html-size", "5T", "using 5 bytes"},
           Case{"--max-html-size", "-1", "using no limit"},
           Case{"--connection-timeout", "30s", "using 30"},
           Case{"--svg-max-svg-bytes", "1", "using 1024 bytes"},
           Case{"--svg-preset", "9", "using 2"},
       }) {
    std::filesystem::remove(log_path_);
    EXPECT_TRUE(Accepts(c.flag, c.value)) << c.flag << " " << c.value;
    const std::string output = Output();
    EXPECT_EQ(output.find(std::string("Warning: ") + c.flag), 0U) << output;
    EXPECT_NE(output.find(c.warning), std::string::npos) << output;
  }
}

}  // namespace
}  // namespace pagespeed

#else  // _WIN32

#include "gtest/gtest.h"

// The fixture that runs the binary is POSIX only; setting_value_test covers
// the reading itself on every platform.
TEST(WorkerSettingsTest, NotApplicableOnWindows) { SUCCEED(); }

#endif  // _WIN32
