// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for URL utility functions.

#include "lib/base/url_util.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

// =============================================================================
// UrlDirectory tests
// =============================================================================

TEST(UrlUtilTest, UrlDirectoryBasic) {
  EXPECT_EQ("/path/", UrlDirectory("/path/file.css"));
  EXPECT_EQ("/", UrlDirectory("/file.css"));
  EXPECT_EQ("https://example.com/path/",
            UrlDirectory("https://example.com/path/file.css"));
}

TEST(UrlUtilTest, UrlDirectoryStripQueryAndFragment) {
  EXPECT_EQ("/path/", UrlDirectory("/path/file.css?v=1#anchor"));
  EXPECT_EQ("/path/", UrlDirectory("/path/file.css?v=1"));
  EXPECT_EQ("/path/", UrlDirectory("/path/file.css#anchor"));
}

TEST(UrlUtilTest, UrlDirectoryNoSlash) {
  // No slash → empty result
  EXPECT_EQ("", UrlDirectory("file.css"));
  EXPECT_EQ("", UrlDirectory("file.css?query"));
  EXPECT_EQ("", UrlDirectory("#anchor"));
  EXPECT_EQ("", UrlDirectory("?query"));
}

TEST(UrlUtilTest, UrlDirectoryEmpty) { EXPECT_EQ("", UrlDirectory("")); }

TEST(UrlUtilTest, UrlDirectorySchemeRelative) {
  EXPECT_EQ("//example.com/path/", UrlDirectory("//example.com/path/file.css"));
}

// =============================================================================
// ResolveUrl tests
// =============================================================================

// `reference` under `base`, or "<none>" when it does not resolve.
std::string Resolve(std::string_view base, std::string_view reference,
                    std::string_view base_scheme = {}) {
  return ResolveUrl(base, reference, base_scheme).value_or("<none>");
}

TEST(UrlUtilTest, ResolveUrlBasic) {
  EXPECT_EQ("/a/b/c.css", Resolve("/a/b/", "c.css"));
  EXPECT_EQ("/a/b/c/d.css", Resolve("/a/b/", "c/d.css"));
  EXPECT_EQ("/a/b/c.css", Resolve("/a/b/page.html", "c.css"));
  EXPECT_EQ("https://example.com/a/c.css",
            Resolve("https://example.com/a/page.html", "c.css"));
}

TEST(UrlUtilTest, ResolveUrlEmpty) {
  EXPECT_EQ("/a/b/", Resolve("/a/b/", ""));
  // The base without its fragment.
  EXPECT_EQ("/a/p.html?q", Resolve("/a/p.html?q#f", ""));
}

TEST(UrlUtilTest, ResolveUrlRootRelative) {
  EXPECT_EQ("/c.css", Resolve("/a/b/", "/c.css"));
  EXPECT_EQ("https://example.com/c.css",
            Resolve("https://example.com/a/b/", "/c.css"));
}

TEST(UrlUtilTest, ResolveUrlAbsoluteUrl) {
  EXPECT_EQ("https://cdn.example.com/style.css",
            Resolve("/a/b/", "https://cdn.example.com/style.css"));
}

TEST(UrlUtilTest, ResolveUrlDotDot) {
  EXPECT_EQ("/a/c.css", Resolve("/a/b/", "../c.css"));
  EXPECT_EQ("/c.css", Resolve("/a/b/", "../../c.css"));
  EXPECT_EQ("/a/b/c.css", Resolve("/a/b/", "./c.css"));
  EXPECT_EQ("/a/x.css", Resolve("/a/b/c/", "../../x.css"));
}

TEST(UrlUtilTest, ResolveUrlDotDotAtRoot) {
  // ".." never goes above the root.
  EXPECT_EQ("/x.css", Resolve("/", "../x.css"));
  EXPECT_EQ("/etc/passwd", Resolve("/", "../../../etc/passwd"));
  EXPECT_EQ("/", Resolve("/a/", "../../.."));
  EXPECT_EQ("/etc/passwd", Resolve("/css/", "../../../../etc/passwd"));
  EXPECT_EQ("/z", Resolve("/a/b/c/d/", "../../../../../../z"));
  EXPECT_EQ("/", Resolve("/a/b/c/", "../../../"));
  EXPECT_EQ("http://example.com/etc/passwd",
            Resolve("http://example.com/css/", "../../etc/passwd"));
  EXPECT_EQ("http://host/x", Resolve("http://host/a/", "../../x"));
  EXPECT_EQ("http://example.com/etc/passwd",
            Resolve("http://example.com/a/b/", "../../../../../etc/passwd"));
}

