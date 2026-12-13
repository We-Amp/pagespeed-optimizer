// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Tests for the key URL of a request target (src/nginx/request_path_gate.h):
// the decoded path and the query as sent, or no key when the target does not
// stand for exactly one.
//
// The module wiring (the key comes from r->unparsed_uri, which survives
// internal redirects; a request that is not rewritten must key to r->uri and
// r->args) is covered by t/304-ambiguous-path-skip.t and
// t/305-rewritten-request-key.t.

#include "src/nginx/request_path_gate.h"

#include <optional>
#include <string>
#include <string_view>

#include "gtest/gtest.h"
#include "lib/classify/url_normalizer.h"

namespace pagespeed {
namespace {

using std::string_literals::operator""s;

std::optional<std::string> Key(std::string_view raw) {
  return RequestTargetKeyUrl(raw, /*merge_slashes=*/true);
}

std::optional<std::string> KeyNoMerge(std::string_view raw) {
  return RequestTargetKeyUrl(raw, /*merge_slashes=*/false);
}

TEST(RequestTargetKeyUrlTest, OrdinaryTargetsKeyAsSent) {
  EXPECT_EQ("/", Key("/"));
  EXPECT_EQ("/app.js", Key("/app.js"));
  EXPECT_EQ("/app.js?v=1", Key("/app.js?v=1"));
  EXPECT_EQ("/dir/", Key("/dir/"));
  EXPECT_EQ("/a/.b/c..d", Key("/a/.b/c..d"));
}

TEST(RequestTargetKeyUrlTest, EmptyQueryAddsNoQuestionMark) {
  // nginx leaves r->args empty for "/p?", and the key has no '?'.
  EXPECT_EQ("/p", Key("/p?"));
}

TEST(RequestTargetKeyUrlTest, QueryIsKeptAsSent) {
  // Apart from a raw '#', the query is not inspected: its escapes are left
  // as sent for NormalizeCacheUrl.
  EXPECT_EQ("/app.js?x=%2F..%2F&y=%23", Key("/app.js?x=%2F..%2F&y=%23"));
  EXPECT_EQ("/app.js?x=%61&p=/a//b", Key("/app.js?x=%61&p=/a//b"));
  EXPECT_EQ("/a?b?c", Key("/a?b?c"));
}

TEST(RequestTargetKeyUrlTest, EscapedSpaceAndUtf8AreDecoded) {
  EXPECT_EQ("/a b.css", Key("/a%20b.css"));
  EXPECT_EQ("/m\xC3\xBC.css", Key("/m%C3%BC.css"));
  EXPECT_EQ("/\xFF.css", Key("/%FF.css"));
}

TEST(RequestTargetKeyUrlTest, BrowserEscapedBytesAreDecoded) {
  // A browser always sends these escaped in a path; that spelling gets the
  // key and the raw byte gets none, so the two never share one.
  EXPECT_EQ("/a\"b<c>d`e{f}", Key("/a%22b%3Cc%3Ed%60e%7Bf%7D"));
  for (std::string_view raw :
       {"/a\"b", "/a<b", "/a>b", "/a`b", "/a{b", "/a}b"}) {
    EXPECT_EQ(std::nullopt, Key(raw)) << raw;
  }
  // Lowercase hex is still refused.
  EXPECT_EQ(std::nullopt, Key("/a%3cb"));
}

TEST(RequestTargetKeyUrlTest, SpaceAndControlBytesHaveNoKey) {
  EXPECT_EQ(std::nullopt, Key("/a b"));
  EXPECT_EQ(std::nullopt, Key("/a?x= ps-rewritten=/b"));
  EXPECT_EQ(std::nullopt, Key("/a\tb"));
  EXPECT_EQ(std::nullopt, Key("/a?\x7F"));
}

TEST(RequestTargetKeyUrlTest, EscapedPrintableAsciiHasNoKey) {
  // The decoded key would also be the key of the target spelled without the
  // escape (or with another one), which an origin may route apart.
  for (std::string_view raw :
       {"/c/%61pp.css", "/a%41.css", "/a%27b", "/a%5Bb", "/a%7Cb", "/a%3Bb",
        "/a%2Bb", "/a%5Cb", "/a%7Eb", "/a%21b", "/a%2Fb.css", "/a%3Fb.css",
        "/a%23b.css", "/a%25b.css", "/a%2541.css", "/%2E%2E/x"}) {
    EXPECT_EQ(std::nullopt, Key(raw)) << raw;
  }
}

TEST(RequestTargetKeyUrlTest, EscapedControlBytesHaveNoKey) {
  EXPECT_EQ(std::nullopt, Key("/a%00b"));
  EXPECT_EQ(std::nullopt, Key("/a%01b"));
  EXPECT_EQ(std::nullopt, Key("/a%7Fb"));
}

TEST(RequestTargetKeyUrlTest, LowercaseHexHasNoKey) {
  // The key spells escapes in uppercase, so the lowercase spelling would
  // share it with the uppercase one.
  EXPECT_EQ(std::nullopt, Key("/m%c3%bc.css"));
  EXPECT_EQ(std::nullopt, Key("/m%C3%bC.css"));
}

TEST(RequestTargetKeyUrlTest, MalformedEscapeHasNoKey) {
  EXPECT_EQ(std::nullopt, Key("/a.css%"));
  EXPECT_EQ(std::nullopt, Key("/a.css%4"));
  EXPECT_EQ(std::nullopt, Key("/a%zz.css"));
  EXPECT_EQ(std::nullopt, Key("/a%G1.css"));
}

TEST(RequestTargetKeyUrlTest, RawHashAnywhereHasNoKey) {
  // nginx ends the path, or the query, at a raw '#'; a proxied request
  // carries the rest on.
  EXPECT_EQ(std::nullopt, Key("/app.js#x"));
  EXPECT_EQ(std::nullopt, Key("/p?a=1#evil"));
  EXPECT_EQ(std::nullopt, Key("/p?#"));
}

TEST(RequestTargetKeyUrlTest, DotSegmentsHaveNoKey) {
  for (std::string_view raw : {"/spa/zz/../app.js", "/spa/./app.js", "/..",
                               "/a/..", "/a/.", "/./a", "/a/./?q"}) {
    EXPECT_EQ(std::nullopt, Key(raw)) << raw;
    EXPECT_EQ(std::nullopt, KeyNoMerge(raw)) << raw;
  }
}

TEST(RequestTargetKeyUrlTest, EmptySegmentsFollowMergeSlashes) {
  EXPECT_EQ(std::nullopt, Key("//spa/app.js"));
  EXPECT_EQ(std::nullopt, Key("/spa//app.js"));
  EXPECT_EQ(std::nullopt, Key("/spa//"));
  // nginx keeps them without merge_slashes, and so does the key.
  EXPECT_EQ("//spa/app.js", KeyNoMerge("//spa/app.js"));
  EXPECT_EQ("/spa//app.js?q", KeyNoMerge("/spa//app.js?q"));
  // An escaped slash has no key either way.
  EXPECT_EQ(std::nullopt, KeyNoMerge("/a/%2Fb.css"));
}

TEST(RequestTargetKeyUrlTest, TargetNotStartingWithSlashHasNoKey) {
  EXPECT_EQ(std::nullopt, Key(""));
  EXPECT_EQ(std::nullopt, Key("?x=1"));
  EXPECT_EQ(std::nullopt, Key("*"));
}

TEST(RequestTargetKeyUrlTest, DecodedBytesAreKeptAsBytes) {
  EXPECT_EQ("/a\x80"s + "b", Key("/a%80b"));
}

TEST(RewrittenRequestKeyUrlTest, AddsTheRewrittenTargetAsAParameter) {
  EXPECT_EQ("/l/x.css? ps-rewritten=/de/x.css",
            RewrittenRequestKeyUrl("/l/x.css", "/de/x.css", ""));
  EXPECT_EQ("/l/x.css?v=1& ps-rewritten=/index.php%3Fv%3D1",
            RewrittenRequestKeyUrl("/l/x.css?v=1", "/index.php", "v=1"));
  // Every byte other than an unreserved character or '/' is escaped, in
  // uppercase hex.
  EXPECT_EQ("/a? ps-rewritten=/m%C3%BC%20x%26y%25",
            RewrittenRequestKeyUrl("/a", "/m\xC3\xBC x&y%", ""));
}

TEST(RewrittenRequestKeyUrlTest, DiffersPerRewrittenTargetAndFromTheClientKey) {
  const std::string de = RewrittenRequestKeyUrl("/l/x.css", "/de/x.css", "");
  const std::string en = RewrittenRequestKeyUrl("/l/x.css", "/en/x.css", "");
  EXPECT_NE(de, en);
  EXPECT_NE("/l/x.css", de);
  EXPECT_NE(RewrittenRequestKeyUrl("/l/x.css", "/a", "b=1"),
            RewrittenRequestKeyUrl("/l/x.css", "/a", "b=2"));
}

TEST(RewrittenRequestKeyUrlTest, SurvivesCacheUrlNormalization) {
  // The module and the worker both normalize the key URL; the parameter must
  // come through unchanged, and normalizing twice changes nothing.
  const UrlNormalizationConfig config;
  const std::string key =
      RewrittenRequestKeyUrl("/l/x.css?b=2&a=1", "/index.php", "q=%2F");
  const std::string once = NormalizeCacheUrl(key, config);
  EXPECT_NE(std::string::npos,
            once.find(" ps-rewritten=/index.php%3Fq%3D%252F"));
  EXPECT_EQ(once, NormalizeCacheUrl(once, config));
}

TEST(RewrittenRequestKeyUrlTest, QueryStripRuleDropsTheParameter) {
  // With a query-strip rule for the extension the parameter is dropped; the
  // module then keeps the request out of the cache.
  UrlNormalizationConfig config;
  config.strip_query_extensions.insert(".css");
  const std::string key = RewrittenRequestKeyUrl("/l/x.css", "/de/x.css", "");
  EXPECT_EQ(std::string::npos,
            NormalizeCacheUrl(key, config).find(kRewrittenKeyParam));
}

}  // namespace
}  // namespace pagespeed
