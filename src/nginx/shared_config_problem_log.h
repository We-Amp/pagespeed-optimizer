// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_SHARED_CONFIG_PROBLEM_LOG_H_
#define PAGESPEED_SRC_NGINX_SHARED_CONFIG_PROBLEM_LOG_H_

// What the nginx module says about a pagespeed-shared.conf it cannot use.
// The module reads the file again every second until it can, so each reason is
// said once per run of failures.  Pure C++ (no nginx headers), as
// cache_volume_wait.h.

#include <bitset>
#include <cstddef>

#include "src/worker/shared_config.h"

namespace pagespeed {

// The reason as it reads in "cannot use the shared config at <path>: ...".
inline const char* DescribeSharedConfigProblem(SharedConfigProblem problem) {
  switch (problem) {
    case SharedConfigProblem::kNone:
      return "no problem";
    case SharedConfigProblem::kMissing:
      return "the file is not there";
    case SharedConfigProblem::kUnreadable:
      return "it cannot be read";
    case SharedConfigProblem::kTooLarge:
      return "it is too large to be one";
    case SharedConfigProblem::kIncomplete:
      return "it is incomplete or damaged";
    case SharedConfigProblem::kNewerFormat:
      return "it was written by an optimizer with a newer format; update this "
             "module and the optimizer to the same release";
  }
  return "unknown";
}

class SharedConfigProblemLog {
 public:
  // Records a failed read.  True when its reason has not been logged since the
  // last good read.
  bool Note(SharedConfigProblem problem) {
    const auto bit = static_cast<size_t>(problem);
    const bool first = !logged_.test(bit);
    logged_.set(bit);
    return first;
  }

  // Records a good read, or the start of a process or configuration.
  void Reset() { logged_.reset(); }

 private:
  std::bitset<8> logged_;
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_SHARED_CONFIG_PROBLEM_LOG_H_