// A protocol-relative base keeps its unknown scheme; with a known one the
// result is absolute.
TEST(UrlUtilTest, ResolveUrlProtocolRelativeBase) {
  EXPECT_EQ("//host/x", Resolve("//host/a/", "../x"));
  EXPECT_EQ("//host/x", Resolve("//host/a/", "../../x"));
  EXPECT_EQ("https://host/a/x", Resolve("//host/a/", "x", "https"));
  EXPECT_EQ("http://other.example/y",
            Resolve("//host/a/", "http://other.example/y"));
}

// A reference that names a host under a hostless base: absolute when the
// scheme is known, else protocol-relative.
TEST(UrlUtilTest, ResolveUrlNamedHostUnderAHostlessBase) {
  EXPECT_EQ("//cdn.example.com/a.css",
            Resolve("/a/", "//cdn.example.com/a.css"));
  EXPECT_EQ("https://cdn.example.com/a.css",
            Resolve("/a/", "//cdn.example.com/a.css", "https"));
  // The placeholder hosts a hostless base is read under are hosts like any
  // other when a reference names them.
  EXPECT_EQ("https://a.base.invalid/x",
            Resolve("/a/", "//a.base.invalid/x", "https"));
  EXPECT_EQ("https://b.base.invalid/x",
            Resolve("/a/", "//b.base.invalid/x", "https"));
  EXPECT_EQ("//b.base.invalid/x", Resolve("/a/", "//b.base.invalid/x"));
  // ":443" is the default port under https only: a different URL under
  // the two schemes, so none when the scheme is not known.
  EXPECT_EQ("<none>", Resolve("/a/", "//B.BASE.INVALID:443/x"));
  EXPECT_EQ("https://b.base.invalid/x",
            Resolve("/a/", "//B.BASE.INVALID:443/x", "https"));
}

// A reference with only a scheme and a path ("https:x") is a path under a
// base of that scheme and names the host x under the other: under a path
// base whose scheme is not known it has no result, as which resource it
// names depends on the page.
TEST(UrlUtilTest, ResolveUrlSchemeAndPathDependOnThePagesScheme) {
  EXPECT_EQ("<none>", Resolve("/a/p.html", "https:x"));
  EXPECT_EQ("/a/x", Resolve("/a/p.html", "https:x", "https"));
  EXPECT_EQ("https://x/", Resolve("/a/p.html", "https:x", "http"));
  EXPECT_EQ("<none>", Resolve("/a/p.html", "http:x"));
  EXPECT_EQ("/a/x", Resolve("/a/p.html", "http:x", "http"));
  EXPECT_EQ("http://x/", Resolve("/a/p.html", "http:x", "https"));
  EXPECT_EQ("<none>", Resolve("//h.example/a/", "https:x"));
  EXPECT_EQ("https://h.example/a/x",
            Resolve("//h.example/a/", "https:x", "https"));
  // A reference naming the same URL under both schemes still resolves.
  EXPECT_EQ("https://x.example/a", Resolve("/a/p.html", "https://x.example/a"));
}

// A path base is the decoded request path: a '\' in it is a byte of a
// segment, not a '/', and a space or control byte is kept, not trimmed.
TEST(UrlUtilTest, ResolveUrlReadsAPathBaseAsWritten) {
  EXPECT_EQ("/a%5Cb/s.css", Resolve("/a\\b/p.html", "s.css", "https"));
  EXPECT_EQ("/a%20b/s.css", Resolve("/a b/p.html", "s.css", "https"));
  EXPECT_EQ("/a%09b%20/s.css", Resolve("/a\tb /p.html", "s.css", "https"));
  // Control: a '\\' in the reference is a '/'.
  EXPECT_EQ("/a/b/s.css", Resolve("/a/p.html", "b\\s.css", "https"));
}

// A path on the base's host that starts with "//" is written "/.//", never
// "//", which would name a host.
TEST(UrlUtilTest, ResolveUrlPathStartingWithTwoSlashes) {
  EXPECT_EQ("/.//x/y.js", Resolve("/a/", "/.//x/y.js"));
  EXPECT_EQ("/.//x/y.js", Resolve("/a/", "..//x/y.js"));
  EXPECT_EQ("/.//x/y.js", Resolve("/.//x/", "y.js"));
  EXPECT_EQ("https://h//x/y.js", Resolve("https://h/a/", "..//x/y.js"));
}

