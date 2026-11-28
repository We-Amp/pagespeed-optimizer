// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/nginx/cookie_cache_gate.h"

#include <vector>

#include "lib/cache/html_request_policy.h"

namespace pagespeed {

namespace {

// Trim the optional whitespace around a cookie name (RFC 6265 OWS).
std::string_view TrimSpace(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
    s.remove_suffix(1);
  }
  return s;
}

}  // namespace

bool RequestCarriesSessionCookie(std::span<const std::string_view> cookie_lines,
                                 bool has_cookie2) {
  if (has_cookie2) {
    return true;
  }
  if (cookie_lines.empty()) {
    return false;
  }
  // Every name the request carries is offered to the classifier as an
  // addition to its ignore list.  The classifier tests its session patterns
  // before any addition and refuses an addition that names a session cookie
  // (HtmlIgnoreCookieGuard), so what it still calls blocking is exactly a
  // session cookie or a pair that does not parse.  A name that is not an
  // exact token (a `*` that the guard reads as a pattern it refuses, say)
  // stays blocking: the error is toward the origin.
  std::vector<std::string_view> names;
  for (std::string_view line : cookie_lines) {
    while (true) {
      const size_t semi = line.find(';');
      const std::string_view member = line.substr(0, semi);
      const size_t eq = member.find('=');
      if (eq != std::string_view::npos) {
        const std::string_view name = TrimSpace(member.substr(0, eq));
        if (!name.empty()) {
          names.push_back(name);
        }
      }
      if (semi == std::string_view::npos) {
        break;
      }
      line.remove_prefix(semi + 1);
    }
  }
  const HtmlCookieVerdict verdict =
      ClassifyHtmlCookies(cookie_lines, /*ignore_builtin=*/true, names);
  return verdict.cookie_class == HtmlCookieClass::kBlocking;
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
