// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "lib/classify/url_normalizer.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"

namespace pagespeed {
namespace {

// ---------------------------------------------------------------------------
// ExtractLowercaseExtension
// ---------------------------------------------------------------------------

TEST(ExtractLowercaseExtensionTest, BasicJpg) {
  EXPECT_EQ(ExtractLowercaseExtension("/img/photo.jpg"), ".jpg");
}

TEST(ExtractLowercaseExtensionTest, UppercaseJpg) {
  EXPECT_EQ(ExtractLowercaseExtension("/img/photo.JPG"), ".jpg");
}

TEST(ExtractLowercaseExtensionTest, MixedCaseExtension) {
  EXPECT_EQ(ExtractLowercaseExtension("/img/photo.JpG"), ".jpg");
}

TEST(ExtractLowercaseExtensionTest, DotInDirectoryNotExtension) {
  EXPECT_EQ(ExtractLowercaseExtension("/path.d/file"), "");
}

TEST(ExtractLowercaseExtensionTest, NoExtension) {
  EXPECT_EQ(ExtractLowercaseExtension("/path"), "");
}

TEST(ExtractLowercaseExtensionTest, TrailingDotOnly) {
  EXPECT_EQ(ExtractLowercaseExtension("/path/file."), "");
}

TEST(ExtractLowercaseExtensionTest, LastDotWins) {
  EXPECT_EQ(ExtractLowercaseExtension("/path/file.tar.gz"), ".gz");
}

TEST(ExtractLowercaseExtensionTest, QueryStripped) {
  EXPECT_EQ(ExtractLowercaseExtension("/img/photo.jpg?v=123"), ".jpg");
}

TEST(ExtractLowercaseExtensionTest, FragmentStripped) {
  EXPECT_EQ(ExtractLowercaseExtension("/img/photo.png#section"), ".png");
}

TEST(ExtractLowercaseExtensionTest, EmptyString) {
  EXPECT_EQ(ExtractLowercaseExtension(""), "");
}

TEST(ExtractLowercaseExtensionTest, NoSlash) {
  EXPECT_EQ(ExtractLowercaseExtension("photo.webp"), ".webp");
}

TEST(ExtractLowercaseExtensionTest, DotFile) {
  EXPECT_EQ(ExtractLowercaseExtension("/path/.htaccess"), ".htaccess");
}

// ---------------------------------------------------------------------------
// ExpandExtensionGroup
// ---------------------------------------------------------------------------

TEST(ExpandExtensionGroupTest, ImagesGroup) {
  auto exts = ExpandExtensionGroup("images");
  EXPECT_EQ(exts.size(), 10u);
  // Verify key members.
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".jpg"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".jpeg"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".png"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".gif"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".webp"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".avif"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".svg"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".ico"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".bmp"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".tiff"), exts.end());
}

TEST(ExpandExtensionGroupTest, StaticGroup) {
  auto exts = ExpandExtensionGroup("static");
  EXPECT_EQ(exts.size(), 6u);
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".css"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".js"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".woff"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".woff2"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".ttf"), exts.end());
  EXPECT_NE(std::find(exts.begin(), exts.end(), ".eot"), exts.end());
}

TEST(ExpandExtensionGroupTest, UnknownGroup) {
  EXPECT_TRUE(ExpandExtensionGroup("unknown").empty());
}

TEST(ExpandExtensionGroupTest, EmptyGroup) {
  EXPECT_TRUE(ExpandExtensionGroup("").empty());
}

TEST(ExpandExtensionGroupTest, CaseSensitive) {
  // "Images" is not "images".
  EXPECT_TRUE(ExpandExtensionGroup("Images").empty());
}

// ---------------------------------------------------------------------------
// NormalizeCacheUrl -- empty config (sorting / dedup / percent-encoding)
// ---------------------------------------------------------------------------

TEST(NormalizeCacheUrlTest, NoQuery) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page", cfg), "/page");
}

TEST(NormalizeCacheUrlTest, NoQueryPercentNormalized) {
  UrlNormalizationConfig cfg;
  // Even without a query string, percent-encoding must be normalized
  // to prevent cache splitting: /p%41ge and /pAge must produce the same key.
  EXPECT_EQ(NormalizeCacheUrl("/p%41ge", cfg), "/pAge");
}

TEST(NormalizeCacheUrlTest, FragmentOnlyNoQuery) {
  UrlNormalizationConfig cfg;
  // Fragment must be stripped even when there is no query string.
  EXPECT_EQ(NormalizeCacheUrl("/page#fragment", cfg), "/page");
}

TEST(NormalizeCacheUrlTest, FragmentOnlyPercentNormalized) {
  UrlNormalizationConfig cfg;
  // Both fragment stripping and percent normalization on the no-query path.
  EXPECT_EQ(NormalizeCacheUrl("/p%41ge#frag", cfg), "/pAge");
}

TEST(NormalizeCacheUrlTest, QuerySorting) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?b=2&a=1", cfg), "/page?a=1&b=2");
}

TEST(NormalizeCacheUrlTest, AlreadySorted) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?a=1&b=2", cfg), "/page?a=1&b=2");
}

TEST(NormalizeCacheUrlTest, DedupExact) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?a=1&a=1", cfg), "/page?a=1");
}

TEST(NormalizeCacheUrlTest, DedupKeyOnly) {
  UrlNormalizationConfig cfg;
  // Key-only params (no '=') should be deduplicated.
  EXPECT_EQ(NormalizeCacheUrl("/page?debug&debug", cfg), "/page?debug");
}

TEST(NormalizeCacheUrlTest, KeepDistinctValues) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?a=1&a=2", cfg), "/page?a=1&a=2");
}

TEST(NormalizeCacheUrlTest, EmptyQueryStripped) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?", cfg), "/page");
}