// A path without its leading '/' is no base URL.
TEST(UrlUtilTest, ResolveUrlRootlessBase) {
  EXPECT_EQ("<none>", Resolve("a/", "../b"));
  EXPECT_EQ("<none>", Resolve("a/b/", "../c"));
  EXPECT_EQ("<none>", Resolve("", "./a.css"));
}

// Browsers: "a.js?cb=http://x" under http://example.com/a/ is
// http://example.com/a/a.js?cb=http://x, and "/p?u=https://y" is
// http://example.com/p?u=https://y.
TEST(UrlUtilTest, ResolveUrlReferenceWithALaterSchemeIsRelative) {
  EXPECT_EQ("http://example.com/a/a.js?cb=http://x",
            Resolve("http://example.com/a/", "a.js?cb=http://x"));
  EXPECT_EQ("/a/a.js?cb=http://x", Resolve("/a/", "a.js?cb=http://x"));
  EXPECT_EQ("/p?u=https://y", Resolve("/a/", "/p?u=https://y"));
  // Control: an absolute URL is the URL it names.
  EXPECT_EQ("http://x.example/a.js",
            Resolve("http://example.com/a/", "http://x.example/a.js"));
  EXPECT_EQ("data:text/css,a", Resolve("/a/", "data:text/css,a"));
}

// Browsers read '\' as '/' in http(s) URLs: "/\other.example/a.js" is
// http://other.example/a.js, and "..\other\x.js" under /a/b/ is
// /a/other/x.js. In the query and the fragment it is itself.
TEST(UrlUtilTest, ResolveUrlReadsBackslashAsSlash) {
  EXPECT_EQ("//other.example/a.js", Resolve("/a/b/", "/\\other.example/a.js"));
  EXPECT_EQ("http://other.example/a.js",
            Resolve("http://example.com/a/", "\\\\other.example\\a.js"));
  EXPECT_EQ("/a/other/x.js", Resolve("/a/b/", "..\\other\\x.js"));
  EXPECT_EQ("http://other.example/a.js",
            Resolve("/a/", "http:\\\\other.example\\a.js"));
  EXPECT_EQ("/a/a.js?x=\\y", Resolve("/a/", "a.js?x=\\y"));
  EXPECT_EQ("/a/a.js#\\y", Resolve("/a/", "a.js#\\y"));
  // Not in a URL whose scheme is not special.
  EXPECT_EQ("x-custom:\\a", Resolve("/a/", "x-custom:\\a"));
  // Control.
  EXPECT_EQ("/a/b/x.js", Resolve("/a/b/", "x.js"));
}

// Browsers remove every tab, LF and CR, and strip leading and trailing C0
// controls and spaces: " /x/" is /x/, "a\t.js" is a.js.
TEST(UrlUtilTest, ResolveUrlRemovesTabsNewlinesAndSurroundingSpace) {
  EXPECT_EQ("/x/", Resolve("/a/", " /x/"));
  EXPECT_EQ("/a/a.js", Resolve("/a/", "a\t.js"));
  EXPECT_EQ("/x/a.js", Resolve("/a/", "\n/x/a\r.js \x01"));
  EXPECT_EQ("/a/", Resolve("/a/", " \t "));
  EXPECT_EQ("/a/a.js", Resolve("/a/", std::string("\0a.js\x1f", 6)));
  // A space inside the reference is percent-encoded, as browsers send it.
  EXPECT_EQ("/a/a%20b.js", Resolve("/a/", "a b.js"));
}

// Browsers: "x/.." under /a/b/ is /a/b/, "x/." is /a/b/x/, and a query keeps
// its "/../".
TEST(UrlUtilTest, ResolveUrlDotSegmentsInThePathOnly) {
  EXPECT_EQ("/a/b/", Resolve("/a/b/", "x/.."));
  EXPECT_EQ("/a/b/x/", Resolve("/a/b/", "x/."));
  EXPECT_EQ("/a/a.js?p=/x/../y", Resolve("/a/", "a.js?p=/x/../y"));
  EXPECT_EQ("http://example.com/c",
            Resolve("http://example.com/a/b/", "../../../../c"));
}

