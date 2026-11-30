// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - URL utility functions

#ifndef LIB_BASE_URL_UTIL_H_
#define LIB_BASE_URL_UTIL_H_

#include <string>
#include <string_view>

namespace pagespeed {

// Get the directory portion of a URL path.
// "http://example.com/css/style.css" -> "http://example.com/css/"
// "/css/style.css" -> "/css/"
// "/style.css" -> "/"
// "style.css" -> ""
std::string_view UrlDirectory(std::string_view url);

// True when `url` starts with a URL scheme and its ':' (ALPHA *(ALPHA /
// DIGIT / "+" / "-" / ".") ":"), as "https:", "data:" and "mailto:" do. Only
// such a URL is absolute: a "://" later in a reference ("a.js?u=http://x",
// "/p?u=https://y") is part of its path or query.
bool UrlHasScheme(std::string_view url);

// The scheme of `url` (without its ':') when UrlHasScheme, else empty.
std::string_view UrlScheme(std::string_view url);

// Whether `scheme` is one the URL Standard calls special (http, https, ws,
// wss, ftp, file; ASCII case-insensitive).
bool UrlSchemeIsSpecial(std::string_view scheme);

// `url` with the "." and ".." segments of its path removed, as the URL parser
// removes them ("%2e" counts as "."; ".%2e", "%2e." and "%2e%2e" as ".."), in
// one pass; the query and fragment are kept as they are. Never above the
// root: the host's "/" ("scheme://host/", "//host/"), or "/" of a
// root-relative path. For a path without either, the first segment stays,
// and ".." segments that would go above it are kept.
std::string RemoveUrlDotSegments(std::string_view url);

// `reference` as the URL parser reads it (WHATWG URL Standard): leading and
// trailing C0 controls and spaces removed, every tab, LF and CR removed, and,
// in a URL with a special scheme (http, https, ws, wss, ftp, file), each '\'
// before the query or fragment read as '/'. The scheme is the reference's own
// when it has one, else `base_scheme`; an empty `base_scheme` counts as a
// special one (the pages this code reads are http or https).
std::string CleanUrlReference(std::string_view reference,
                              std::string_view base_scheme);

// Resolve a relative path against a base directory.
// A reference with a scheme (UrlHasScheme) and a root- or protocol-relative
// one ("/x", "//host/x") are returned as they are; an empty one returns
// `base_dir`. The reference is taken as it is: callers that resolve what a
// browser fetches read it through CleanUrlReference first. Otherwise the
// reference is appended to `base_dir` and passed through
// RemoveUrlDotSegments. `base_dir` has no file name, so a query- or
// fragment-only reference is appended to the directory; callers that know
// the base URL resolve those against it.
std::string ResolvePath(std::string_view base_dir, std::string_view relative);

// Extract the hostname (with port if non-default) from a URL.
// "http://cdn.example.com:8080/path" -> "cdn.example.com:8080"
// "https://example.com/path" -> "example.com"
// "/relative/path" -> "" (empty for relative URLs, also when a "://" follows
// later, as in "/p?u=https://y")
std::string_view UrlHostname(std::string_view url);

}  // namespace pagespeed

#endif  // LIB_BASE_URL_UTIL_H_