TEST(NormalizeCacheUrlTest, EmptyParamsStripped) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?&", cfg), "/page");
}

TEST(NormalizeCacheUrlTest, PercentUnreservedDecoded) {
  UrlNormalizationConfig cfg;
  // %41 = 'A', which is unreserved.
  EXPECT_EQ(NormalizeCacheUrl("/p%41ge?k%41=v%41", cfg), "/pAge?kA=vA");
}

TEST(NormalizeCacheUrlTest, PercentReservedPreserved) {
  UrlNormalizationConfig cfg;
  // %2F = '/', which is reserved.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%2F", cfg), "/page?k=%2F");
}

TEST(NormalizeCacheUrlTest, PercentLowercaseToUpper) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%2f", cfg), "/page?k=%2F");
}

TEST(NormalizeCacheUrlTest, FragmentStripped) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?a=1#frag", cfg), "/page?a=1");
}

TEST(NormalizeCacheUrlTest, FragmentBeforeQueryMalformed) {
  UrlNormalizationConfig cfg;
  // Fragment appears before query: everything after '#' is stripped first,
  // leaving no query string.
  EXPECT_EQ(NormalizeCacheUrl("/page#frag?a=1", cfg), "/page");
}

TEST(NormalizeCacheUrlTest, KeyOnlyParam) {
  UrlNormalizationConfig cfg;
  // Key-only params sorted, no '=' appended.
  EXPECT_EQ(NormalizeCacheUrl("/page?foo&bar", cfg), "/page?bar&foo");
}

TEST(NormalizeCacheUrlTest, MixedKeyOnlyAndKeyValue) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?foo&bar=1", cfg), "/page?bar=1&foo");
}

TEST(NormalizeCacheUrlTest, PlusPreserved) {
  UrlNormalizationConfig cfg;
  // '+' is NOT decoded to space; it is preserved literally.
  EXPECT_EQ(NormalizeCacheUrl("/page?q=hello+world", cfg),
            "/page?q=hello+world");
}

TEST(NormalizeCacheUrlTest, InvalidPercentSequence) {
  UrlNormalizationConfig cfg;
  // %GG is not valid hex, pass through unchanged.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%GG", cfg), "/page?k=%GG");
}

TEST(NormalizeCacheUrlTest, TrailingPercent) {
  UrlNormalizationConfig cfg;
  // Trailing '%' with no following hex digits — passed through.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=val%", cfg), "/page?k=val%");
}

TEST(NormalizeCacheUrlTest, SinglePercentInMiddle) {
  UrlNormalizationConfig cfg;
  // '%' followed by only one char — not enough for a percent-encoded triplet.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=a%2", cfg), "/page?k=a%2");
}

TEST(NormalizeCacheUrlTest, VeryLongUrlSortedCorrectly) {
  UrlNormalizationConfig cfg;
  std::string url = "/page?";
  for (int i = 0; i < 1000; ++i) {
    if (i > 0) url.push_back('&');
    url += "k" + std::to_string(i) + "=v" + std::to_string(i);
  }
  auto result = NormalizeCacheUrl(url, cfg);
  EXPECT_FALSE(result.empty());
  EXPECT_EQ(result.substr(0, 6), "/page?");
  // Verify sorting actually occurred: lexicographic sort puts k0 < k1 < k10.
  // k100 should come before k2 in lexicographic order.
  auto k100_pos = result.find("k100=");
  auto k2_pos = result.find("k2=");
  EXPECT_NE(k100_pos, std::string::npos);
  EXPECT_NE(k2_pos, std::string::npos);
  EXPECT_LT(k100_pos, k2_pos);
}

TEST(NormalizeCacheUrlTest, EmptyKeyEmptyValue) {
  UrlNormalizationConfig cfg;
  // "?=" is a param with empty key and empty value.
  EXPECT_EQ(NormalizeCacheUrl("/page?=", cfg), "/page?=");
}

TEST(NormalizeCacheUrlTest, MultipleAmpersands) {
  UrlNormalizationConfig cfg;
  // Empty params between '&' are skipped.
  EXPECT_EQ(NormalizeCacheUrl("/page?a=1&&b=2", cfg), "/page?a=1&b=2");
}

TEST(NormalizeCacheUrlTest, SortStability) {
  UrlNormalizationConfig cfg;
  // Same key, different values — sorted by value.
  EXPECT_EQ(NormalizeCacheUrl("/page?z=b&z=a", cfg), "/page?z=a&z=b");
}

TEST(NormalizeCacheUrlTest, PercentEncodedTilde) {
  UrlNormalizationConfig cfg;
  // %7E = '~', which is unreserved — should be decoded.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%7E", cfg), "/page?k=~");
}

TEST(NormalizeCacheUrlTest, PercentEncodedSpace) {
  UrlNormalizationConfig cfg;
  // %20 = ' ' (space), which is reserved — stays encoded.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%20", cfg), "/page?k=%20");
}

// ---------------------------------------------------------------------------
// NormalizeCacheUrl -- extension stripping
// ---------------------------------------------------------------------------

TEST(NormalizeCacheUrlTest, ExtensionStripJpg) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_extensions.insert(".jpg");
  EXPECT_EQ(NormalizeCacheUrl("/img/photo.jpg?v=123", cfg), "/img/photo.jpg");
}

TEST(NormalizeCacheUrlTest, ExtensionStripUppercasePath) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_extensions.insert(".jpg");
  // Path has .JPG, ExtractLowercaseExtension lowercases to .jpg → matches.
  // Path itself is preserved as-is (uppercase).
  EXPECT_EQ(NormalizeCacheUrl("/img/photo.JPG?v=123", cfg), "/img/photo.JPG");
}

