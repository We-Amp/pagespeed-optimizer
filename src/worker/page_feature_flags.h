// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef SRC_WORKER_PAGE_FEATURE_FLAGS_H_
#define SRC_WORKER_PAGE_FEATURE_FLAGS_H_

#include <string_view>

namespace pagespeed {

// The flags of the page features that are off by default because they can
// change how a page renders or runs. The last flag on the command line wins,
// so a container argument overrides the environment.
//
// Returns true when `arg` is one of them.
inline bool ParsePageFeatureFlag(std::string_view arg, bool* image_dimensions,
                                 bool* script_deferral) {
  if (arg == "--enable-image-dimensions") {
    *image_dimensions = true;
  } else if (arg == "--no-image-dimensions") {
    *image_dimensions = false;
  } else if (arg == "--enable-script-deferral") {
    *script_deferral = true;
  } else if (arg == "--no-script-deferral") {
    *script_deferral = false;
  } else {
    return false;
  }
  return true;
}

}  // namespace pagespeed

#endif  // SRC_WORKER_PAGE_FEATURE_FLAGS_H_
