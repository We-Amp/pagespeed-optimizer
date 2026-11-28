// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/nginx/cookie_cache_gate.h"

#include "lib/cache/html_request_policy.h"

namespace pagespeed {

bool RequestCarriesSessionCookie(std::span<const std::string_view> cookie_lines,
                                 bool has_cookie2) {
  // The classifier reads only Cookie, so a Cookie2 line fails closed.
  return has_cookie2 || HtmlCookiesCarrySessionOrMalformed(cookie_lines);
}

CookieShareClass StoredEntryCookieClass(std::string_view origin_content_type,
                                        ContentType stored_type) {
  if (!origin_content_type.empty()) {
    return CookieShareClassForContentType(origin_content_type);
  }
  switch (stored_type) {
    case ContentType::kCss:
    case ContentType::kJs:
    case ContentType::kImage:
      return CookieShareClass::kStaticAsset;
    default:
      return CookieShareClass::kPage;
  }
}

bool CookieCacheGateAllowsStore(bool request_has_cookie,
                                bool request_has_session_cookie,
                                std::string_view content_type,
                                uint16_t origin_cc_flags,
                                uint32_t origin_max_age,
                                uint32_t origin_s_maxage) {
  const CookieShareClass response_class =
      CookieShareClassForContentType(content_type);
  if (request_has_session_cookie && response_class == CookieShareClass::kPage) {
    return false;
  }
  return CookieRequestMayStore(
      request_has_cookie || request_has_session_cookie, response_class,
      HtmlExplicitlyShared(origin_cc_flags, origin_s_maxage),
      OriginStatesLifetime(origin_cc_flags, origin_max_age, origin_s_maxage));
}

bool CookieCacheGateAllowsServe(bool request_has_cookie,
                                bool request_has_session_cookie,
                                CookieShareClass entry_class,
                                uint16_t origin_cc_flags,
                                uint32_t origin_s_maxage) {
  if (request_has_session_cookie && entry_class == CookieShareClass::kPage) {
    return false;
  }
  return CookieRequestMayServe(
      request_has_cookie || request_has_session_cookie, entry_class,
      HtmlExplicitlyShared(origin_cc_flags, origin_s_maxage));
}

}  // namespace pagespeed