TEST(NormalizeCacheUrlTest, ExtensionNotInConfig) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_extensions.insert(".jpg");
  // .html is not in the strip set → query preserved.
  EXPECT_EQ(NormalizeCacheUrl("/page.html?a=1", cfg), "/page.html?a=1");
}

TEST(NormalizeCacheUrlTest, ExtensionGroupIntegration) {
  UrlNormalizationConfig cfg;
  // Simulate the worker's ExpandExtensionGroup → insert pipeline.
  for (const auto& ext : ExpandExtensionGroup("images")) {
    cfg.strip_query_extensions.insert(ext);
  }
  EXPECT_EQ(NormalizeCacheUrl("/img/photo.jpg?v=1", cfg), "/img/photo.jpg");
  EXPECT_EQ(NormalizeCacheUrl("/img/bg.png?t=2", cfg), "/img/bg.png");
  EXPECT_EQ(NormalizeCacheUrl("/img/icon.webp?h=abc", cfg), "/img/icon.webp");
  // Non-image: query preserved.
  EXPECT_EQ(NormalizeCacheUrl("/page.html?v=1", cfg), "/page.html?v=1");
}

TEST(NormalizeCacheUrlTest, ExtensionPercentEncodedInPath) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_extensions.insert(".jpg");
  // %4A%50%47 → JPG (unreserved letters decoded), then ExtractLowercaseExtension
  // lowercases to .jpg → matches the strip set.
  EXPECT_EQ(NormalizeCacheUrl("/img/photo.%4A%50%47?v=1", cfg),
            "/img/photo.JPG");
}

TEST(NormalizeCacheUrlTest, ExtensionStripNoQuery) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_extensions.insert(".jpg");
  // No query string → fast path, returned as-is.
  EXPECT_EQ(NormalizeCacheUrl("/img/photo.jpg", cfg), "/img/photo.jpg");
}

TEST(NormalizeCacheUrlTest, ExtensionStripWithFragment) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_extensions.insert(".png");
  EXPECT_EQ(NormalizeCacheUrl("/img/bg.png?v=1#top", cfg), "/img/bg.png");
}

// ---------------------------------------------------------------------------
// NormalizeCacheUrl -- param stripping
// ---------------------------------------------------------------------------

TEST(NormalizeCacheUrlTest, ParamStripUtmSource) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_params.insert("utm_source");
  EXPECT_EQ(NormalizeCacheUrl("/page?a=1&utm_source=google&b=2", cfg),
            "/page?a=1&b=2");
}

TEST(NormalizeCacheUrlTest, ParamStripAll) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_params.insert("utm_source");
  // All params stripped → no query string.
  EXPECT_EQ(NormalizeCacheUrl("/page?utm_source=google", cfg), "/page");
}

TEST(NormalizeCacheUrlTest, ParamStripMultiple) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_params.insert("utm_source");
  cfg.strip_query_params.insert("utm_medium");
  EXPECT_EQ(NormalizeCacheUrl("/page?utm_source=g&keep=1&utm_medium=cpc", cfg),
            "/page?keep=1");
}

TEST(NormalizeCacheUrlTest, ParamStripKeyOnly) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_params.insert("debug");
  // Key-only param stripped.
  EXPECT_EQ(NormalizeCacheUrl("/page?a=1&debug", cfg), "/page?a=1");
}

TEST(NormalizeCacheUrlTest, ParamStripAndSort) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_params.insert("fbclid");
  EXPECT_EQ(NormalizeCacheUrl("/page?z=1&fbclid=abc&a=2", cfg),
            "/page?a=2&z=1");
}

TEST(NormalizeCacheUrlTest, ParamStripIsCaseSensitive) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_params.insert("utm_source");
  // UTM_SOURCE (uppercase) does NOT match utm_source — param preserved.
  EXPECT_EQ(NormalizeCacheUrl("/page?UTM_SOURCE=google", cfg),
            "/page?UTM_SOURCE=google");
}

// ---------------------------------------------------------------------------
// NormalizeCacheUrl -- combined extension + param config
// ---------------------------------------------------------------------------

TEST(NormalizeCacheUrlTest, ExtensionTakesPrecedenceOverParamStrip) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_extensions.insert(".css");
  cfg.strip_query_params.insert("utm_source");
  // Extension matches → entire query stripped (param strip never reached).
  EXPECT_EQ(NormalizeCacheUrl("/style.css?utm_source=x&v=2", cfg),
            "/style.css");
}

TEST(NormalizeCacheUrlTest, ParamStripFallsThrough) {
  UrlNormalizationConfig cfg;
  cfg.strip_query_extensions.insert(".css");
  cfg.strip_query_params.insert("utm_source");
  // Extension does NOT match (.html) → param stripping applies.
  EXPECT_EQ(NormalizeCacheUrl("/page.html?utm_source=x&v=2", cfg),
            "/page.html?v=2");
}

// ---------------------------------------------------------------------------
// NormalizeCacheUrl -- percent-encoding security (Chromium-inspired)
// ---------------------------------------------------------------------------

TEST(NormalizeCacheUrlTest, NullByteStaysEncoded) {
  UrlNormalizationConfig cfg;
  // %00 = NUL, which is NOT unreserved — must stay encoded.
  EXPECT_EQ(NormalizeCacheUrl("/page%00test?a=1", cfg), "/page%00test?a=1");
}

TEST(NormalizeCacheUrlTest, NullByteInQueryStaysEncoded) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?key=val%00ue", cfg), "/page?key=val%00ue");
}

TEST(NormalizeCacheUrlTest, DoubleEncodedPercentNotDoubleDecoded) {
  UrlNormalizationConfig cfg;
  // %25 = '%'. The result '%' should NOT then consume the following '41'.
  // %2541 → first pass decodes %25 to '%' (reserved, stays %25), then '41'
  // is literal. Actually: %25 → '%' is NOT unreserved, so stays as %25.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%2541", cfg), "/page?k=%2541");
}

