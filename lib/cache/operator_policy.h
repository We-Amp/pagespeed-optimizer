// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

// The operator's two controls over what others may ask of the cache:
//
//   block-purges               which purges are refused; the optimizer's
//                              management API asks DecideApiPurge.
//   ignore-client-directives   which reload and no-transform requests of a
//                              client are ignored; the nginx module asks
//                              DecideClientDirectives.
//
// Both are "none", "all" or a comma-separated list of words.  mod_pagespeed
// makes the same decisions in code of its own; the shared table
// test/lib/cache/operator_policy_cases.json keeps the two the same.
//
// Cookies and Authorization are not directives: nothing here looks at them.

#ifndef PAGESPEED_LIB_CACHE_OPERATOR_POLICY_H_
#define PAGESPEED_LIB_CACHE_OPERATOR_POLICY_H_

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace pagespeed {

// The words of one setting; bit i of its mask stands for words[i].
using KeywordList = std::span<const std::string_view>;

// Reads `value` into *mask.  Letter case and white space around a word do not
// matter, and a word may be repeated.  False, with the reason in *error and
// *mask untouched, for an unknown or empty word, and for none or all next to
// another word.
bool ParseKeywordMask(std::string_view value, KeywordList list, uint32_t* mask,
                      std::string* error);

// "none", "all", or the words in the list's own order.
std::string KeywordMaskToString(uint32_t mask, KeywordList list);

// The words of block-purges: a set bit means "refused".  The optimizer has no
// purge method and no console purge of its own, so the first two have no
// effect there.
// NOLINTNEXTLINE(performance-enum-size): bits of a uint32_t mask.
enum BlockPurgesBit : uint32_t {
  kBlockPurgeMethod = 1U << 0,
  kBlockPurgeConsole = 1U << 1,
  kBlockPurgeApi = 1U << 2,    // every purge over the management API
  kBlockPurgeWhole = 1U << 3,  // the whole cache
};

KeywordList BlockPurgesKeywords();

enum class ApiPurgeVerdict : uint8_t { kAllowed, kBlockedApi, kBlockedWhole };

// `whole`: the purge empties the whole cache.
ApiPurgeVerdict DecideApiPurge(uint32_t blocked, bool whole);

// "allowed", or the word that refused.
std::string_view ApiPurgeVerdictName(ApiPurgeVerdict verdict);

// The words of ignore-client-directives: a set bit means "ignored".
// NOLINTNEXTLINE(performance-enum-size): bits of a uint32_t mask.
enum ClientDirectiveBit : uint32_t {
  kIgnoreReloadHtml = 1U << 0,
  kIgnoreReloadFiles = 1U << 1,
  kIgnoreNoTransform = 1U << 2,
};

// The nginx module's default.  It never acts on a client's no-transform.
inline constexpr uint32_t kDefaultIgnoredClientDirectives =
    kIgnoreReloadFiles | kIgnoreNoTransform;

KeywordList ClientDirectiveKeywords();

struct ClientDirectiveFacts {
  // The request's Cache-Control and Pragma values, joined with ", " when
  // there are several lines.  An absent header is an empty value.
  std::string_view cache_control;
  std::string_view pragma;
  // The stored response is a page rather than a file.
  bool is_html = false;
};

struct ClientDirectiveVerdict {
  // The client asked for a fresh copy (no-cache, max-age=0, or Pragma:
  // no-cache without a Cache-Control) and gets one.
  bool reload = false;
  // It asked for a fresh copy, or limited the age of a page (max-age,
  // min-fresh), and the setting says to ignore that.
  bool reload_ignored = false;
  bool no_transform = false;
  bool no_transform_ignored = false;
  // The response to this request may not be stored.  Never ignored.
  bool no_store = false;
};

// `ignored` is a mask of ClientDirectiveBit.
ClientDirectiveVerdict DecideClientDirectives(const ClientDirectiveFacts& facts,
                                              uint32_t ignored);

// One configuration level's own lines about client directives.  The two older
// on/off settings each speak about one word: on takes the word off the list,
// off puts it on.
struct ClientDirectiveLevel {
  static constexpr int kUnset = -1;
  int64_t list = kUnset;                 // a mask of ClientDirectiveBit
  int64_t honour_reload_html = kUnset;   // 0 or 1
  int64_t honour_reload_files = kUnset;  // 0 or 1
};

// The mask in force at a level: its own list; without one, the inherited mask
// with the word of each older setting changed.
uint32_t ResolveIgnoredClientDirectives(const ClientDirectiveLevel& level,
                                        uint32_t inherited);

}  // namespace pagespeed

#endif  // PAGESPEED_LIB_CACHE_OPERATOR_POLICY_H_
