// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#ifndef LIB_BASE_URL_UTIL_FUZZ_H_
#define LIB_BASE_URL_UTIL_FUZZ_H_

#include <string>
#include <string_view>
#include <vector>

namespace pagespeed::fuzz {

// The pieces of the URL fuzz harness (url_util_fuzz.cc) that the seed-replay
// test reuses, so a test drives the same seeds and the same oracles without
// libFuzzer.

// Run every function of lib/base/url_util.h the harness covers over one input
// blob and check the oracles, aborting the process on a violation. The blob
// is "<base>\n<reference>"; with no '\n' it is the reference, read under a
// fixed set of bases.
void UrlUtilFuzzOne(std::string_view blob);

// The embedded seed set.
const std::vector<std::string>& UrlUtilFuzzSeeds();

// Write the seeds as seed-NN files into `dir` (created if missing). Returns 0
// on success, 1 on failure with the cause on stderr.
int DumpUrlUtilFuzzCorpus(const std::string& dir);

}  // namespace pagespeed::fuzz

#endif  // LIB_BASE_URL_UTIL_FUZZ_H_
