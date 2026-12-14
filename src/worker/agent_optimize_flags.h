// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_WORKER_AGENT_OPTIMIZE_FLAGS_H_
#define PAGESPEED_SRC_WORKER_AGENT_OPTIMIZE_FLAGS_H_

#include <array>
#include <string_view>
#include <vector>

namespace pagespeed {

// The flags that tune agent optimization (the Markdown copy and /llms.txt)
// and do nothing unless --agent-optimize is also given.
inline constexpr std::array<std::string_view, 9> kAgentOptimizeSubflags = {
    "--agent-optimize-llms-txt",
    "--agent-optimize-respect-ai-directives",
    "--no-agent-optimize-respect-ai-directives",
    "--agent-optimize-sitemap-url",
    "--agent-optimize-llms-summary-fetch-cap",
    "--agent-optimize-cache-ttl",
    "--agent-optimize-paths",
    "--agent-render-allow-hosts",
    "--agent-render-private-origins",
};

// Returns the first agent-optimize sub-flag in `args` when --agent-optimize
// is not among them, and an empty view otherwise.
inline std::string_view FindAgentOptimizeSubflagWithoutParent(
    const std::vector<std::string_view>& args) {
  std::string_view first;
  for (std::string_view arg : args) {
    if (arg == "--agent-optimize") return {};
    if (!first.empty()) continue;
    for (std::string_view flag : kAgentOptimizeSubflags) {
      if (arg == flag) {
        first = arg;
        break;
      }
    }
  }
  return first;
}

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_WORKER_AGENT_OPTIMIZE_FLAGS_H_
