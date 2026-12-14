// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/agent_optimize_flags.h"

#include <gtest/gtest.h>

#include <string_view>
#include <vector>

namespace pagespeed {
namespace {

using Args = std::vector<std::string_view>;

TEST(AgentOptimizeFlagsTest, SubflagWithoutTheParentIsReported) {
  for (std::string_view flag : kAgentOptimizeSubflags) {
    EXPECT_EQ(FindAgentOptimizeSubflagWithoutParent({"--socket", flag, "x"}),
              flag);
  }
}

TEST(AgentOptimizeFlagsTest, SubflagWithTheParentIsQuiet) {
  for (std::string_view flag : kAgentOptimizeSubflags) {
    EXPECT_EQ(FindAgentOptimizeSubflagWithoutParent({flag, "--agent-optimize"}),
              "");
    EXPECT_EQ(FindAgentOptimizeSubflagWithoutParent({"--agent-optimize", flag}),
              "");
  }
}

TEST(AgentOptimizeFlagsTest, NoSubflagIsQuiet) {
  EXPECT_EQ(FindAgentOptimizeSubflagWithoutParent({}), "");
  EXPECT_EQ(FindAgentOptimizeSubflagWithoutParent(
                {"--agent-optimize", "--enable-browser-analysis"}),
            "");
  EXPECT_EQ(
      FindAgentOptimizeSubflagWithoutParent({"--enable-browser-analysis"}), "");
}

TEST(AgentOptimizeFlagsTest, FirstSubflagIsNamed) {
  EXPECT_EQ(FindAgentOptimizeSubflagWithoutParent(
                {"--agent-optimize-paths", "/", "--agent-optimize-llms-txt"}),
            "--agent-optimize-paths");
}

TEST(AgentOptimizeFlagsTest, NearMissesAreNotSubflags) {
  EXPECT_EQ(FindAgentOptimizeSubflagWithoutParent(
                {"--agent-optimize-llms-txt-x", "--agent-optimizer",
                 "--agent-render"}),
            "");
}

}  // namespace
}  // namespace pagespeed
