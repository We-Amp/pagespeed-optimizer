// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_LIB_BASE_AUTHORITY_HOST_H_
#define PAGESPEED_LIB_BASE_AUTHORITY_HOST_H_

// Whether a request hostname, written after "scheme://", is exactly the
// authority of the URL it starts.
//
// This is a SYNTACTIC check that the string is exactly an authority, not a
// hostname validator: it says nothing about whether the name resolves, is
// well formed per DNS rules, or belongs to the site.  Anything else could
// make another host the URL's authority.
//
// The check is an allowlist, so bytes no parser treats specially today are
// refused too:
//   - a registered name: one or more of A-Z a-z 0-9 '-' '.' '_'
//   - or a bracketed IP literal: '[' then hex digits, ':' and '.' then ']'
//   - then, optionally, ':' and one to five digits (the port).
// An empty hostname is not an authority.
//
// Pure C++ with no dependencies, so the nginx module (src/nginx/host_vouch)
// and the worker share one definition.

#include <optional>
#include <string>
#include <string_view>

namespace pagespeed {

bool HostnameIsAuthority(std::string_view hostname);

// `scheme` + "://" + `hostname`, the origin every fetch from or pin of a
// notification's host is composed with.  nullopt when the hostname is no
// authority (HostnameIsAuthority) or the scheme is not a URL scheme
// (ALPHA *( ALPHA / DIGIT / "+" / "-" / "." )).  Callers pick their own
// default for an empty scheme before calling.
std::optional<std::string> ComposeOrigin(std::string_view scheme,
                                         std::string_view hostname);

}  // namespace pagespeed

#endif  // PAGESPEED_LIB_BASE_AUTHORITY_HOST_H_