TEST(NormalizeCacheUrlTest, NestedEscapeSequence) {
  UrlNormalizationConfig cfg;
  // %%41: first '%' + '%4' → invalid hex ('%' not hex digit) → '%' literal.
  // Then %41 → 'A' (unreserved). Result: %A.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%%41", cfg), "/page?k=%A");
}

TEST(NormalizeCacheUrlTest, EncodedDotDecodes) {
  UrlNormalizationConfig cfg;
  // %2E = '.', which IS unreserved per RFC 3986 — decoded to '.'.
  // This is safe because nginx resolves path traversal before we see r->uri.
  EXPECT_EQ(NormalizeCacheUrl("/foo/%2E/bar?a=1", cfg), "/foo/./bar?a=1");
}

TEST(NormalizeCacheUrlTest, EncodedDoubleDotDecodes) {
  UrlNormalizationConfig cfg;
  // %2E%2E decodes to '..' — ensures /foo/../bar and /foo/%2E%2E/bar
  // produce the same cache key (correct normalization).
  EXPECT_EQ(NormalizeCacheUrl("/foo/%2e%2e/bar?a=1", cfg), "/foo/../bar?a=1");
}

TEST(NormalizeCacheUrlTest, EncodedSlashPreserved) {
  UrlNormalizationConfig cfg;
  // %2F = '/', which is reserved — must stay encoded.
  EXPECT_EQ(NormalizeCacheUrl("/foo%2Fbar?a=1", cfg), "/foo%2Fbar?a=1");
}

TEST(NormalizeCacheUrlTest, EncodedQuestionMarkPreserved) {
  UrlNormalizationConfig cfg;
  // %3F = '?', reserved — stays encoded. Must not split the URL again.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%3Fv", cfg), "/page?k=%3Fv");
}

TEST(NormalizeCacheUrlTest, EncodedAmpersandPreserved) {
  UrlNormalizationConfig cfg;
  // %26 = '&', reserved — stays encoded. Must not split params.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=a%26b", cfg), "/page?k=a%26b");
}

TEST(NormalizeCacheUrlTest, EncodedHashPreserved) {
  UrlNormalizationConfig cfg;
  // %23 = '#', reserved — stays encoded. Must not truncate as fragment.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=val%23ue", cfg), "/page?k=val%23ue");
}

// ---------------------------------------------------------------------------
// NormalizeCacheUrl -- query string robustness (Chromium-inspired)
// ---------------------------------------------------------------------------

TEST(NormalizeCacheUrlTest, HashInsideQueryTruncates) {
  UrlNormalizationConfig cfg;
  // Raw '#' inside query acts as fragment delimiter.
  EXPECT_EQ(NormalizeCacheUrl("/page?a=val#ue&b=2", cfg), "/page?a=val");
}

TEST(NormalizeCacheUrlTest, EqualsInValue) {
  UrlNormalizationConfig cfg;
  // Only first '=' splits key from value. "a=b=c" → key="a", value="b=c".
  EXPECT_EQ(NormalizeCacheUrl("/page?a=b=c", cfg), "/page?a=b=c");
}

TEST(NormalizeCacheUrlTest, MultipleEqualsInValue) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?token=a==&z=1", cfg),
            "/page?token=a==&z=1");
}

TEST(NormalizeCacheUrlTest, QueryOnlyNoPath) {
  UrlNormalizationConfig cfg;
  // Edge case: URL is just a query string with no path.
  EXPECT_EQ(NormalizeCacheUrl("?b=2&a=1", cfg), "?a=1&b=2");
}

TEST(NormalizeCacheUrlTest, EmptyUrl) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("", cfg), "");
}

TEST(NormalizeCacheUrlTest, JustQuestionMark) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("?", cfg), "");
}

TEST(NormalizeCacheUrlTest, QuestionMarkInQueryValue) {
  UrlNormalizationConfig cfg;
  // '?' after the first one is part of the query, not a delimiter.
  EXPECT_EQ(NormalizeCacheUrl("/page?q=what?&a=1", cfg), "/page?a=1&q=what?");
}

TEST(NormalizeCacheUrlTest, LargeSingleParamValue) {
  UrlNormalizationConfig cfg;
  // Single param with a very large value — no crash, no excessive allocation.
  std::string big_val(static_cast<size_t>(64) * 1024, 'x');
  std::string url = "/page?k=" + big_val;
  auto result = NormalizeCacheUrl(url, cfg);
  EXPECT_EQ(result, url);
}

// ---------------------------------------------------------------------------
// NormalizeCacheUrl -- hostile input (Chromium-inspired)
// ---------------------------------------------------------------------------

TEST(NormalizeCacheUrlTest, RawNullByteInUrl) {
  UrlNormalizationConfig cfg;
  // Raw NUL byte via string_view — passes through unchanged.
  // std::string is length-aware, so the '?' after NUL is still found.
  std::string url = "/page";
  url.push_back('\0');
  url += "?a=1";
  auto result = NormalizeCacheUrl(url, cfg);
  // The NUL is in the path portion, query still parsed.
  EXPECT_NE(result.find("a=1"), std::string::npos);
  // Path portion preserved (including the NUL byte).
  std::string expected_path = "/page";
  expected_path.push_back('\0');
  EXPECT_EQ(result.substr(0, expected_path.size()), expected_path);
}

TEST(NormalizeCacheUrlTest, RawControlCharsPassThrough) {
  UrlNormalizationConfig cfg;
  // Control characters (\x01, \x7f) pass through — they aren't percent sequences.
  EXPECT_EQ(NormalizeCacheUrl("/page?\x01=\x7f", cfg), "/page?\x01=\x7f");
}

