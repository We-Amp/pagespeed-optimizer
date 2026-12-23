// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/page_feature_flags.h"

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

TEST(PageFeatureFlagsTest, EachFlagSetsItsOwnFeature) {
  bool dimensions = false;
  bool deferral = false;
  EXPECT_TRUE(ParsePageFeatureFlag("--enable-image-dimensions", &dimensions,
                                   &deferral));
  EXPECT_TRUE(dimensions);
  EXPECT_FALSE(deferral);
  EXPECT_TRUE(
      ParsePageFeatureFlag("--enable-script-deferral", &dimensions, &deferral));
  EXPECT_TRUE(deferral);

  // The last flag wins.
  EXPECT_TRUE(
      ParsePageFeatureFlag("--no-image-dimensions", &dimensions, &deferral));
  EXPECT_FALSE(dimensions);
  EXPECT_TRUE(deferral);
  EXPECT_TRUE(
      ParsePageFeatureFlag("--no-script-deferral", &dimensions, &deferral));
  EXPECT_FALSE(deferral);
}

TEST(PageFeatureFlagsTest, OtherArgumentsAreNotTaken) {
  bool dimensions = false;
  bool deferral = false;
  for (const char* arg :
       {"", "--enable-image-dimensions=true", "--enable-browser-analysis",
        "--no-lazy-load-images", "enable-script-deferral"}) {
    EXPECT_FALSE(ParsePageFeatureFlag(arg, &dimensions, &deferral)) << arg;
  }
  EXPECT_FALSE(dimensions);
  EXPECT_FALSE(deferral);
}

}  // namespace
}  // namespace pagespeed