// Browsers remove dot segments from every special URL's path, including
// root-relative and absolute ones, and read "%2e" as ".": "/x/../y.js" and
// "https://h/x/%2e%2E/y.js" fetch /y.js.
TEST(UrlUtilTest, ResolveUrlRemovesDotSegmentsAsTheUrlParserDoes) {
  EXPECT_EQ("/y.js", Resolve("/a/", "/x/../y.js"));
  EXPECT_EQ("https://h/y.js", Resolve("/a/", "https://h/x/../y.js"));
  EXPECT_EQ("//h/y.js", Resolve("/a/", "//h/x/./../y.js"));
  for (const char* dots : {".%2e", "%2e.", "%2E%2e", ".."}) {
    EXPECT_EQ("https://h/y.js",
              Resolve("/a/", std::string("https://h/x/") + dots + "/y.js"))
        << dots;
  }
  EXPECT_EQ("/a/y.js", Resolve("/", "/a/%2E/y.js"));
  EXPECT_EQ("/a/", Resolve("/", "/a/b/%2e%2e"));
  // The query and fragment are kept as they are.
  EXPECT_EQ("/y.js?p=/a/../b#/c/../d",
            Resolve("/", "/x/../y.js?p=/a/../b#/c/../d"));
  // Controls: no dot segments, and segments that only contain dots.
  EXPECT_EQ("https://h/x/y.js", Resolve("/", "https://h/x/y.js"));
  EXPECT_EQ("/a/.../b%2e/.x", Resolve("/", "/a/.../b%2e/.x"));
  // Not in a URL without a path to walk (data:, javascript:).
  EXPECT_EQ("data:text/css,/a/../b", Resolve("/", "data:text/css,/a/../b"));
}

// The host as browsers send it: lowercased, IDNA-encoded, the scheme's
// default port dropped. A URL with a host browsers cannot parse resolves to
// nothing.
TEST(UrlUtilTest, ResolveUrlHostAsBrowsersSerializeIt) {
  EXPECT_EQ("https://cdn.example.com/X.css",
            Resolve("/", "HTTPS://CDN.Example.COM:443/X.css"));
  EXPECT_EQ("https://xn--bcher-kva.de/x", Resolve("/",
                                                  "https://b\xC3\xBC"
                                                  "cher.de/x"));
  EXPECT_EQ("http://example.com:8080/",
            Resolve("/", "http://example.com:8080"));
  EXPECT_EQ("<none>", Resolve("/", "http://exa mple.com/"));
  EXPECT_EQ("<none>", Resolve("/", "https://[::1"));
  EXPECT_EQ("<none>", Resolve("http://exa mple.com/", "a.css"));
}

// Bytes a URL may not hold are percent-encoded as browsers send them: in the
// path a space, '"', '<', '>', '`', '{', '}' and '^', in the query a space,
// '"', '<', '>' and '\''.
TEST(UrlUtilTest, ResolveUrlPercentEncodesAsBrowsersDo) {
  EXPECT_EQ("/a/x%7By%7D%60%5E%22%3C%3E.js", Resolve("/a/", "x{y}`^\"<>.js"));
  EXPECT_EQ("/a/a.css?q=a%20b%27%22%3C%3E", Resolve("/a/", "a.css?q=a b'\"<>"));
  EXPECT_EQ("/a/m%C3%BC.js", Resolve("/a/", "m\xC3\xBC.js"));
  // Already encoded: kept as it is.
  EXPECT_EQ("/a/m%C3%BC.js", Resolve("/a/", "m%C3%BC.js"));
}

// A query-only reference keeps the base's file name; a fragment-only one its
// query too.
TEST(UrlUtilTest, ResolveUrlQueryAndFragmentOnly) {
  EXPECT_EQ("/a/p.html?v=2", Resolve("/a/p.html?q#f", "?v=2"));
  EXPECT_EQ("/a/p.html?q#g", Resolve("/a/p.html?q#f", "#g"));
  EXPECT_EQ("https://h/a/p.html?v=2", Resolve("https://h/a/p.html?q", "?v=2"));
}

