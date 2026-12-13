// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - URL utility functions
//
// Every URL a browser reads from a page or a stylesheet is parsed and
// resolved here by the ada library, an implementation of the WHATWG URL
// Standard (the parser Node.js uses), so the worker reads a reference exactly
// as browsers do: surrounding C0 controls and spaces and every tab, LF and CR
// removed, '\' read as '/' in an http(s) URL, "." and ".." segments (also
// spelled "%2e") removed, the host lowercased and IDNA-encoded, a default
// port dropped, and the bytes a URL may not hold percent-encoded. Cache-key
// rules that are not a browser's (lib/classify/url_normalizer.h) are not
// here.

#ifndef LIB_BASE_URL_UTIL_H_
#define LIB_BASE_URL_UTIL_H_

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace pagespeed {

// Get the directory portion of a URL path.
// "http://example.com/css/style.css" -> "http://example.com/css/"
// "/css/style.css" -> "/css/"
// "/style.css" -> "/"
// "style.css" -> ""
// For a URL as ResolveUrl writes it (no '?' or '#' before its query).
std::string_view UrlDirectory(std::string_view url);

// `reference` resolved against `base` as browsers resolve it, or nothing
// when the result is not a valid URL (an unparseable host such as
// "http://exa mple.com/" or "https://[::1", or a `base` that is no URL):
// browsers fetch nothing for it.
//
// `base` is one of:
//   * an absolute URL ("https://example.com/css/a.css"): the result is the
//     absolute URL, serialized ("https://example.com/img/x.png");
//   * a protocol-relative URL ("//cdn.example.com/css/a.css"): read under
//     `base_scheme` when that is given, and then the result is absolute.
//     Without one the result keeps the base's unknown scheme when the
//     reference does not name one ("//cdn.example.com/img/x.png");
//   * a path ("/css/a.css", the page or sheet on a host the caller knows,
//     as the request path decoded: a '\', space or control byte in it is
//     a byte of the path): read under `base_scheme`. A result on that same
//     host is written as a path again: its path, query and fragment
//     ("/img/x.png?v=2"), with a path that starts with "//" written "/.//"
//     as the URL Standard writes such a path without a host, so that it never
//     reads as a host. A reference that names a host gives an absolute URL,
//     or a protocol-relative one when the scheme is not known.
// Without `base_scheme`, a protocol-relative or path base is read under both
// http and https, and a reference that names a different resource under the
// two ("https:x" is a path under an https page and the host x under an http
// one) has no result. Any other `base` ("css/a.css", "") is no URL to
// resolve against.
//
// A URL whose host is written longer than 1 KB (or that the parser would
// write so: IDNA and percent-encoding lengthen a host) is refused before
// its host is processed; `host_too_long`, when given, is set to whether
// `reference` was refused that way. Such a host may still be one a browser
// fetches (IDNA drops soft hyphens), so a caller that must know every URL a
// browser reads fails on it rather than read it as no URL.
std::optional<std::string> ResolveUrl(std::string_view base,
                                      std::string_view reference,
                                      std::string_view base_scheme = {},
                                      bool* host_too_long = nullptr);

// ResolveUrl for many references against one base: the base is parsed once,
// when the resolver is made, so resolving a reference costs the same however
// long the base is. Copies share the parsed base. A default-made resolver
// resolves nothing.
class UrlResolver {
 public:
  UrlResolver();
  explicit UrlResolver(std::string_view base,
                       std::string_view base_scheme = {});

  // ResolveUrl(base, reference, base_scheme, host_too_long).
  [[nodiscard]] std::optional<std::string> Resolve(
      std::string_view reference, bool* host_too_long = nullptr) const;

  // Whether this resolver was made from a base (it may still be no URL).
  [[nodiscard]] bool has_base() const { return impl_ != nullptr; }

 private:
  [[nodiscard]] std::optional<std::string> ResolveReference(
      std::string_view reference) const;

  struct Impl;
  std::shared_ptr<const Impl> impl_;
};

// `page_url`, the URL of a page or sheet the worker was asked for (an
// absolute URL, or the percent-decoded request path), as a base for
// ResolveUrl and UrlResolver that reads as that URL. A decoded path is always
// a path on the page's own host: one that starts with "//" is written
// "/.//x/p", the same path, as ResolveUrl writes such a path. Anything else
// is returned as it is. Every page or sheet URL that
// becomes a base goes through this; a <base href> or a reference resolved
// against the page is already in ResolveUrl's forms and does not.
std::string PageUrlBase(std::string_view page_url);

// `path`, a percent-decoded request path (the worker's page URL), with each
// byte the URL parser would not read as itself percent-encoded: '\', space
// and the control bytes, in the path (a query is kept as it is). So "/a\b/p.html" is "/a%5Cb/p.html", not
// "/a/b/p.html". ResolveUrl does this to a path base itself.
std::string EscapeDecodedPath(std::string_view path);

// How many base spellings ResolveUrl and UrlResolver have parsed on this
// thread (a UrlResolver parses its base's once), for a test that counts the
// work.
size_t UrlBaseParsesForTest();

// How many URLs (bases and references) the parser has parsed on this
// thread, for a test that counts the work.
size_t UrlParsesForTest();

// The length bound on URL authorities, for a test that checks it against a
// reference: the span the bound measures in `input`, and whether `input` is
// refused for it.
size_t UrlHostSpanBoundForTest(std::string_view input);
bool UrlHostSpanExceedsBoundForTest(std::string_view input);

// The host of the absolute URL `url`, as the URL Standard serializes it
// (lowercased, IDNA-encoded), with its port when that is not the scheme's
// default; empty when `url` is no absolute URL or has no host.
// "http://user@CDN.example.com:8080/p" -> "cdn.example.com:8080"
// "https://example.com:443/p" -> "example.com"
// "/relative/path", "//cdn.example.com/p", "/p?u=https://y" -> ""
std::string UrlHostname(std::string_view url);

// The scheme of the absolute URL `url`, lowercased and without its ':';
// empty when `url` is no absolute URL ("a.js?cb=http://x", "//host/x").
std::string UrlScheme(std::string_view url);

// The origin of the http(s) URL `url`, as the URL Standard serializes it:
// "https://cdn.example.com" for "HTTPS://CDN.example.com:443/a.js?x". Empty
// for any other input (a relative reference, data:, mailto:, ws:).
std::string UrlOrigin(std::string_view url);

// The query of `reference` as written (without its '?'): after the URL
// parser's preprocessing (surrounding C0 controls and spaces, and every tab,
// LF and CR, removed) but not percent-encoded, for keys a front end makes
// from the query a client sent. Nothing when it has no query.
std::optional<std::string> UrlReferenceRawQuery(std::string_view reference);

// Whether `reference` is empty as the URL parser reads it (C0 controls and
// spaces around it and every tab, LF and CR removed): it resolves to its
// base URL without the fragment. "" and " \t " are; "?", "#" and "." are not.
bool UrlReferenceIsEmpty(std::string_view reference);

// Whether `reference` names the document it is read in rather than another
// resource: it is empty (UrlReferenceIsEmpty) or only a query or a fragment
// ("?v=2", "#top", " \n#x").
bool UrlReferenceIsDocumentOnly(std::string_view reference);

// Whether `reference` has neither a scheme nor an authority of its own, so
// whatever it resolves to is on its base's host. Read as the URL parser reads
// it (C0 controls and spaces at its start ignored, every tab, LF and CR
// skipped), it does not start with two characters that are each '/' or '\\'
// ("//", "\\\\", "/\\" and "\\/" all start an authority under a special
// base), and has no ':' before its first '/', '\\', '?' or '#'. Found without
// parsing. True is exact; false says nothing ("https:a.css" and "\\\\a" under
// a non-special base may still be on the base's host).
bool UrlReferenceNamesNoHost(std::string_view reference);

// `text` with every byte above 0x7F percent-encoded (uppercase hex), as the
// URL parser encodes a UTF-8 page's non-ASCII characters; ASCII is kept.
std::string PercentEncodeNonAscii(std::string_view text);

// `query` with each byte the URL parser percent-encodes in the query of an
// http(s) URL encoded (the URL Standard's special-query percent-encode set:
// C0 controls, space, '"', '#', '<', '>', '\'' and bytes above 0x7E). A '%'
// is kept as it is.
std::string PercentEncodeQuery(std::string_view query);

}  // namespace pagespeed

#endif  // LIB_BASE_URL_UTIL_H_
