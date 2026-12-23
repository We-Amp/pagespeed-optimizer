// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

#include "src/worker/font_preload.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"
#include "lib/html/html_keywords.h"
#include "src/browser/optimization_profile.h"
#include "src/worker/html_scanner.h"

namespace pagespeed {
namespace {

constexpr std::string_view kOrigin = "https://example.com";

HtmlScanResult ScanPage(std::string_view html) {
  net_instaweb::HtmlKeywords::Init();
  HtmlScanner scanner;
  scanner.set_collect_font_preload_inputs(true);
  return scanner.Scan("/page", html, "https", "example.com");
}

FontPreloadPage PageFor(const HtmlScanResult& scan, std::string_view css,
                        bool css_missing = false) {
  return FontPreloadPageFor(scan, "/page", "example.com", "https", css,
                            css_missing);
}

std::vector<FontPreloadDrop> Reasons(const FontPreloadSelection& s) {
  std::vector<FontPreloadDrop> out;
  out.reserve(s.dropped.size());
  for (const auto& d : s.dropped) out.push_back(d.reason);
  return out;
}

constexpr std::string_view kPageHtml =
    "<html><head><link rel=stylesheet href=/site.css></head>"
    "<body><h1>Hello</h1></body></html>";
constexpr std::string_view kSiteCss =
    "@font-face{font-family:A;src:url(/f/a.woff2) format('woff2')}"
    "@font-face{font-family:B;src:url('https://example.com/f/b.woff2')}"
    "@font-face{font-family:C;src:url(rel/c.woff2)}";

TEST(FontPreloadUnicodeRangeTest, Parses) {
  auto every = ParseUnicodeRange("");
  ASSERT_TRUE(every.has_value());
  ASSERT_EQ(every->size(), 1u);
  EXPECT_EQ((*every)[0].lo, 0u);
  EXPECT_EQ((*every)[0].hi, 0x10FFFFu);

  auto r = ParseUnicodeRange("U+0-FF, u+131 ,U+4??");
  ASSERT_TRUE(r.has_value());
  ASSERT_EQ(r->size(), 3u);
  EXPECT_EQ((*r)[0].hi, 0xFFu);
  EXPECT_EQ((*r)[1].lo, 0x131u);
  EXPECT_EQ((*r)[1].hi, 0x131u);
  EXPECT_EQ((*r)[2].lo, 0x400u);
  EXPECT_EQ((*r)[2].hi, 0x4FFu);

  EXPECT_FALSE(ParseUnicodeRange("U+").has_value());
  EXPECT_FALSE(ParseUnicodeRange("0-FF").has_value());
  EXPECT_FALSE(ParseUnicodeRange("U+FF-0").has_value());
  EXPECT_FALSE(ParseUnicodeRange("U+1234567").has_value());
}

TEST(FontPreloadPageTest, ReadsTheCurrentStylesheet) {
  const HtmlScanResult scan = ScanPage(kPageHtml);
  const FontPreloadPage page = PageFor(scan, kSiteCss);
  EXPECT_EQ(page.origin, kOrigin);
  EXPECT_TRUE(page.css_complete);
  // Absolute and root-relative sources only, resolved; each keeps the form
  // its stylesheet writes it in for the preload href.
  ASSERT_EQ(page.css_fonts.size(), 2u);
  EXPECT_EQ(page.css_fonts[0].absolute, "https://example.com/f/a.woff2");
  EXPECT_EQ(page.css_fonts[0].href, "/f/a.woff2");
  EXPECT_EQ(page.css_fonts[1].absolute, "https://example.com/f/b.woff2");
  EXPECT_EQ(page.css_fonts[1].href, "https://example.com/f/b.woff2");
}

// Host aliases share one stored page, whose origin here is the alias
// target: a root-relative source is preloaded root-relative only where it
// resolves against the visitor's host. Where that is not certain it is
// dropped; an absolute source keeps its absolute URL.
TEST(FontPreloadSelectTest, HrefKeepsTheStylesheetsUrlForm) {
  const std::vector<FontPreloadCandidate> both = {
      {"https://example.com/f/a.woff2", ""},
      {"https://example.com/f/b.woff2", ""}};
  auto select = [&](std::string_view html, std::string_view css = kSiteCss) {
    const HtmlScanResult scan = ScanPage(html);
    return SelectFontPreloadCandidates(both, PageFor(scan, css));
  };
  // Host-relative sheet, no <base>: root-relative and absolute as written.
  FontPreloadSelection s = select(kPageHtml);
  EXPECT_EQ(s.urls, (std::vector<std::string>{
                        "/f/a.woff2", "https://example.com/f/b.woff2"}));

  // A <base href>: the root-relative one is dropped.
  s = select(
      "<html><head><base href=\"https://example.com/x/\">"
      "<link rel=stylesheet href=/site.css></head><body>Hi</body></html>");
  EXPECT_EQ(s.urls, std::vector<std::string>{"https://example.com/f/b.woff2"});
  EXPECT_EQ(Reasons(s),
            std::vector<FontPreloadDrop>{FontPreloadDrop::kUrlForm});

  // A sheet linked by absolute URL: its root-relative references resolve
  // against that host, not the visitor's.
  s = select(
      "<html><head><link rel=stylesheet href=https://example.com/site.css>"
      "</head><body>Hi</body></html>");
  EXPECT_EQ(s.urls, std::vector<std::string>{"https://example.com/f/b.woff2"});
  EXPECT_EQ(Reasons(s),
            std::vector<FontPreloadDrop>{FontPreloadDrop::kUrlForm});

  // One URL written both ways: which rule the browser uses decides the
  // request, so neither form is certain.
  s = select(kPageHtml,
             "@font-face{font-family:A;src:url(/f/a.woff2)}"
             "@font-face{font-family:B;src:url(https://example.com/f/a.woff2)}"
             "@font-face{font-family:C;src:url(/f/b.woff2)}");
  EXPECT_EQ(s.urls, std::vector<std::string>{"/f/b.woff2"});
  EXPECT_EQ(Reasons(s),
            std::vector<FontPreloadDrop>{FontPreloadDrop::kUrlForm});
}

TEST(FontPreloadPageTest, AnUnknownSchemeChecksNothing) {
  const HtmlScanResult scan = ScanPage(kPageHtml);
  const FontPreloadPage page =
      FontPreloadPageFor(scan, "/page", "example.com", "", kSiteCss, false);
  EXPECT_TRUE(page.origin.empty());
  EXPECT_TRUE(
      SelectFontPreloadCandidates({{"https://example.com/f/a.woff2", ""}}, page)
          .urls.empty());
}

// Thousands of long font URLs that share a prefix and differ only at the
// end, some written both root-relative and absolute: each font is listed once,
// in first-seen order, and one written both ways has no preload href.
TEST(FontPreloadPageTest, ManyNearIdenticalSourcesAreListedOnceInOrder) {
  constexpr int kFonts = 3800;
  const std::string prefix = "/fonts/" + std::string(200, 'a') + "/";
  auto path = [&](int i) { return prefix + std::to_string(i) + ".woff2"; };
  std::string css;
  int written = 0;
  auto face = [&](const std::string& url) {
    css += "@font-face{font-family:F;src:url(" + url + ")}";
    ++written;
  };
  for (int i = 0; i < kFonts; ++i) {
    if (i % 100 == 50) face(std::string(kOrigin) + path(i));
    face(path(i));
    if (i % 100 == 0) face(std::string(kOrigin) + path(i));
  }
  ASSERT_LT(static_cast<size_t>(written), kMaxCssFontSources);
  const HtmlScanResult scan = ScanPage(kPageHtml);
  const FontPreloadPage page = PageFor(scan, css);
  EXPECT_TRUE(page.css_complete);
  ASSERT_EQ(page.css_fonts.size(), static_cast<size_t>(kFonts));
  for (int i = 0; i < kFonts; ++i) {
    SCOPED_TRACE(i);
    const auto& font = page.css_fonts[static_cast<size_t>(i)];
    EXPECT_EQ(font.absolute, std::string(kOrigin) + path(i));
    EXPECT_EQ(font.href, i % 50 == 0 ? std::string() : path(i));
  }
}

TEST(FontPreloadPageTest, AScanWithoutTheInputsChecksNothing) {
  net_instaweb::HtmlKeywords::Init();
  HtmlScanner scanner;  // inputs not collected
  const HtmlScanResult scan =
      scanner.Scan("/page", kPageHtml, "https", "example.com");
  const FontPreloadSelection s = SelectFontPreloadCandidates(
      {{"https://example.com/f/a.woff2", ""}}, PageFor(scan, kSiteCss));
  EXPECT_TRUE(s.urls.empty());
  EXPECT_EQ(s.dropped.size(), 1u);
}

TEST(FontPreloadPageTest, IncompleteStylesheetDropsEverything) {
  const HtmlScanResult scan = ScanPage(kPageHtml);
  // A declared sheet not gathered.
  const FontPreloadPage missing = PageFor(scan, kSiteCss, true);
  EXPECT_FALSE(missing.css_complete);
  const FontPreloadSelection s = SelectFontPreloadCandidates(
      {{"https://example.com/f/a.woff2", ""}}, missing);
  EXPECT_TRUE(s.urls.empty());
  EXPECT_EQ(Reasons(s),
            std::vector<FontPreloadDrop>{FontPreloadDrop::kCssIncomplete});

  // A sheet on another host: its root-relative URLs name that host's fonts.
  const HtmlScanResult cdn = ScanPage(
      "<html><head><link rel=stylesheet href=https://cdn.example.net/s.css>"
      "</head><body>x</body></html>");
  EXPECT_FALSE(PageFor(cdn, kSiteCss).css_complete);
}

TEST(FontPreloadPageTest, AuthorPreloadsAreResolved) {
  const HtmlScanResult scan = ScanPage(
      "<html><head><base href=\"https://example.com/sub/\">"
      "<link rel=preload as=font href=f/x.woff2#frag crossorigin>"
      "<link rel=preload as=font href=/f/a.woff2 crossorigin>"
      "</head><body>x</body></html>");
  const FontPreloadPage page = PageFor(scan, kSiteCss);
  EXPECT_EQ(page.author_preloads,
            (std::vector<std::string>{"https://example.com/sub/f/x.woff2",
                                      "https://example.com/f/a.woff2"}));
}

TEST(FontPreloadSelectTest, KeepsCandidatesThatPassInRankOrder) {
  const HtmlScanResult scan = ScanPage(kPageHtml);
  const FontPreloadPage page = PageFor(scan, kSiteCss);
  const FontPreloadSelection s =
      SelectFontPreloadCandidates({{"https://example.com/f/b.woff2", "U+0-FF"},
                                   {"https://example.com/f/a.woff2", ""}},
                                  page);
  EXPECT_EQ(s.urls, (std::vector<std::string>{"https://example.com/f/b.woff2",
                                              "/f/a.woff2"}));
  EXPECT_TRUE(s.dropped.empty());
}

TEST(FontPreloadSelectTest, EachDropReason) {
  const HtmlScanResult scan = ScanPage(
      "<html><head><link rel=stylesheet href=/site.css>"
      "<link rel=preload as=font href=/f/b.woff2 crossorigin>"
      "</head><body><h1>Hello</h1></body></html>");
  const FontPreloadPage page = PageFor(scan, kSiteCss);
  const FontPreloadSelection s = SelectFontPreloadCandidates(
      {
          {"https://cdn.example.net/f/a.woff2", ""},       // cross-origin
          {"https://example.com/f/gone.woff2", ""},        // not in the CSS
          {"https://example.com/f/a.woff2", "U+ZZ"},       // bad range
          {"https://example.com/f/a.woff2", "U+400-4FF"},  // no Cyrillic text
          {"https://example.com/f/b.woff2", ""},  // the author preloads it
          {"https://example.com/f/a.woff2", ""},  // kept
      },
      page);
  EXPECT_EQ(s.urls, std::vector<std::string>{"/f/a.woff2"});
  EXPECT_EQ(Reasons(s), (std::vector<FontPreloadDrop>{
                            FontPreloadDrop::kCrossOrigin,
                            FontPreloadDrop::kNotInCurrentCss,
                            FontPreloadDrop::kBadUnicodeRange,
                            FontPreloadDrop::kNoCharacters,
                            FontPreloadDrop::kAuthorDuplicate,
                        }));
  for (const auto& d : s.dropped) {
    EXPECT_FALSE(FontPreloadDropName(d.reason).empty());
  }
}

// The profile is shared by every page of a template: after the stylesheet
// changes, a stored candidate the new sheet no longer names is dropped.
TEST(FontPreloadSelectTest, StaleProfileAfterACssChange) {
  const HtmlScanResult scan = ScanPage(kPageHtml);
  const std::vector<FontPreloadCandidate> stored = {
      {"https://example.com/f/a.woff2", ""}};
  EXPECT_EQ(
      SelectFontPreloadCandidates(stored, PageFor(scan, kSiteCss)).urls.size(),
      1u);
  const FontPreloadSelection after = SelectFontPreloadCandidates(
      stored,
      PageFor(scan, "@font-face{font-family:A;src:url(/f/a-v2.woff2)}"));
  EXPECT_TRUE(after.urls.empty());
  EXPECT_EQ(Reasons(after),
            std::vector<FontPreloadDrop>{FontPreloadDrop::kNotInCurrentCss});
}

// A sibling page of the same template whose text has none of a subset's
// characters does not preload that subset.
TEST(FontPreloadSelectTest, SiblingPageWithoutTheSubsetsCharacters) {
  const std::vector<FontPreloadCandidate> stored = {
      {"https://example.com/f/a.woff2", "U+0400-045F"}};
  const HtmlScanResult cyrillic = ScanPage(
      "<html><head><link rel=stylesheet href=/site.css></head>"
      "<body><h1>\xD0\x9F\xD1\x80\xD0\xB8</h1></body></html>");
  EXPECT_EQ(SelectFontPreloadCandidates(stored, PageFor(cyrillic, kSiteCss))
                .urls.size(),
            1u);
  const HtmlScanResult latin = ScanPage(kPageHtml);
  const FontPreloadSelection s =
      SelectFontPreloadCandidates(stored, PageFor(latin, kSiteCss));
  EXPECT_TRUE(s.urls.empty());
  EXPECT_EQ(Reasons(s),
            std::vector<FontPreloadDrop>{FontPreloadDrop::kNoCharacters});
}

TEST(FontPreloadSelectTest, UnreadableTextKeepsTheCandidate) {
  // Latin-1 bytes: what the browser reads is not known, so the charset
  // check cannot rule the font out.
  const HtmlScanResult scan = ScanPage(
      "<html><head><link rel=stylesheet href=/site.css></head>"
      "<body><h1>caf\xE9</h1></body></html>");
  ASSERT_TRUE(scan.body_code_points.uncertain());
  EXPECT_EQ(SelectFontPreloadCandidates(
                {{"https://example.com/f/a.woff2", "U+0400-045F"}},
                PageFor(scan, kSiteCss))
                .urls.size(),
            1u);
}

TEST(FontPreloadCspTest, FontSrcThenDefaultSrc) {
  const std::string o(kOrigin);
  EXPECT_TRUE(FontPreloadAllowedByCsps({}, o));
  EXPECT_TRUE(FontPreloadAllowedByCsps({"script-src 'none'"}, o));
  EXPECT_TRUE(FontPreloadAllowedByCsps({"font-src 'self'"}, o));
  EXPECT_TRUE(FontPreloadAllowedByCsps({"default-src 'self'"}, o));
  EXPECT_TRUE(FontPreloadAllowedByCsps({"font-src *"}, o));
  EXPECT_TRUE(FontPreloadAllowedByCsps({"font-src https:"}, o));
  EXPECT_TRUE(FontPreloadAllowedByCsps({"font-src http:"}, o));  // upgrade
  EXPECT_TRUE(FontPreloadAllowedByCsps({"font-src example.com"}, o));
  EXPECT_TRUE(FontPreloadAllowedByCsps({"font-src https://EXAMPLE.com/"}, o));
  EXPECT_TRUE(FontPreloadAllowedByCsps({"font-src *.example.com"},
                                       "https://www.example.com"));
  EXPECT_TRUE(FontPreloadAllowedByCsps({"font-src example.com:443"}, o));
  // font-src wins over default-src.
  EXPECT_TRUE(
      FontPreloadAllowedByCsps({"default-src 'none'; font-src 'self'"}, o));
  EXPECT_FALSE(
      FontPreloadAllowedByCsps({"default-src 'self'; font-src 'none'"}, o));

  EXPECT_FALSE(FontPreloadAllowedByCsps({"font-src 'none'"}, o));
  EXPECT_FALSE(FontPreloadAllowedByCsps({"default-src 'none'"}, o));
  EXPECT_FALSE(FontPreloadAllowedByCsps({"font-src data:"}, o));
  EXPECT_FALSE(FontPreloadAllowedByCsps({"font-src cdn.example.net"}, o));
  EXPECT_FALSE(FontPreloadAllowedByCsps({"font-src https:"}, "http://a.b"));
  EXPECT_FALSE(FontPreloadAllowedByCsps({"font-src example.com:8443"}, o));
  EXPECT_FALSE(FontPreloadAllowedByCsps({"font-src *.example.com"}, o));
  // A path: not read with certainty, so dropped.
  EXPECT_FALSE(FontPreloadAllowedByCsps({"font-src example.com/f/"}, o));
  // Every policy must allow it: header and <meta>, and a comma list.
  EXPECT_FALSE(
      FontPreloadAllowedByCsps({"font-src 'self'", "font-src 'none'"}, o));
  EXPECT_FALSE(
      FontPreloadAllowedByCsps({"font-src 'self', default-src 'none'"}, o));
  // A sandboxed document without allow-same-origin.
  EXPECT_FALSE(FontPreloadAllowedByCsps({"sandbox"}, o));
  EXPECT_FALSE(
      FontPreloadAllowedByCsps({"font-src *; sandbox allow-scripts"}, o));
  EXPECT_TRUE(
      FontPreloadAllowedByCsps({"sandbox allow-scripts allow-same-origin"}, o));
  // An origin that does not parse.
  EXPECT_FALSE(FontPreloadAllowedByCsps({"font-src 'self'"}, "https://"));
}

TEST(SameOriginScriptCspTest, FollowsTheScriptDirectives) {
  const std::string o(kOrigin);
  EXPECT_TRUE(SameOriginScriptAllowedByCsps({}, o));
  EXPECT_TRUE(SameOriginScriptAllowedByCsps({"font-src 'none'"}, o));
  EXPECT_TRUE(SameOriginScriptAllowedByCsps({"script-src 'self'"}, o));
  EXPECT_TRUE(SameOriginScriptAllowedByCsps({"script-src example.com"}, o));
  EXPECT_TRUE(SameOriginScriptAllowedByCsps({"default-src https:"}, o));
  // The most specific directive wins, wherever it is.
  EXPECT_TRUE(SameOriginScriptAllowedByCsps(
      {"default-src 'none'; script-src 'none'; script-src-elem 'self'"}, o));
  EXPECT_FALSE(SameOriginScriptAllowedByCsps(
      {"script-src-elem 'none'; script-src 'self'; default-src 'self'"}, o));
  EXPECT_FALSE(SameOriginScriptAllowedByCsps(
      {"default-src 'self'; script-src cdn.example.net"}, o));
  // A nonce adds to 'self'; alone it allows no file without the nonce.
  EXPECT_TRUE(
      SameOriginScriptAllowedByCsps({"script-src 'self' 'nonce-abc'"}, o));
  EXPECT_FALSE(SameOriginScriptAllowedByCsps({"script-src 'nonce-abc'"}, o));
  EXPECT_FALSE(
      SameOriginScriptAllowedByCsps({"script-src 'unsafe-inline'"}, o));
  // 'strict-dynamic' turns 'self', hosts and schemes off.
  EXPECT_FALSE(SameOriginScriptAllowedByCsps(
      {"script-src 'self' https: 'nonce-abc' 'Strict-Dynamic'"}, o));
  // Every policy has to allow it.
  EXPECT_FALSE(SameOriginScriptAllowedByCsps(
      {"script-src 'self'", "script-src 'none'"}, o));
  EXPECT_FALSE(SameOriginScriptAllowedByCsps({"sandbox"}, o));
  EXPECT_TRUE(SameOriginScriptAllowedByCsps({"sandbox allow-scripts"}, o));
}

}  // namespace
}  // namespace pagespeed