TEST(NormalizeCacheUrlTest, TabAndNewlineInUrl) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("/page?a=1\t&b=2\n", cfg), "/page?a=1\t&b=2\n");
}

TEST(NormalizeCacheUrlTest, AllReservedCharsStayEncoded) {
  UrlNormalizationConfig cfg;
  // All RFC 3986 reserved characters: :/?#[]@!$&'()*+,;=
  // When percent-encoded, they must stay encoded.
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%3A%2F%3F%23%5B%5D%40", cfg),
            "/page?k=%3A%2F%3F%23%5B%5D%40");
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%21%24%26%27%28%29%2A%2B%2C%3B%3D", cfg),
            "/page?k=%21%24%26%27%28%29%2A%2B%2C%3B%3D");
}

TEST(NormalizeCacheUrlTest, AllUnreservedCharsDecoded) {
  UrlNormalizationConfig cfg;
  // Unreserved: A-Z, a-z, 0-9, -, ., _, ~
  // %2D=-, %2E=., %5F=_, %7E=~
  EXPECT_EQ(NormalizeCacheUrl("/page?k=%2D%2E%5F%7E", cfg), "/page?k=-._~");
}

// Scheme+authority stripping: full URLs are reduced to path+query so that
// the purge API (which receives full URLs) matches the path-only keys
// that nginx stores.
TEST(NormalizeCacheUrlTest, FullUrlStripsSchemeAndAuthority) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("https://example.com/page", cfg), "/page");
}

TEST(NormalizeCacheUrlTest, FullUrlWithQuery) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("https://example.com/page?a=1&b=2", cfg),
            "/page?a=1&b=2");
}

TEST(NormalizeCacheUrlTest, FullUrlRootPath) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("https://we-amp.com/", cfg), "/");
}

TEST(NormalizeCacheUrlTest, FullUrlNoPath) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("https://example.com", cfg), "/");
}

TEST(NormalizeCacheUrlTest, FullUrlWithPort) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("http://example.com:8080/path", cfg), "/path");
}

TEST(NormalizeCacheUrlTest, FullUrlWithFragment) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("https://example.com/page#frag", cfg), "/page");
}

TEST(NormalizeCacheUrlTest, FullUrlHttpScheme) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheUrl("http://example.com/path", cfg), "/path");
}

TEST(NormalizeCacheUrlTest, PathOnlyUnchanged) {
  UrlNormalizationConfig cfg;
  // Path-only URLs (from nginx) must pass through unchanged.
  EXPECT_EQ(NormalizeCacheUrl("/path?q=1", cfg), "/path?q=1");
}

TEST(NormalizeCacheUrlTest, FullUrlWithFragmentAndQuery) {
  UrlNormalizationConfig cfg;
  // Fragment must be stripped AFTER scheme stripping, not before.
  EXPECT_EQ(NormalizeCacheUrl("https://example.com/page?q=1#frag", cfg),
            "/page?q=1");
}

TEST(NormalizeCacheUrlTest, PathWithSchemeInQuery) {
  UrlNormalizationConfig cfg;
  // "://" in query string must NOT trigger scheme stripping.
  // The path-only URL passes through with its query intact.
  EXPECT_EQ(NormalizeCacheUrl("/redirect?url=https://other.com/foo", cfg),
            "/redirect?url=https://other.com/foo");
}

TEST(NormalizeCacheUrlTest, FullUrlWithUserinfo) {
  UrlNormalizationConfig cfg;
  // Userinfo in authority is stripped along with scheme+authority.
  EXPECT_EQ(NormalizeCacheUrl("https://user:pass@host.com/path", cfg), "/path");
}

// ---------------------------------------------------------------------------
// NormalizeCacheHostname
// ---------------------------------------------------------------------------

TEST(NormalizeCacheHostnameTest, EmptyConfig) {
  UrlNormalizationConfig cfg;
  // Delegates to NormalizeHostname: lowercase, strip trailing dot, strip :80.
  EXPECT_EQ(NormalizeCacheHostname("WWW.Example.COM.:80", cfg),
            "www.example.com");
}

TEST(NormalizeCacheHostnameTest, WithAlias) {
  UrlNormalizationConfig cfg;
  cfg.host_aliases["www.example.com"] = "example.com";
  EXPECT_EQ(NormalizeCacheHostname("www.example.com", cfg), "example.com");
}

TEST(NormalizeCacheHostnameTest, AliasAfterNormalization) {
  UrlNormalizationConfig cfg;
  cfg.host_aliases["www.example.com"] = "example.com";
  // Input needs normalization first, then alias lookup.
  EXPECT_EQ(NormalizeCacheHostname("WWW.Example.COM.:80", cfg), "example.com");
}

TEST(NormalizeCacheHostnameTest, UnmappedHostname) {
  UrlNormalizationConfig cfg;
  cfg.host_aliases["www.other.com"] = "other.com";
  // No alias for example.com → returns normalized hostname.
  EXPECT_EQ(NormalizeCacheHostname("example.com", cfg), "example.com");
}

TEST(NormalizeCacheHostnameTest, EmptyHostname) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheHostname("", cfg), "");
}

TEST(NormalizeCacheHostnameTest, EmptyHostnameWithAliases) {
  UrlNormalizationConfig cfg;
  cfg.host_aliases["www.example.com"] = "example.com";
  EXPECT_EQ(NormalizeCacheHostname("", cfg), "");
}

TEST(NormalizeCacheHostnameTest, NonDefaultPortPreserved) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheHostname("example.com:8080", cfg),
            "example.com:8080");
}

TEST(NormalizeCacheHostnameTest, AliasWithPort) {
  UrlNormalizationConfig cfg;
  cfg.host_aliases["example.com:8080"] = "example.com";
  EXPECT_EQ(NormalizeCacheHostname("example.com:8080", cfg), "example.com");
}