// The per-thread cache of parsed bases is bounded in bytes: many long
// distinct bases never grow it past about 1 MB, and a base longer than 8 KB
// is not kept at all.
TEST(UrlUtilTest, BaseCacheIsBoundedInBytes) {
  for (int i = 0; i < 600; ++i) {
    const std::string base =
        "/" + std::string(4000, 'd') + std::to_string(i) + "/p.html";
    ASSERT_EQ("/" + std::string(4000, 'd') + std::to_string(i) + "/a.css",
              Resolve(base, "a.css", "https"));
    EXPECT_LE(UrlBaseCacheBytesForTest(),
              size_t{1024 * 1024 + 4 * 2 * 8 * 1024});
  }
  const std::string huge = "/" + std::string(9000, 'h') + "/p.html";
  Resolve(huge, "a.css", "https");
  const size_t before = UrlBaseCacheBytesForTest();
  EXPECT_EQ("/" + std::string(9000, 'h') + "/a.css",
            Resolve(huge, "a.css", "https"));
  EXPECT_LE(UrlBaseCacheBytesForTest(), before);
}

// One pass over the path: 1 MB of "../" and of "./" resolves in the normal
// test time.
TEST(UrlUtilTest, ResolveUrlDotSegmentsInLinearTime) {
  std::string dotdot;
  while (dotdot.size() < 1024 * 1024) dotdot += "../";
  EXPECT_EQ("/x.js", Resolve("/a/b/", dotdot + "x.js"));
  std::string dot;
  while (dot.size() < 1024 * 1024) dot += "./";
  EXPECT_EQ("/a/b/x.js", Resolve("/a/b/", dot + "x.js"));
  std::string deep;
  while (deep.size() < 512 * 1024) deep += "d/";
  EXPECT_EQ("/a/b/x.js", Resolve("/a/b/", deep + dotdot + "../a/b/x.js"));
}

// =============================================================================
// UrlHostname tests
// =============================================================================

TEST(UrlUtilTest, UrlHostnameHttp) {
  EXPECT_EQ("example.com", UrlHostname("http://example.com/path"));
  EXPECT_EQ("example.com", UrlHostname("http://example.com/"));
  EXPECT_EQ("example.com", UrlHostname("http://example.com"));
}

TEST(UrlUtilTest, UrlHostnameHttps) {
  EXPECT_EQ("cdn.example.com",
            UrlHostname("https://cdn.example.com/style.css"));
}

TEST(UrlUtilTest, UrlHostnameWithPort) {
  EXPECT_EQ("example.com:8080", UrlHostname("http://example.com:8080/path"));
}

TEST(UrlUtilTest, UrlHostnameStripsUserinfo) {
  EXPECT_EQ("example.com", UrlHostname("http://user@example.com/path"));
  EXPECT_EQ("example.com:8080",
            UrlHostname("http://user:pass@example.com:8080/path"));
}

TEST(UrlUtilTest, UrlHostnameRelative) {
  EXPECT_EQ("", UrlHostname("/css/style.css"));
  EXPECT_EQ("", UrlHostname("style.css"));
  EXPECT_EQ("", UrlHostname(""));
}

TEST(UrlUtilTest, UrlHostnameSchemeRelative) {
  // Not an absolute URL: a protocol-relative one has no scheme, so UrlHostname
  // empty. Callers needing scheme-relative support must handle this separately.
  EXPECT_EQ("", UrlHostname("//cdn.example.com/path"));
}

TEST(UrlUtilTest, UrlHostnameWithQueryString) {
  EXPECT_EQ("example.com", UrlHostname("http://example.com/path?q=1&r=2"));
}

TEST(UrlUtilTest, UrlHostnameWithFragment) {
  EXPECT_EQ("example.com", UrlHostname("http://example.com/path#section"));
}

TEST(UrlUtilTest, UrlHostnameWithPortAndQuery) {
  EXPECT_EQ("example.com:8080",
            UrlHostname("http://example.com:8080/path?q=1"));
}

TEST(UrlUtilTest, UrlHostnameWithoutPath) {
  EXPECT_EQ("example.com", UrlHostname("http://example.com"));
}

TEST(UrlUtilTest, UrlHostnameJustScheme) {
  EXPECT_EQ("", UrlHostname("http://"));
}

TEST(UrlUtilTest, UrlHostnameIgnoresAtInPath) {
  // @ in the path component should not be treated as userinfo separator.
  EXPECT_EQ("example.com", UrlHostname("http://example.com/user@domain"));
  EXPECT_EQ("example.com",
            UrlHostname("http://example.com/path?email=user@host"));
}

