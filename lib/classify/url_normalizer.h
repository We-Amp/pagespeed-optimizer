// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_LIB_CLASSIFY_URL_NORMALIZER_H_
#define PAGESPEED_LIB_CLASSIFY_URL_NORMALIZER_H_

#include <optional>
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
// nginx keys the request by the percent-DECODED path and the query as the
// client sent them (r->uri and r->args for a request it does not rewrite;
// the client's URL also when it rewrites one, ngx_http_pagespeed_cache_url),
// and ASP.NET Core by the decoded Request.Path and the raw QueryString. So here every %XX of the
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
// front ends keep), or when the decoded path still holds a '%' before two
// hex digits.
bool FrontEndKeyIsExact(std::string_view url);

// The one key a cache read for `url` uses, before NormalizeCacheUrl:
// FrontEndKeyUrl, the decoded path with its empty segments kept ("//"). No
// front end stores another resource under that key: ASP.NET Core keys the
// request so, and nginx, which merges "//", keeps a request whose path it
// merged out of its cache (the read misses). `url` as written is not read:
// the only request nginx would key "/a%20b.css" for, "/a%2520b.css", is kept
// out of its cache, and the key is not the resource's. Nothing when the path
// holds an encoded
// '/', '?', '#', '%' or NUL (%2F, %3F, %23, %25, %00), where the decoded key
// may be another resource's, nor when the decoded path still holds a '%'
// before two hex digits ("/a%%34%31.css" decodes to "/a%41.css", which
// NormalizeCacheUrl would read as "/aA.css").
std::optional<std::string> FrontEndReadKeyUrl(std::string_view url);

// r->uri for a request of `path` (the path as sent, from its first '/'), as
// ngx_http_parse_complex_uri builds it on a POSIX host: each %XX decoded, a
// decoded '%', '#' or '?' kept as a byte, any other decoded byte (a '/' or
// '.') read as if sent so, "." and ".." segments removed and, with
// `merge_slashes` (nginx's default), "//" merged. Nothing where nginx
// rejects the request (a '%' without two hex digits, %00, a ".." above the
// root, a path not starting with '/'). "/a%2F..%2Fb.js" is "/b.js" and
// "/%2Fx/y.js" is "/x/y.js".
std::optional<std::string> NginxRequestUri(std::string_view path,
                                           bool merge_slashes);

// Every form a front end may key the request for `url` under, before
// NormalizeCacheUrl, distinct and most likely first: FrontEndKeyUrl, `url`
// itself without its fragment (as written), FrontEndKeyUrl with empty path
// segments merged (nginx's merge_slashes; a decoded path that starts with
// "//" is still all path), and nginx's r->uri (NginxRequestUri, with and
// without merge_slashes) with the query as sent. For pins (each one); a
// cache read uses FrontEndReadKeyUrl.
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

// The query parameter a front end adds to the cache key of a request it
// rewrote internally to a target an application answers (nginx: the client's
// URL plus the target, so clients rewritten to different targets do not
// share an entry).  Its name starts with a space, which no request target
// holds, so no client request has a key with it.  The parameter is part of
// the key only: every URL built from a key for a request, a <base href>, an
// analysis or a listing is built from StripRewrittenKeyParam.
inline constexpr std::string_view kRewrittenKeyParam = " ps-rewritten";

// The key URL of a request rewritten to `rewritten_path` and
// `rewritten_args`: `client_key` with one more query parameter,
// kRewrittenKeyParam, whose value is the rewritten path and, when not empty,
// '?' and the rewritten query, with every byte other than an unreserved
// character or '/' percent-encoded in uppercase hex (so NormalizeCacheUrl
// leaves the value as it is).
std::string RewrittenRequestKeyUrl(std::string_view client_key,
                                   std::string_view rewritten_path,
                                   std::string_view rewritten_args);

// `key_url` without its kRewrittenKeyParam parameter: the URL the client
// asked for, as NormalizeCacheUrl keys it when `key_url` is normalized.
// Identity for a key without one.
std::string StripRewrittenKeyParam(std::string_view key_url);

// The rewritten target (path and '?' query, decoded) that `key_url` carries
// in its kRewrittenKeyParam parameter, or nothing when it has none.
std::optional<std::string> RewrittenKeyTarget(std::string_view key_url);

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