TEST(NormalizeCacheHostnameTest, Port443Stripped) {
  UrlNormalizationConfig cfg;
  // NormalizeHostname strips both :80 and :443.
  EXPECT_EQ(NormalizeCacheHostname("example.com:443", cfg), "example.com");
}

TEST(NormalizeCacheHostnameTest, IPv6Loopback) {
  UrlNormalizationConfig cfg;
  // IPv6 with default port stripped.
  EXPECT_EQ(NormalizeCacheHostname("[::1]:80", cfg), "[::1]");
}

TEST(NormalizeCacheHostnameTest, IPv6NonDefaultPort) {
  UrlNormalizationConfig cfg;
  EXPECT_EQ(NormalizeCacheHostname("[::1]:8080", cfg), "[::1]:8080");
}

TEST(NormalizeCacheHostnameTest, IPv6WithAlias) {
  UrlNormalizationConfig cfg;
  cfg.host_aliases["[::1]"] = "localhost";
  EXPECT_EQ(NormalizeCacheHostname("[::1]:80", cfg), "localhost");
}

TEST(NormalizeCacheHostnameTest, TrailingDotThenAlias) {
  UrlNormalizationConfig cfg;
  cfg.host_aliases["www.example.com"] = "example.com";
  // Trailing dot stripped first, then alias lookup.
  EXPECT_EQ(NormalizeCacheHostname("www.example.com.", cfg), "example.com");
}

// ---------------------------------------------------------------------------
// Front-end key forms. nginx keys a request by r->uri (the percent-decoded
// path) and r->args (the query as sent); ASP.NET Core by the decoded
// Request.Path and the raw QueryString.
// ---------------------------------------------------------------------------

// The query is encoded byte for byte as before the URL library wrote it: a
// C0 control, space, '"', '#', '<', '>', '\'' and every byte above 0x7E,
// in uppercase hex, and nothing else. (The '#' and '?' bytes are checked in
// the query's tail, where neither starts anything.)
TEST(FrontEndKeyUrlTest, QueryEncodingIsUnchangedForEveryByte) {
  const auto encoded_before = [](unsigned char c) {
    return c <= 0x20 || c > 0x7E || c == '"' || c == '#' || c == '<' ||
           c == '>' || c == '\'';
  };
  for (int b = 0; b < 256; ++b) {
    const auto c = static_cast<unsigned char>(b);
    if (c == '#') continue;  // ends the query of a URL; covered below
    std::string expected = "/p?a";
    if (encoded_before(c)) {
      static constexpr char kHex[] = "0123456789ABCDEF";
      expected += '%';
      expected += kHex[c >> 4];
      expected += kHex[c & 0xF];
    } else {
      expected += static_cast<char>(c);
    }
    std::string url = "/p?a";
    url += static_cast<char>(c);
    EXPECT_EQ(expected, FrontEndKeyUrl(url)) << b;
  }
  // '#' starts the fragment, which is dropped.
  EXPECT_EQ("/p?a", FrontEndKeyUrl("/p?a#b"));
  // Multi-byte strings: UTF-8, Latin-1 bytes, a mix with encoded and
  // already-percent-encoded parts, and a '%' that is kept.
  for (const auto& [query, expected] :
       std::vector<std::pair<std::string, std::string>>{
           {"q=m\xC3\xBC&x=\xE2\x82\xAC", "q=m%C3%BC&x=%E2%82%AC"},
           {"q=\xFC\xFF\x80", "q=%FC%FF%80"},
           {"a b=\"<c>\"&'d'=%20%zz", "a%20b=%22%3Cc%3E%22&%27d%27=%20%zz"},
           {"x=\t\r\n\x7F/?:@!$&()*+,;=~", "x=%09%0D%0A%7F/?:@!$&()*+,;=~"},
       }) {
    EXPECT_EQ("/p?" + expected, FrontEndKeyUrl("/p?" + query)) << query;
  }
}

TEST(FrontEndKeyUrlTest, DecodesThePathAndKeepsTheQueryAsSent) {
  // A browser requests /m%C3%BC.js; nginx keys it /m\xC3\xBC.js.
  EXPECT_EQ("/m\xC3\xBC.js", FrontEndKeyUrl("/m%C3%BC.js"));
  EXPECT_EQ("/a b.css", FrontEndKeyUrl("/a%20b.css"));
  EXPECT_EQ("https://h.example/a b.css?x=%20%C3%BC",
            FrontEndKeyUrl("https://h.example/a%20b.css?x=%20%C3%BC"));
  // The query is written as the browser sends it.
  EXPECT_EQ("/x.css?a=b%20c&d=%22e%22", FrontEndKeyUrl("/x.css?a=b c&d=\"e\""));
  EXPECT_EQ("/x.css?q=%C3%BC", FrontEndKeyUrl("/x.css?q=\xC3\xBC"));
  // The fragment is never sent.
  EXPECT_EQ("/x.css", FrontEndKeyUrl("/x.css#f"));
  // Controls: nothing to decode or encode.
  EXPECT_EQ("/x.css?v=1&lang=en", FrontEndKeyUrl("/x.css?v=1&lang=en"));
  EXPECT_EQ("/a%zz.css", FrontEndKeyUrl("/a%zz.css"));
  // NormalizeCacheUrl on top gives the key nginx stores.
  EXPECT_EQ("/m\xC3\xBC.js",
            NormalizeCacheUrl(FrontEndKeyUrl("/m%C3%BC.js"), {}));
}

