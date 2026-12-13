// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "lib/cache/route_index.h"

#include <algorithm>
#include <cstdint>

#include "lib/classify/alternate_id.h"

namespace pagespeed {

std::optional<std::vector<std::string>> DecodeRouteIndex(
    std::string_view payload) {
  if (payload.size() < 2 ||
      static_cast<uint8_t>(payload[0]) != kRouteIndexFormatVersion) {
    return std::nullopt;
  }
  const size_t count = static_cast<uint8_t>(payload[1]);
  if (count > kMaxRouteIndexKeys) return std::nullopt;
  std::vector<std::string> keys;
  size_t pos = 2;
  for (size_t i = 0; i < count; ++i) {
    if (pos + 2 > payload.size()) return std::nullopt;
    const size_t len =
        (static_cast<size_t>(static_cast<uint8_t>(payload[pos])) << 8) |
        static_cast<uint8_t>(payload[pos + 1]);
    pos += 2;
    if (len == 0 || len > kMaxRouteIndexKeyBytes ||
        pos + len > payload.size()) {
      return std::nullopt;
    }
    keys.emplace_back(payload.substr(pos, len));
    pos += len;
  }
  if (pos != payload.size()) return std::nullopt;
  return keys;
}

std::optional<std::string> EncodeRouteIndex(
    const std::vector<std::string>& keys) {
  if (keys.size() > kMaxRouteIndexKeys) return std::nullopt;
  std::string out;
  out.push_back(static_cast<char>(kRouteIndexFormatVersion));
  out.push_back(static_cast<char>(keys.size()));
  for (const std::string& key : keys) {
    if (key.empty() || key.size() > kMaxRouteIndexKeyBytes) return std::nullopt;
    out.push_back(static_cast<char>((key.size() >> 8) & 0xFF));
    out.push_back(static_cast<char>(key.size() & 0xFF));
    out.append(key);
  }
  return out;
}

RouteIndexAdd AddToRouteIndex(std::optional<std::string_view> payload,
                              std::string_view key, std::string* updated) {
  std::vector<std::string> keys;
  if (payload.has_value()) {
    std::optional<std::vector<std::string>> decoded =
        DecodeRouteIndex(*payload);
    if (decoded.has_value()) keys = std::move(*decoded);
  }
  if (std::find(keys.begin(), keys.end(), key) != keys.end()) {
    return RouteIndexAdd::kListed;
  }
  keys.emplace_back(key);
  std::optional<std::string> encoded = EncodeRouteIndex(keys);
  if (!encoded.has_value()) return RouteIndexAdd::kFull;
  *updated = std::move(*encoded);
  return RouteIndexAdd::kAdded;
}

}  // namespace pagespeed
