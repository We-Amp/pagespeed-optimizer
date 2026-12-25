// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

#include "src/nginx/page_reuse_gate.h"

#include <functional>

#include "lib/cache/html_cache_policy.h"
#include "lib/cache/html_head_policy.h"
#include "lib/classify/alternate_metadata.h"
#include "lib/classify/content_type.h"

namespace pagespeed {

bool PageCanBeReused(uint16_t cc_flags, uint32_t max_age, uint32_t s_maxage,
                     bool can_confirm, const FreshnessConfig& config) {
  FreshnessInput input;
  input.origin_cc_flags = cc_flags;
  input.origin_max_age = max_age;
  input.origin_s_maxage = s_maxage;
  input.content_type = ContentType::kHtml;
  switch (EvaluateFreshness(input, config).verdict) {
    case FreshnessVerdict::kFresh:
      return true;
    case FreshnessVerdict::kRevalidate:
      return can_confirm;
    case FreshnessVerdict::kServeNoCache:
    case FreshnessVerdict::kStaleServe:
      return false;
  }
  return false;
}

bool RestampIsPointless(const AlternateMetadata& stored,
                        const AlternateMetadata& updated,
                        const FreshnessConfig& config) {
  if (updated.content_type != ContentType::kHtml) return false;
  const FreshnessInput input =
      FreshnessInputFromMetadata(updated, updated.cache_inserted_at);
  return EvaluateFreshness(input, config).verdict != FreshnessVerdict::kFresh &&
         stored.flags == updated.flags &&
         stored.origin_cc_flags == updated.origin_cc_flags &&
         stored.origin_max_age == updated.origin_max_age &&
         stored.origin_s_maxage == updated.origin_s_maxage &&
         stored.origin_etag == updated.origin_etag &&
         stored.origin_last_modified == updated.origin_last_modified;
}

std::string_view PageBodyVerdictName(PageBodyVerdict verdict) {
  switch (verdict) {
    case PageBodyVerdict::kStore:
      return "store";
    case PageBodyVerdict::kNoncePolicy:
      return HeadPolicyVerdictName(HeadPolicyVerdict::kNonceInMeta);
    case PageBodyVerdict::kHeadUnread:
      return HeadPolicyVerdictName(HeadPolicyVerdict::kHeadUnread);
    case PageBodyVerdict::kPersonalised:
      return HtmlStoreReasonName(HtmlStoreReason::kPersonalisationSignal);
  }
  return "unknown";
}

PageBodyVerdict ClassifyPageBody(std::string_view body,
                                 bool origin_stated_lifetime) {
  switch (ClassifyHeadPolicy(body, body.size())) {
    case HeadPolicyVerdict::kNone:
      break;
    case HeadPolicyVerdict::kNonceInMeta:
      return PageBodyVerdict::kNoncePolicy;
    case HeadPolicyVerdict::kHeadUnread:
      return PageBodyVerdict::kHeadUnread;
  }
  if (!origin_stated_lifetime && FindPersonalisationSignal(body).has_value()) {
    return PageBodyVerdict::kPersonalised;
  }
  return PageBodyVerdict::kStore;
}

bool ChangedAnswerLimiter::OnChanged(std::string_view key, int64_t now) {
  const uint64_t hash = std::hash<std::string_view>{}(key);
  Slot& slot = slots_[hash % kSlots];
  if (slot.hash != hash) slot = Slot{.hash = hash};
  if (slot.changed >= kChangedAnswers) {
    if (now < slot.hold_until) return true;
    slot.changed = 0;  // the hold is over: try again
  }
  if (++slot.changed >= kChangedAnswers) {
    slot.hold_until = now + kHoldSeconds;
    return true;
  }
  return false;
}

void ChangedAnswerLimiter::OnConfirmed(std::string_view key) {
  const uint64_t hash = std::hash<std::string_view>{}(key);
  Slot& slot = slots_[hash % kSlots];
  if (slot.hash == hash) slot = Slot{};
}

}  // namespace pagespeed