TEST(FrontEndKeyUrlTest, ExactUnlessFrontEndsMayDiffer) {
  for (const char* url :
       {"/m%C3%BC.js", "/a%20b.css", "/x.css?a=%2F", "https://h/x.css"}) {
    EXPECT_TRUE(FrontEndKeyIsExact(url)) << url;
  }
  for (const char* url :
       {"/a%2Fb.css", "/a%2fb.css", "/a%3Fb.css", "/a%23b.css", "/a%25C3.css",
        "/a%00.css", "/a//b.css", "https://h//b.css"}) {
    EXPECT_FALSE(FrontEndKeyIsExact(url)) << url;
  }
}

TEST(FrontEndKeyUrlTest, FormsListEveryKeyMostLikelyFirst) {
  EXPECT_EQ((std::vector<std::string>{"/m\xC3\xBC.js", "/m%C3%BC.js"}),
            FrontEndKeyUrlForms("/m%C3%BC.js"));
  EXPECT_EQ(
      (std::vector<std::string>{"/a//b c.css", "/a//b%20c.css", "/a/b c.css"}),
      FrontEndKeyUrlForms("/a//b%20c.css"));
  EXPECT_EQ((std::vector<std::string>{"https://h/b.css"}),
            FrontEndKeyUrlForms("https://h/b.css#x"));
  // Control.
  EXPECT_EQ((std::vector<std::string>{"/x.css?v=1"}),
            FrontEndKeyUrlForms("/x.css?v=1"));
}

// A read uses one key: the decoded path with "//" kept. Not the path as
// written ("/a%20b.css" is not the resource's key; behind nginx the only
// request that would key it, "/a%2520b.css", is kept out of the cache), and
// not the merged path (another resource's key behind ASP.NET
// Core). Nothing where the decoded key may be another resource's.
TEST(FrontEndKeyUrlTest, ReadKeyIsTheDecodedPathOnly) {
  EXPECT_EQ("/a b.css", FrontEndReadKeyUrl("/a%20b.css"));
  EXPECT_EQ("/m\xC3\xBC.js", FrontEndReadKeyUrl("/m%C3%BC.js"));
  EXPECT_EQ("/assets//css/a.css", FrontEndReadKeyUrl("/assets//css/a.css"));
  EXPECT_EQ("/a//b c.css", FrontEndReadKeyUrl("/a//b%20c.css#f"));
  EXPECT_EQ("https://h//b.css", FrontEndReadKeyUrl("https://h//b.css"));
  // The query does not make the key ambiguous; it is written as sent.
  EXPECT_EQ("/x.css?a=%2F&b=%20", FrontEndReadKeyUrl("/x.css?a=%2F&b= "));
  for (const char* url :
       {"/a%2Fb.css", "/a%2fb.css", "/a%3Fb.css", "/a%23b.css", "/a%25C3.css",
        "/a%00.css", "/a//b%2F.css", "https://h/a%2Fb.css"}) {
    EXPECT_EQ(std::nullopt, FrontEndReadKeyUrl(url)) << url;
  }
  // A '%' before two hex digits after decoding would be decoded again by
  // NormalizeCacheUrl ("/a%%34%31.css" is "/a%41.css", then "/aA.css").
  EXPECT_EQ(std::nullopt, FrontEndReadKeyUrl("/a%%34%31.css"));
  EXPECT_FALSE(FrontEndKeyIsExact("/a%%34%31.css"));
  // Control: a '%' that is no escape after decoding is kept.
  EXPECT_EQ("/a%%zz.css", FrontEndReadKeyUrl("/a%%zz.css"));
  EXPECT_TRUE(FrontEndKeyIsExact("/a%%zz.css"));
  // Control: a plain URL is its own key.
  EXPECT_EQ("/x.css?v=1", FrontEndReadKeyUrl("/x.css?v=1"));
}

// nginx's r->uri (ngx_http_parse_complex_uri): a decoded '/' or '.' is read
// as if sent so; a decoded '%', '#' or '?' is a byte.
TEST(FrontEndKeyUrlTest, NginxRequestUriResolvesDecodedSegments) {
  EXPECT_EQ("/b.js", NginxRequestUri("/a%2F..%2Fb.js", true));
  EXPECT_EQ("/b.js", NginxRequestUri("/a%2F..%2Fb.js", false));
  EXPECT_EQ("/d/b.js", NginxRequestUri("/d/a%2F..%2Fb.js", true));
  EXPECT_EQ("/a/b.js", NginxRequestUri("/a%2F.%2Fb.js", true));
  EXPECT_EQ("/y", NginxRequestUri("/x/%2E%2E/y", true));
  EXPECT_EQ("/x/y.js", NginxRequestUri("/%2Fx/y.js", true));
  EXPECT_EQ("//x/y.js", NginxRequestUri("/%2Fx/y.js", false));
  EXPECT_EQ("/b", NginxRequestUri("/a//../b", true));
  EXPECT_EQ("/a/b", NginxRequestUri("/a//../b", false));
  EXPECT_EQ("/a/", NginxRequestUri("/a/b/..", true));
  EXPECT_EQ("/a/b/", NginxRequestUri("/a/b/.", true));
  EXPECT_EQ("/a b.css", NginxRequestUri("/a%20b.css", true));
  // Decoded '%', '#' and '?' are bytes, never read as sent.
  EXPECT_EQ("/a%2Fb", NginxRequestUri("/a%25%32%46b", true));
  EXPECT_EQ("/a?../b", NginxRequestUri("/a%3F..%2Fb", true));
  EXPECT_EQ("/a#/b", NginxRequestUri("/a%23%2Fb", true));
  // Requests nginx rejects.
  for (const char* path : {"/..", "/a/../..", "/a%2F..%2F..%2Fb", "/a%00",
                           "/a%zz", "/a%2", "a.js", ""}) {
    EXPECT_EQ(std::nullopt, NginxRequestUri(path, true)) << path;
  }
  // Control: a path without escapes, dots or "//" is as sent.
  EXPECT_EQ("/plain/a.js", NginxRequestUri("/plain/a.js", true));
}