TEST(UrlUtilTest, UrlHostnameAsBrowsersSerializeIt) {
  EXPECT_EQ("example.com", UrlHostname("HTTP://Example.COM/p"));
  EXPECT_EQ("example.com", UrlHostname("https://example.com:443/p"));
  EXPECT_EQ("example.com", UrlHostname("http://example.com:80/p"));
  EXPECT_EQ("example.com:443", UrlHostname("http://example.com:443/p"));
  EXPECT_EQ("", UrlHostname("http://exa mple.com/"));
  EXPECT_EQ("", UrlHostname("data:text/css,a"));
}

TEST(UrlUtilTest, UrlHostnameNeedsTheSchemeAtTheStart) {
  // Browsers fetch both from the page's host.
  EXPECT_EQ("", UrlHostname("/p?u=https://y/z"));
  EXPECT_EQ("", UrlHostname("a.js?cb=http://x"));
  // Control.
  EXPECT_EQ("y", UrlHostname("https://y/z"));
}

// IPv4 and IPv6 hosts are written in their one canonical form, after IDNA
// mapping and percent-decoding, so any host comparison sees one spelling.
TEST(UrlUtilTest, IpHostsCanonicalize) {
  // The ideographic full stop (U+3002) is split from the digits after it,
  // which would otherwise extend its hex escape.
  const std::string ideographic = std::string("http://127\xE3\x80\x82") +
                                  "0\xE3\x80\x82" + "0\xE3\x80\x82" + "1/";
  for (const std::string& url : std::vector<std::string>{
           "http://0x7f.1/", "http://2130706433/", "http://0177.0.0.1/",
           "http://127.1/",
           "http://\xEF\xBC\x91\xEF\xBC\x92\xEF\xBC\x97.0.0.1/", ideographic,
           "http://%31%32%37.0.0.1/"}) {
    EXPECT_EQ("127.0.0.1", UrlHostname(url)) << url;
    EXPECT_EQ("http://127.0.0.1/a.js", Resolve(url, "a.js")) << url;
  }
  EXPECT_EQ("[::1]", UrlHostname("http://[0:0::1]/"));
  EXPECT_EQ("[::ffff:7f00:1]", UrlHostname("http://[::ffff:127.0.0.1]/"));
}

// A host with a forbidden code point, or one that IDNA refuses, is no URL:
// nothing resolves to it, so nothing fetches it.
TEST(UrlUtilTest, InvalidHostsResolveToNothing) {
  const std::string zero_width =
      std::string("http://\xE2\x80\x8B") + "a.com\xEF\xBF\xBD/";
  for (const std::string& reference : std::vector<std::string>{
           "http://exa mple.com/", "http://a<b/", "http://a%00b/",
           "http://a^b/", "http://[::1/", zero_width, "http://0x100000000/"}) {
    EXPECT_EQ("<none>", Resolve("/a/", reference)) << reference;
    EXPECT_EQ("<none>", Resolve("https://example.com/", reference))
        << reference;
    EXPECT_EQ("", UrlHostname(reference)) << reference;
    EXPECT_EQ("", UrlOrigin(reference)) << reference;
  }
}

// What the URL parser leaves raw in a result, for any caller that writes one
// into markup: in the path and query '"', '<', '>' are always
// percent-encoded, '`' in the path; '\'' and '|' stay raw. A host keeps '"',
// '`', '\'' and '{' raw and refuses '<', '>' and '|'. A writer escapes what
// stays raw.
TEST(UrlUtilTest, WhatResultsKeepRawForMarkupWriters) {
  EXPECT_EQ("/a/%22%3C%3E%60'|.css?x=%22%3C%3E`%27|",
            Resolve("/a/", "\"<>`'|.css?x=\"<>`'|"));
  for (const char* host :
       {"http://a\"b/", "http://a`b/", "http://a'b/", "http://a{b/"}) {
    EXPECT_EQ(std::string(host), Resolve("/", host)) << host;
  }
  for (const char* host : {"http://a<b/", "http://a>b/", "http://a|b/"}) {
    EXPECT_EQ("<none>", Resolve("/", host)) << host;
  }
}

// =============================================================================
// UrlScheme, UrlOrigin
// =============================================================================

