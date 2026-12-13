// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_REQUEST_PATH_GATE_H_
#define PAGESPEED_SRC_NGINX_REQUEST_PATH_GATE_H_

// The URL a request is cached under, from the request target the client
// sent.  Pure C++ (no nginx headers) so it is unit-testable without an nginx
// build.
//
// The key starts from the target's path, percent-decoded, and its query as
// sent, so it names the URL the client asked for even when the server
// rewrites the request internally: nginx keeps the target as received in
// r->unparsed_uri across rewrites and internal redirects.  For a request that
// is not rewritten the result is byte for byte r->uri plus "?" r->args (the
// query part only when it is not empty), the key the module has always used,
// and the module checks that it is.  A request the server did rewrite is
// keyed, per the module's rules, either under the static file it was
// rewritten to or under the client's URL and the target together
// (RewrittenRequestKeyUrl in lib/classify/url_normalizer.h), because a
// rewrite may depend on more than the URL (a request header, a cookie, a
// file on disk, the client address).
//
// A target that does not stand for exactly one key gets none, and the
// request is neither served from nor stored in the cache:
//
//   * it does not start with '/', or it holds a raw '#' anywhere (nginx ends
//     the path or the query there, a proxied request does not), a space or a
//     control byte (which also keeps kRewrittenKeyParam out of every client
//     key);
//   * its path holds an escape other than an escaped byte from %80 up or one
//     a browser always sends escaped (%20, %22, %3C, %3E, %60, %7B, %7D), in
//     uppercase hex; or it holds one of those six characters raw.  Any other
//     escape (%61, %2F, %3F, %23, %25, %3B, %2B, %5C, %00, lowercase hex, a
//     lone '%') spells a character the path could carry as itself, one the
//     key would read as syntax, or one an origin may read differently from
//     its escape, so another target would share the decoded key; and only
//     the spelling a browser sends gets a key;
//   * its decoded path has a "." or ".." segment, or (with merge_slashes, as
//     nginx merges them) an empty segment: nginx routes such a target as
//     another path, so other spellings would share the key.
//
// Only the '#', space and control-byte rules look at the query; the key
// carries the query as sent and NormalizeCacheUrl rewrites it.  Ordinary
// paths, including escaped spaces and escaped UTF-8, are cached as before.
// One pass over the target.
//
// Entries are only ever looked up, stored, restamped or dropped under the
// key of a request that has one.  The optimizer's own purge works on stored
// keys and is not affected.

#include <optional>
#include <string>
#include <string_view>

namespace pagespeed {

// The key URL (decoded path, then '?' and the query when the query is not
// empty) for `raw_target`, the request target as the client sent it (the
// path, optionally followed by '?' and the query), or std::nullopt when the
// target does not stand for exactly one key.  `merge_slashes` is the
// server's setting: with it an empty path segment has no key.
std::optional<std::string> RequestTargetKeyUrl(std::string_view raw_target,
                                               bool merge_slashes);

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_REQUEST_PATH_GATE_H_
