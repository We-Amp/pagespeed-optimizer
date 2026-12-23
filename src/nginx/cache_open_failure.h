// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_CACHE_OPEN_FAILURE_H_
#define PAGESPEED_SRC_NGINX_CACHE_OPEN_FAILURE_H_

// What the nginx module logs when it cannot open the cache volume: the reason
// and what to do about it.  The reasons are the result codes that
// ps_cache_attach documents (lib/pagespeed/pagespeed.h).
//
// Pure C++ (no nginx headers), so it is testable without an nginx build.

#include <cstdint>
#include <string>
#include <string_view>

#include "cyclone/error.hpp"

namespace pagespeed {

enum class CacheOpenProblem : std::uint8_t {
  kOther,
  kBusy,           // another process is opening it
  kDamaged,        // not a usable volume
  kOtherVersion,   // written in another cache format
  kAccess,         // permissions, not a plain file, or an I/O error
  kOtherSettings,  // created with settings this module does not use
};

struct CacheOpenFailure {
  CacheOpenProblem problem = CacheOpenProblem::kOther;
  std::string reason;
  const char* advice = "";

  // Normal for a moment while the optimizer starts.
  bool expected() const { return problem == CacheOpenProblem::kBusy; }
};

// `detail` is what the cache reported besides the code; it may be empty.
CacheOpenFailure DescribeCacheOpenFailure(cyclone::CacheError error,
                                          std::string_view detail);

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_CACHE_OPEN_FAILURE_H_