// Pins also cover nginx's r->uri, and a decoded path that starts with "//"
// is merged as a path, not read as an authority.
TEST(FrontEndKeyUrlTest, FormsCoverNginxDotSegmentsAndLeadingSlashes) {
  EXPECT_EQ((std::vector<std::string>{"/a/../b.js", "/a%2F..%2Fb.js", "/b.js"}),
            FrontEndKeyUrlForms("/a%2F..%2Fb.js"));
  EXPECT_EQ((std::vector<std::string>{"//x/y.js", "/%2Fx/y.js", "/x/y.js"}),
            FrontEndKeyUrlForms("/%2Fx/y.js"));
  EXPECT_EQ((std::vector<std::string>{
                "https://h/a/../b.js?q=%20",
                "https://h/a%2F..%2Fb.js?q= ", "https://h/b.js?q=%20"}),
            FrontEndKeyUrlForms("https://h/a%2F..%2Fb.js?q= "));
  // A decoded '?' does not end the path the merge applies to.
  EXPECT_EQ(
      (std::vector<std::string>{"/a//b?c//d", "/a//b%3Fc//d", "/a/b?c/d"}),
      FrontEndKeyUrlForms("/a//b%3Fc//d"));
  // nginx rejects the request: no r->uri form.
  EXPECT_EQ((std::vector<std::string>{"/../b.js", "/%2E%2E%2Fb.js"}),
            FrontEndKeyUrlForms("/%2E%2E%2Fb.js"));
  // Control.
  EXPECT_EQ((std::vector<std::string>{"/x.js"}), FrontEndKeyUrlForms("/x.js"));
}

TEST(FrontEndKeyUrlTest, RequestTargetEncodesWhatAUrlCannotHold) {
  EXPECT_EQ("/m%C3%BC.js", RequestTargetOfKeyUrl("/m\xC3\xBC.js"));
  // A key without a scheme is all path, "//" included: no part of it is
  // sent unencoded as an authority.
  EXPECT_EQ("//a%0D%0Ab/x.css", RequestTargetOfKeyUrl("//a\r\nb/x.css"));
  EXPECT_EQ("/a%09%7F%23b.css", RequestTargetOfKeyUrl("/a\t\x7F#b.css"));
  // A '%' before two hex digits is a decoded "%25"; any other is sent as is.
  EXPECT_EQ("/a%2541b.css", RequestTargetOfKeyUrl("/a%41b.css"));
  EXPECT_EQ("/a%zz.css", RequestTargetOfKeyUrl("/a%zz.css"));
  // The first '?' starts the query, as in the cache key.
  EXPECT_EQ("/a?b%20c", RequestTargetOfKeyUrl("/a?b c"));
  // A scheme and authority are kept; the path after them is encoded.
  EXPECT_EQ("https://h//a%20b", RequestTargetOfKeyUrl("https://h//a b"));
  EXPECT_EQ("https://h/a%20b.css?x=%27",
            RequestTargetOfKeyUrl("https://h/a b.css?x='"));
  // Control: an ordinary key is its own request target.
  EXPECT_EQ("/x.css?v=1&lang=en", RequestTargetOfKeyUrl("/x.css?v=1&lang=en"));
}

}  // namespace
// The rewritten-target key parameter (kRewrittenKeyParam): part of the key
// only, so stripping it gives back the client's URL, also after the key went
// through NormalizeCacheUrl, and no URL built from a key carries it.
TEST(RewrittenKeyParamTest, StripRoundTripsThroughNormalization) {
  const UrlNormalizationConfig config;
  for (const char* client : {"/l/x.css", "/l/x.css?b=2&a=1", "/", "/p?q"}) {
    SCOPED_TRACE(client);
    const std::string key =
        RewrittenRequestKeyUrl(client, "/index.php", "q=1&r=%2F");
    EXPECT_EQ(client, StripRewrittenKeyParam(key));
    EXPECT_EQ(NormalizeCacheUrl(client, config),
              StripRewrittenKeyParam(NormalizeCacheUrl(key, config)));
    EXPECT_EQ("/index.php?q=1&r=%2F",
              RewrittenKeyTarget(NormalizeCacheUrl(key, config)));
  }
  EXPECT_EQ("/plain?a=1", StripRewrittenKeyParam("/plain?a=1"));
  EXPECT_EQ(std::nullopt, RewrittenKeyTarget("/plain?a=1"));
}

TEST(RewrittenKeyParamTest, QueryStripRuleDropsTheParameter) {
  UrlNormalizationConfig config;
  config.strip_query_extensions.insert(".css");
  const std::string key = RewrittenRequestKeyUrl("/l/x.css", "/de/x.css", "");
  EXPECT_EQ("/l/x.css", NormalizeCacheUrl(key, config));
  EXPECT_EQ("/l/x.css", StripRewrittenKeyParam(NormalizeCacheUrl(key, config)));
}

TEST(RewrittenKeyParamTest, RequestTargetNeverCarriesTheParameter) {
  const UrlNormalizationConfig config;
  const std::string key = NormalizeCacheUrl(
      RewrittenRequestKeyUrl("/l/x.css?v=1", "/de/x.css", ""), config);
  EXPECT_EQ("/l/x.css?v=1", RequestTargetOfKeyUrl(key));
  EXPECT_EQ("/l/a%20b.css", RequestTargetOfKeyUrl(RewrittenRequestKeyUrl(
                                "/l/a b.css", "/index.php", "")));
  EXPECT_EQ(std::string::npos, RequestTargetOfKeyUrl(key).find("ps-rewritten"));
}

}  // namespace pagespeed
