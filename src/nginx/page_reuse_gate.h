// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_PAGE_REUSE_GATE_H_
#define PAGESPEED_SRC_NGINX_PAGE_REUSE_GATE_H_

// When may an HTML page be stored for other visitors?  Pure C++ (no nginx
// headers) so the decision is unit-testable without an nginx build (same
// pattern as authz_cache_gate and cookie_cache_gate).
//
// THE RULE.  A stored page answers a later request only
//   - while it is fresh: within the lifetime its origin stated, or, when the
//     origin stated none, within the operator's pagespeed_html_max_age; or
//   - after the origin confirmed it for that request (304).
// The serve side of the rule is EvaluateFreshness (lib/cache/freshness.h).
// This is the store side: a page that can never pass it is not stored, and a
// page that says itself that it was made for one response is not stored
// whatever its lifetime.

#include <array>
#include <cstdint>
#include <string_view>

#include "lib/cache/freshness.h"
#include "lib/classify/alternate_metadata.h"

namespace pagespeed {

// Can a stored copy of an HTML response ever be used again?  Yes when it has
// a lifetime, or when there is a way to confirm it for a later request.
// `cc_flags`, `max_age` and `s_maxage` are the origin's stated lifetime
// (Expires folded in).  `can_confirm` is the caller's: today a validator, with
// conditional requests on; another way to confirm a copy belongs there too.
bool PageCanBeReused(uint16_t cc_flags, uint32_t max_age, uint32_t s_maxage,
                     bool can_confirm, const FreshnessConfig& config);

// The origin confirmed a stored page (304) and `updated` is its metadata after
// that.  True when storing it again would change nothing that matters: the
// page is not fresh even right after the confirmation, so the new time stamp
// is of no use, and nothing else differs.  Without this, each request for a
// page with a validator and no lifetime would write the whole page.
bool RestampIsPointless(const AlternateMetadata& stored,
                        const AlternateMetadata& updated,
                        const FreshnessConfig& config);

enum class PageBodyVerdict : uint8_t {
  kStore = 0,
  kNoncePolicy = 1,   // a Content-Security-Policy with a nonce in a <meta>
  kHeadUnread = 2,    // no end of the head within the scan limit
  kPersonalised = 3,  // a form token, a login or checkout form
};

// "store", "nonce_csp", "head_unread" or "personalisation_signal".
std::string_view PageBodyVerdictName(PageBodyVerdict verdict);

// What the whole body of an HTML page says.  Forms are looked at only when
// `origin_stated_lifetime` is false: an origin that states a lifetime has
// released the page itself, the operator's default has not looked at it.
PageBodyVerdict ClassifyPageBody(std::string_view body,
                                 bool origin_stated_lifetime);

// Some origins send a validator that changes on every response.  Only for pages
// that are never fresh, so that every request asks the origin.  Each request
// for such a page would store it again and have it optimized again, for a
// copy nobody ever gets.  After kChangedAnswers changed answers in a row the
// URL is not stored for kHoldSeconds.
//
// One table per nginx worker process, no locking.  Two URLs that share a slot
// push each other out, which only costs the saving.
class ChangedAnswerLimiter {
 public:
  static constexpr uint32_t kChangedAnswers = 3;
  static constexpr int64_t kHoldSeconds = 600;

  // The origin answered a conditional request with a new body.  Returns true
  // when that body must not be stored.
  bool OnChanged(std::string_view key, int64_t now);
  // The origin confirmed the stored copy.
  void OnConfirmed(std::string_view key);

 private:
  struct Slot {
    uint64_t hash = 0;
    int64_t hold_until = 0;
    uint32_t changed = 0;
  };
  static constexpr size_t kSlots = 1024;
  std::array<Slot, kSlots> slots_{};
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_PAGE_REUSE_GATE_H_
