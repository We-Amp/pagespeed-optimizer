// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#ifndef PAGESPEED_SRC_NGINX_HOST_VOUCH_H_
#define PAGESPEED_SRC_NGINX_HOST_VOUCH_H_

// Which request hostnames a server block stands behind.  Pure C++ (no nginx
// headers) so it is unit-testable without an nginx build.
//
// The worker fetches from the hostname the module hands it (the /llms.txt
// build, the agent render, the stylesheet HEAD).  A hostname is vouched for
// when the block that received the request names it by an exact server name,
// a leading-wildcard or dot server name ("*.example.com", ".example.com"),
// an entry of the block's own pagespeed_vouch_hosts list, or when the
// operator's host alias table names it.  A regular-expression server name and
// a trailing-wildcard server name ("www.example.*") never vouch: both match
// names under a domain the operator does not control.  The catch-all name
// "_" and the empty name vouch for nothing.  Before any of these, the
// hostname must be exactly an authority (HostnameIsAuthority,
// lib/base/authority_host.h): the matchers below compare names, not URLs.

#include <string>
#include <string_view>
#include <unordered_map>

#include "lib/base/authority_host.h"

namespace pagespeed {

// The host part of a request authority in the form nginx compares with a
// server name: ASCII-lowercased, without the port and without one trailing
// dot.  A bracketed IPv6 literal keeps its brackets.
std::string AuthorityHost(std::string_view authority);

// The directive that lists further names a server block vouches for.  One
// spelling, used by the directive table, its messages and the startup
// warning.
#define PAGESPEED_VOUCH_HOSTS_DIRECTIVE "pagespeed_vouch_hosts"
inline constexpr std::string_view kVouchHostsDirective =
    PAGESPEED_VOUCH_HOSTS_DIRECTIVE;

// True when `server_name`, one non-regex server name as nginx stores it (or
// one pagespeed_vouch_hosts entry), names `host` (an AuthorityHost()
// result).  Exact names and the two leading wildcard forms: "*.example.com"
// (any name below example.com) and ".example.com" (example.com itself and
// any name below it).  A trailing-wildcard name ("www.example.*"), the
// catch-all name "_" and an empty name name nothing.
bool ServerNameMatchesHost(std::string_view server_name, std::string_view host);

// True when `server_name` (as the module copies it, a regular expression
// with its leading "~") is a name that can vouch for some hostname: not a
// regular expression, not a trailing wildcard, not "_" and not empty.  A
// block with pagespeed on whose names all fail this and that has no
// pagespeed_vouch_hosts list vouches for no hostname at all.
bool ServerNameCanVouch(std::string_view server_name);

// Whether `entry` is acceptable as one pagespeed_vouch_hosts entry: an exact
// name or a leading-wildcard or dot form ("*.example.com", ".example.com"),
// whose name after the "*." or "." prefix is exactly an authority
// (HostnameIsAuthority) without a port, and, for the two wildcard forms, a
// registered name of at least two labels rather than an IP literal (so
// "*.com", ".com" and "*.10.0.0.1" are refused).  Refused: an empty entry, a
// regular expression ("~..."), a trailing wildcard ("www.example.*"), "_",
// "*" and anything else.  On refusal `why` (when not null) receives a short
// reason for the configuration error message.
bool VouchHostEntryIsValid(std::string_view entry, std::string* why);

// True when `hostname`, in the module's normalized cache form, appears in the
// operator's host alias table, either as an alias or as the name an alias
// maps to.
bool HostAliasesName(
    const std::unordered_map<std::string, std::string>& host_aliases,
    std::string_view hostname);

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_NGINX_HOST_VOUCH_H_
