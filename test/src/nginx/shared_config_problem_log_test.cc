// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/nginx/shared_config_problem_log.h"

#include <set>
#include <string>

#include "gtest/gtest.h"
#include "src/worker/shared_config.h"

namespace pagespeed {
namespace {

TEST(SharedConfigProblemLogTest, EachReasonIsLoggedOnceUntilAGoodRead) {
  SharedConfigProblemLog log;
  EXPECT_TRUE(log.Note(SharedConfigProblem::kUnreadable));
  EXPECT_FALSE(log.Note(SharedConfigProblem::kUnreadable));
  EXPECT_TRUE(log.Note(SharedConfigProblem::kIncomplete));
  EXPECT_FALSE(log.Note(SharedConfigProblem::kUnreadable));
  EXPECT_FALSE(log.Note(SharedConfigProblem::kIncomplete));
  log.Reset();
  EXPECT_TRUE(log.Note(SharedConfigProblem::kUnreadable));
}

TEST(SharedConfigProblemLogTest, EveryReasonHasItsOwnText) {
  std::set<std::string> texts;
  for (const SharedConfigProblem problem :
       {SharedConfigProblem::kMissing, SharedConfigProblem::kUnreadable,
        SharedConfigProblem::kTooLarge, SharedConfigProblem::kIncomplete,
        SharedConfigProblem::kNewerFormat}) {
    EXPECT_TRUE(texts.insert(DescribeSharedConfigProblem(problem)).second);
  }
}

}  // namespace
}  // namespace pagespeed
