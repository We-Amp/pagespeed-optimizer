// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/nginx/cache_open_failure.h"

#include <string>
#include <string_view>

namespace pagespeed {

CacheOpenFailure DescribeCacheOpenFailure(cyclone::CacheError error,
                                          std::string_view detail) {
  CacheOpenFailure failure;
  switch (error) {
    case cyclone::CacheError::Busy:
    case cyclone::CacheError::Timeout:
      failure = {.problem = CacheOpenProblem::kBusy,
                 .reason = "another process is opening it",
                 .advice =
                     "This is normal while the optimizer starts. If it "
                     "lasts, look in the optimizer's log"};
      break;
    case cyclone::CacheError::Corrupted:
    case cyclone::CacheError::ChainCorrupted:
      failure = {.problem = CacheOpenProblem::kDamaged,
                 .reason = "the cache file is damaged",
                 .advice =
                     "Restart the optimizer: it owns the file and "
                     "repairs it when it starts"};
      break;
    case cyclone::CacheError::IncompatibleVersion:
      failure = {.problem = CacheOpenProblem::kOtherVersion,
                 .reason = "the cache file has another cache format",
                 .advice =
                     "Install the same release of the optimizer and of "
                     "this module, and restart both"};
      break;
    case cyclone::CacheError::IoError:
    case cyclone::CacheError::VolumeFileRefused:
      failure = {.problem = CacheOpenProblem::kAccess,
                 .reason = "the cache file cannot be used",
                 .advice =
                     "Check that the web-server user is in the cache "
                     "directory's group, and that the cache file is a "
                     "plain file that other users cannot access. The "
                     "optimizer sets its permissions when it starts"};
      break;
    case cyclone::CacheError::InvalidKey:
    case cyclone::CacheError::InvalidArgument:
    case cyclone::CacheError::InvalidConfiguration:
      failure = {.problem = CacheOpenProblem::kOtherSettings,
                 .reason =
                     "the cache file was created with settings this "
                     "module does not use",
                 .advice =
                     "Install the same release of the optimizer and of "
                     "this module, and restart both"};
      break;
    default:
      failure = {.problem = CacheOpenProblem::kOther,
                 .reason = "unexpected error",
                 .advice = "Look in the optimizer's log"};
      break;
  }
  failure.reason += ": ";
  failure.reason += make_error_code(error).message();
  if (!detail.empty()) {
    failure.reason += "; ";
    failure.reason += detail;
  }
  return failure;
}

}  // namespace pagespeed
