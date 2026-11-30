// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_LIB_CLASSIFY_URL_NORMALIZER_H_
#define PAGESPEED_LIB_CLASSIFY_URL_NORMALIZER_H_

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace pagespeed {

struct UrlNormalizationConfig {
  // Extensions whose query strings are stripped entirely (lowercase, with dot).
  std::unordered_set<std::string> strip_query_extensions;

  // Query param keys to always remove (e.g., tracking params).
  std::unordered_set<std::string> strip_query_params;

  // Hostname → canonical hostname mapping (pre-normalized keys).
  std::unordered_map<std::string, std::string> host_aliases;
};

// Normalize a path+query URL for cache key composition.
// Steps: percent-encoding normalize → extension strip OR (param strip →
//        sort → dedup) → reassemble.
// No query string → returns URL as-is (zero-copy fast path).
std::string NormalizeCacheUrl(std::string_view url,
                              const UrlNormalizationConfig& config);

// The URL a front end keys the request for `url` under, before
// NormalizeCacheUrl. A browser sends the path and query percent-encoded;
// nginx keys the request by r->uri, the percent-DECODED path, and r->args,
// the query as sent (ngx_http_pagespeed_cache_url), and ASP.NET Core by the
// decoded Request.Path and the raw QueryString. So here every %XX of the
// path is decoded, and the query is written as the browser sends it: each
// byte the URL parser percent-encodes in a query (a C0 control, space, '"',
// '#', '<', '>', '\'', or a byte above 0x7E) is encoded. The fragment is
// dropped; a scheme and authority are kept as they are. "/a%20b.css" and
// "/m%C3%BC.js" are keyed "/a b.css" and "/m\xC3\xBC.js".
std::string FrontEndKeyUrl(std::string_view url);

// Whether every front end keys `url` as FrontEndKeyUrl does. Not when its
// path holds an encoded '/', '?', '#', '%' or NUL (%2F, %3F, %23, %25, %00:
// front ends decode those differently, or the decoded byte changes where the
// key's path ends), or an empty segment ("//", which nginx merges and other
// front ends keep).
bool FrontEndKeyIsExact(std::string_view url);

// Every form a front end may key the request for `url` under, before
// NormalizeCacheUrl, distinct and most likely first: FrontEndKeyUrl, `url`
// itself without its fragment (as written), and FrontEndKeyUrl with empty
// path segments merged (nginx's merge_slashes). For pins (each one) and
// cache reads (the first that holds an entry).
std::vector<std::string> FrontEndKeyUrlForms(std::string_view url);

// The request target to send for a key URL (a FrontEndKeyUrl or a cache
// key), naming the resource the key names. Only a "scheme://authority"
// prefix is kept as it is; a key without one is all path and query, even
// when it starts with "//". The first '?' starts the query. In the path each
// byte a URL may not hold as it is (a C0 control, space, DEL, '"', '#', '<',
// '>', '`', '{', '}', a byte above 0x7F) is percent-encoded, and so is a '%'
// before two hex digits (the key's decoding of "%25"); in the query the
// bytes FrontEndKeyUrl encodes. So "/m\xC3\xBC.js" is requested as
// "/m%C3%BC.js" and "//a\r\nb/x.css" as "//a%0D%0Ab/x.css". Identity for
// a URL without such bytes.
std::string RequestTargetOfKeyUrl(std::string_view key_url);

// NormalizeHostname() + host alias map lookup.
std::string NormalizeCacheHostname(std::string_view hostname,
                                   const UrlNormalizationConfig& config);

// Extract lowercase extension from the path portion of a URL. Returns "" if none.
// Only considers the last path segment (after the final '/').
std::string ExtractLowercaseExtension(std::string_view url);

// Expand group name to extension list.
// "images" → {".jpg", ".jpeg", ".png", ".gif", ".webp", ".avif", ".svg", ".ico", ".bmp", ".tiff"}
// "static" → {".css", ".js", ".woff", ".woff2", ".ttf", ".eot"}
// Unknown group → empty.
std::vector<std::string> ExpandExtensionGroup(std::string_view group);

}  // namespace pagespeed

#endif  // PAGESPEED_LIB_CLASSIFY_URL_NORMALIZER_H_
