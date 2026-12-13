// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_LIB_CACHE_ROUTE_INDEX_H_
#define PAGESPEED_LIB_CACHE_ROUTE_INDEX_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pagespeed {

// The route index: the payload of the kRouteIndex sentinel a front end keeps
// under the plain key of a URL whose rewritten requests it stores under
// other keys (a key with the rewritten-target parameter, see
// kRewrittenKeyParam in lib/classify/url_normalizer.h).  It lists those keys,
// so purging, inspecting or reprocessing the URL reaches them too.
//
// The front end adds a key BEFORE it stores an entry under it, and stores
// nothing when the index is full, so every entry is listed unless an update
// was lost to a concurrent writer; a lost update costs purge completeness
// only, never isolation (each key still names one client URL and target).
//
// Payload (kVersionedPayload): [1 byte: kRouteIndexFormatVersion]
// [1 byte: count] then per key [2 bytes: length, big-endian][key bytes].

inline constexpr size_t kMaxRouteIndexKeys = 4;
inline constexpr size_t kMaxRouteIndexKeyBytes = 4096;

// The keys in `payload`, or nothing for a payload this build cannot read (a
// reader that cannot read the index purges the plain key only).
std::optional<std::vector<std::string>> DecodeRouteIndex(
    std::string_view payload);

// The payload for `keys` (at most kMaxRouteIndexKeys, each at most
// kMaxRouteIndexKeyBytes long and not empty), or nothing when they do not fit.
std::optional<std::string> EncodeRouteIndex(
    const std::vector<std::string>& keys);

enum class RouteIndexAdd : uint8_t {
  kListed,  // `key` was already listed: nothing to write.
  kAdded,   // `*updated` holds the payload with `key` added.
  kFull,    // No room (or `key` cannot be listed): store nothing under it.
};

// Adds `key` to the index in `payload` (nothing or unreadable: an empty
// index).
RouteIndexAdd AddToRouteIndex(std::optional<std::string_view> payload,
                              std::string_view key, std::string* updated);

}  // namespace pagespeed

#endif  // PAGESPEED_LIB_CACHE_ROUTE_INDEX_H_
