// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for the route index payload (lib/cache/route_index.h).

#include "lib/cache/route_index.h"

#include <optional>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "lib/classify/alternate_id.h"

namespace pagespeed {
namespace {

TEST(RouteIndexTest, RoundTrips) {
  const std::vector<std::string> keys = {"/a? ps-rewritten=/x",
                                         "/a? ps-rewritten=/y"};
  std::optional<std::string> payload = EncodeRouteIndex(keys);
  ASSERT_TRUE(payload.has_value());
  EXPECT_EQ(static_cast<uint8_t>((*payload)[0]), kRouteIndexFormatVersion);
  EXPECT_EQ(keys, DecodeRouteIndex(*payload));
  EXPECT_EQ(std::vector<std::string>{},
            DecodeRouteIndex(*EncodeRouteIndex({})));
}

TEST(RouteIndexTest, RefusesWhatDoesNotFit) {
  EXPECT_FALSE(EncodeRouteIndex({"a", "b", "c", "d", "e"}).has_value());
  EXPECT_FALSE(EncodeRouteIndex({""}).has_value());
  EXPECT_FALSE(EncodeRouteIndex({std::string(kMaxRouteIndexKeyBytes + 1, 'x')})
                   .has_value());
  EXPECT_TRUE(
      EncodeRouteIndex({std::string(kMaxRouteIndexKeyBytes, 'x')}).has_value());
}

TEST(RouteIndexTest, RejectsMalformedPayloads) {
  std::string good = *EncodeRouteIndex({"/k"});
  EXPECT_FALSE(DecodeRouteIndex("").has_value());
  EXPECT_FALSE(DecodeRouteIndex(std::string(1, '\x01')).has_value());
  std::string wrong_version = good;
  wrong_version[0] = static_cast<char>(kRouteIndexFormatVersion + 1);
  EXPECT_FALSE(DecodeRouteIndex(wrong_version).has_value());
  EXPECT_FALSE(DecodeRouteIndex(good.substr(0, good.size() - 1)).has_value());
  EXPECT_FALSE(DecodeRouteIndex(good + "x").has_value());
  std::string too_many = good;
  too_many[1] = static_cast<char>(kMaxRouteIndexKeys + 1);
  EXPECT_FALSE(DecodeRouteIndex(too_many).has_value());
}

TEST(RouteIndexTest, AddsUpToTheCap) {
  std::string payload;
  std::string updated;
  EXPECT_EQ(RouteIndexAdd::kAdded,
            AddToRouteIndex(std::nullopt, "/k1", &updated));
  payload = updated;
  EXPECT_EQ(RouteIndexAdd::kListed, AddToRouteIndex(payload, "/k1", &updated));
  for (const char* k : {"/k2", "/k3", "/k4"}) {
    ASSERT_EQ(RouteIndexAdd::kAdded, AddToRouteIndex(payload, k, &updated))
        << k;
    payload = updated;
  }
  EXPECT_EQ(RouteIndexAdd::kFull, AddToRouteIndex(payload, "/k5", &updated));
  EXPECT_EQ(RouteIndexAdd::kListed, AddToRouteIndex(payload, "/k3", &updated));
  // An unreadable payload counts as empty.
  EXPECT_EQ(RouteIndexAdd::kAdded,
            AddToRouteIndex(std::string_view("\xFF"), "/k", &updated));
  EXPECT_EQ(std::vector<std::string>{"/k"}, DecodeRouteIndex(updated));
}

}  // namespace
}  // namespace pagespeed
