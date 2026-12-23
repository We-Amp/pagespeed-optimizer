// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for the reason and the advice in the nginx module's "failed to open
// cache" line (src/nginx/cache_open_failure.h), with the errors a real cache
// returns.  The line itself is covered by t/400-error-handling.t.

#include "src/nginx/cache_open_failure.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>

#include "gtest/gtest.h"
#include "lib/base/last_problem_handler.h"
#include "lib/cache/cache.h"
#include "test/test_util/temp_dir.h"

namespace pagespeed {
namespace {

constexpr uint64_t kSize = uint64_t{64} * 1024 * 1024;

TEST(CacheOpenFailureTest, EveryReasonHasItsOwnTextAndAdvice) {
  std::set<std::string> reasons;
  for (const cyclone::CacheError error :
       {cyclone::CacheError::Timeout, cyclone::CacheError::Corrupted,
        cyclone::CacheError::IncompatibleVersion, cyclone::CacheError::IoError,
        cyclone::CacheError::InvalidConfiguration,
        cyclone::CacheError::InternalError}) {
    const CacheOpenFailure failure = DescribeCacheOpenFailure(error, "");
    EXPECT_NE(std::string(failure.advice), "");
    EXPECT_NE(failure.reason.find(make_error_code(error).message()),
              std::string::npos);
    EXPECT_TRUE(reasons.insert(failure.reason).second) << failure.reason;
    EXPECT_EQ(failure.expected(), error == cyclone::CacheError::Timeout);
  }
}

// The grouping is that of the result codes ps_cache_attach documents.
TEST(CacheOpenFailureTest, ReasonOfEachError) {
  using cyclone::CacheError;
  const std::map<CacheError, CacheOpenProblem> known = {
      {CacheError::Busy, CacheOpenProblem::kBusy},
      {CacheError::Timeout, CacheOpenProblem::kBusy},
      {CacheError::Corrupted, CacheOpenProblem::kDamaged},
      {CacheError::ChainCorrupted, CacheOpenProblem::kDamaged},
      {CacheError::IncompatibleVersion, CacheOpenProblem::kOtherVersion},
      {CacheError::IoError, CacheOpenProblem::kAccess},
      {CacheError::VolumeFileRefused, CacheOpenProblem::kAccess},
      {CacheError::InvalidKey, CacheOpenProblem::kOtherSettings},
      {CacheError::InvalidArgument, CacheOpenProblem::kOtherSettings},
      {CacheError::InvalidConfiguration, CacheOpenProblem::kOtherSettings},
  };
  for (int code = 1; code <= static_cast<int>(CacheError::ObjectTooLarge);
       ++code) {
    const auto error = static_cast<CacheError>(code);
    const auto it = known.find(error);
    EXPECT_EQ(DescribeCacheOpenFailure(error, "").problem,
              it == known.end() ? CacheOpenProblem::kOther : it->second)
        << code;
  }
}

class CacheOpenFailureVolumeTest : public ::testing::Test {
 protected:
  void SetUp() override {
    config_.volume_path = dir_.path() + "/cache.vol";
    config_.volume_size = kSize;
    auto created = PageSpeedCache::Create(config_);
    ASSERT_TRUE(created.has_value());
    file_ = (*created)->VolumeFilePath();
    config_.attach_only = true;
  }

  CacheOpenFailure Attach() {
    LastProblemHandler handler;
    config_.handler = &handler;
    auto result = PageSpeedCache::Create(config_);
    config_.handler = nullptr;
    if (result.has_value()) {
      ADD_FAILURE() << "the attach succeeded";
      return {};
    }
    return DescribeCacheOpenFailure(result.error(), handler.last());
  }

  test::TempDir dir_;
  PageSpeedCacheConfig config_;
  std::string file_;
};

TEST_F(CacheOpenFailureVolumeTest, DamagedFile) {
  std::ofstream(file_, std::ios::trunc) << "damaged volume!!";
  const CacheOpenFailure failure = Attach();
  EXPECT_EQ(failure.problem, CacheOpenProblem::kDamaged) << failure.reason;
}

#ifndef _WIN32
TEST_F(CacheOpenFailureVolumeTest, FileOtherUsersCanAccess) {
  std::filesystem::permissions(file_, std::filesystem::perms(0664));
  const CacheOpenFailure failure = Attach();
  EXPECT_EQ(failure.problem, CacheOpenProblem::kAccess) << failure.reason;
  EXPECT_NE(failure.reason.find("0664"), std::string::npos)
      << "the detail is missing: " << failure.reason;
}
#endif

}  // namespace
}  // namespace pagespeed