TEST(UrlUtilTest, UrlSchemeOnlyAtTheStart) {
  EXPECT_EQ("https", UrlScheme("https://x.example/"));
  EXPECT_EQ("https", UrlScheme("HTTPS://x.example/"));
  EXPECT_EQ("data", UrlScheme("data:text/css,x"));
  EXPECT_EQ("mailto", UrlScheme("mailto:a@example.com"));
  EXPECT_EQ("a+b-c.d", UrlScheme("a+b-c.d:x"));
  // A "://" after a path or query character is not a scheme.
  for (const char* url : {"a.js?cb=http://x", "/p?u=https://y", "a/b:c", "1a:x",
                          "", ":x", "//host/x", "a.js#http://x"}) {
    EXPECT_EQ("", UrlScheme(url)) << url;
  }
}

TEST(UrlUtilTest, UrlOrigin) {
  EXPECT_EQ("https://cdn.example.com",
            UrlOrigin("HTTPS://CDN.example.com:443/a.js?x"));
  EXPECT_EQ("http://cdn.example.com:8080",
            UrlOrigin("http://cdn.example.com:8080"));
  // The query is not part of the host.
  EXPECT_EQ("https://cdn.example.com",
            UrlOrigin("https://cdn.example.com?x/y"));
  EXPECT_EQ("https://cdn.example.com",
            UrlOrigin("https:\\\\cdn.example.com\\a.js"));
  for (const char* url : {"/a.js", "//cdn.example.com/a.js", "data:text/css,x",
                          "mailto:a@example.com", "a.js?u=https://x/", ""}) {
    EXPECT_EQ("", UrlOrigin(url)) << url;
  }
}

// =============================================================================
// UrlReferenceIsEmpty, UrlReferenceIsDocumentOnly
// =============================================================================

TEST(UrlUtilTest, UrlReferenceIsEmpty) {
  for (const char* reference : {"", " ", " \t\n ", "\x01"}) {
    EXPECT_TRUE(UrlReferenceIsEmpty(reference)) << reference;
  }
  for (const char* reference :
       {"?", "#", ".", "a", "?a", "/d/a?a", "https://a.base.invalid/d/a?a"}) {
    EXPECT_FALSE(UrlReferenceIsEmpty(reference)) << reference;
  }
}

TEST(UrlUtilTest, UrlReferenceIsDocumentOnly) {
  for (const char* reference :
       {"", " ", "?", "#", "?v=2", "#top", " \n#x", "\t?a=1#b"}) {
    EXPECT_TRUE(UrlReferenceIsDocumentOnly(reference)) << reference;
  }
  for (const char* reference :
       {".", "a", "./", "a?x", "/d/a", "/d/b", "//a.base.invalid/d/a",
        "https://x/", "http://exa mple.com/"}) {
    EXPECT_FALSE(UrlReferenceIsDocumentOnly(reference)) << reference;
  }
}

// "http:" (with or without a query) names the document on an http page,
// as "https:" does on an https one; the page's scheme is not known here, so
// either counts.
TEST(UrlUtilTest, SchemeOnlyReferencesNameTheDocument) {
  for (const char* reference : {"http:", "https:", "http:?x", "HTTPS:#f"}) {
    EXPECT_TRUE(UrlReferenceIsDocumentOnly(reference)) << reference;
  }
  EXPECT_TRUE(UrlReferenceIsEmpty("http:"));
  EXPECT_TRUE(UrlReferenceIsEmpty("https:"));
  EXPECT_FALSE(UrlReferenceIsEmpty("http:?x"));
  for (const char* reference : {"http:a", "ftp:", "http:/", "http:x?y"}) {
    EXPECT_FALSE(UrlReferenceIsDocumentOnly(reference)) << reference;
  }
}

// =============================================================================
// PercentEncodeNonAscii, PercentEncodeQuery
// =============================================================================

TEST(UrlUtilTest, PercentEncodeNonAscii) {
  EXPECT_EQ("/%D0%B1%D0%BB/", PercentEncodeNonAscii("/\xD0\xB1\xD0\xBB/"));
  // ASCII, controls and '%' included, is kept.
  EXPECT_EQ("/a b\t%41\x7F", PercentEncodeNonAscii("/a b\t%41\x7F"));
}

TEST(UrlUtilTest, PercentEncodeQuery) {
  EXPECT_EQ("a=%20%22%23%3C%3E%27%7F%C3%BC&b=%41\\",
            PercentEncodeQuery("a= \"#<>'\x7F\xC3\xBC&b=%41\\"));
}

}  // namespace
}  // namespace pagespeed
