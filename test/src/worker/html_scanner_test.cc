// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Test for the HTML Scanner

#include "src/worker/html_scanner.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_replace.h"
#include "gtest/gtest.h"
#include "lib/base/url_util.h"
#include "lib/html/html_keywords.h"
#include "test/test_util/worker_quiescence.h"

namespace pagespeed {
namespace {

TEST(HtmlScannerTest, ScanSimpleHtml) {
  HtmlScanner scanner;
  HtmlScanResult result =
      scanner.Scan("http://example.com/", "<html><body>Hello</body></html>");

  EXPECT_TRUE(result.success);
  EXPECT_TRUE(result.error_message.empty());
  ASSERT_EQ(2u, result.elements.size());

  EXPECT_EQ("html", result.elements[0].tag_name);
  EXPECT_EQ(0, result.elements[0].depth);
  EXPECT_EQ(0, result.elements[0].element_index);

  EXPECT_EQ("body", result.elements[1].tag_name);
  EXPECT_EQ(1, result.elements[1].depth);
  EXPECT_EQ(1, result.elements[1].element_index);
}

TEST(HtmlScannerTest, ScanEmptyHtml) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan("http://example.com/", "");

  EXPECT_TRUE(result.success);
  EXPECT_TRUE(result.elements.empty());
}

TEST(HtmlScannerTest, CollectsElementId) {
  HtmlScanner scanner;
  HtmlScanResult result =
      scanner.Scan("http://example.com/", "<div id=\"main\">Content</div>");

  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.elements.size());
  EXPECT_EQ("div", result.elements[0].tag_name);
  EXPECT_EQ("main", result.elements[0].id);
}

TEST(HtmlScannerTest, CollectsElementClasses) {
  HtmlScanner scanner;
  HtmlScanResult result =
      scanner.Scan("http://example.com/",
                   "<div class=\"container hero dark-mode\">Content</div>");

  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.elements.size());
  ASSERT_EQ(3u, result.elements[0].classes.size());
  EXPECT_EQ("container", result.elements[0].classes[0]);
  EXPECT_EQ("hero", result.elements[0].classes[1]);
  EXPECT_EQ("dark-mode", result.elements[0].classes[2]);
}

TEST(HtmlScannerTest, CollectsStylesheetLinks) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<link rel=\"stylesheet\" href=\"/css/main.css\">"
      "<link rel=\"stylesheet\" href=\"/css/print.css\" media=\"print\">"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(2u, result.stylesheets.size());

  EXPECT_EQ("/css/main.css", result.stylesheets[0].href);
  EXPECT_TRUE(result.stylesheets[0].media.empty());

  EXPECT_EQ("/css/print.css", result.stylesheets[1].href);
  EXPECT_EQ("print", result.stylesheets[1].media);
}

// Regression (duplicate preload / combined_css double / template-hash flap):
// on a revalidation pass the worker re-scans its OWN optimized output, where the
// async-CSS transform has split one origin <link rel="stylesheet"> into a
// deferred primary plus a <noscript> fallback copy of the SAME href. The
// scanner must treat the pair as the single logical origin stylesheet — the
// fallback is the worker's own artifact (marked data-pagespeed-async-fallback),
// not a second origin sheet. Collecting both doubles the preload Early-Hints,
// doubles combined_css gathering, and flaps the template hash (stylesheet count
// 1<->2 between the raw-origin and reprocessed passes). Mirrors the existing
// data-pagespeed-critical <style> skip.
TEST(HtmlScannerTest, SkipsAsyncCssFallbackLink) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<link rel=\"preload\" as=\"style\" href=\"/a.css\" "
      "data-pagespeed-media=\"screen\" data-pagespeed-async=\"\">"
      "<noscript data-pagespeed-async-fallback=\"\">"
      "<link rel=\"stylesheet\" href=\"/a.css\" "
      "data-pagespeed-async-fallback=\"\"></noscript>"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  // Exactly one logical stylesheet: the primary. The <noscript> fallback copy
  // must NOT be collected as a second origin sheet.
  ASSERT_EQ(1u, result.stylesheets.size());
  EXPECT_EQ("/a.css", result.stylesheets[0].href);
  // Both links share href=/a.css, so the surviving entry must be disambiguated:
  // the kept sheet is the deferred primary, not the fallback — proving the
  // guard skipped the fallback and kept the primary. The primary is
  // rel="preload" (not rel="stylesheet"), which is exactly why matching on
  // rel alone would drop it and leave the page with ZERO scanned stylesheets.
  // Its reported media is the RECORDED one: a deferred link carries no live
  // media attribute, and media-keyed decisions downstream (the Early-Hints
  // print skip) must see the author's value on this pass too.
  EXPECT_EQ("screen", result.stylesheets[0].media);
}

// The deferred primary is matched on rel="preload" + data-pagespeed-async,
// NOT on rel="preload" alone. The page is full of other preloads — the LCP
// image, fonts, the worker's own injected hints — and collecting any of them
// as a stylesheet would feed a non-CSS URL into combined_css gathering and
// into the stylesheet Early-Hints list.
TEST(HtmlScannerTest, OrdinaryPreloadsAreNotStylesheets) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<link rel=\"preload\" as=\"image\" href=\"/hero.jpg\">"
      "<link rel=\"preload\" as=\"font\" href=\"/f.woff2\" crossorigin>"
      "<link rel=\"preload\" as=\"style\" href=\"/not-ours.css\">"
      "<link rel=\"preload\" as=\"style\" href=\"/ours.css\" "
      "data-pagespeed-media=\"all\" data-pagespeed-async=\"\">"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  ASSERT_TRUE(result.success);
  // Only the one carrying our marker. An author's own hand-written
  // `rel=preload as=style` is a hint about a sheet declared elsewhere, not a
  // stylesheet declaration — treating it as one would double-count the sheet.
  ASSERT_EQ(1u, result.stylesheets.size());
  EXPECT_EQ("/ours.css", result.stylesheets[0].href);
}

// Regression (template-hash element-tree flap): on a revalidation pass the
// worker re-scans its OWN optimized output, which carries nodes the raw-origin
// HTML never had — the injected critical <style data-pagespeed-critical>, the
// async <noscript data-pagespeed-async-fallback> + its child <link>, the
// async-loader <script data-pagespeed-async-loader>, and preconnect/preload
// <link data-pagespeed-hint>. TemplateDetector::HashStructure hashes the full
// element tree, so collecting these extra nodes flaps the template hash between
// the raw and reprocessed passes (a spurious re-analysis + duplicate profile).
// The scanner must exclude its OWN injected markers from result.elements so the
// element list is a fixed point. Original customer nodes that merely carry a
// worker marker (data-pagespeed-async / -media on the deferred primary
// <link>, data-pagespeed-defer on a real <script>) are NOT injected and MUST be
// kept — they exist in the raw scan too.
TEST(HtmlScannerTest, ExcludesWorkerInjectedNodesFromElements) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      // Original customer <link>, async-swapped in place (KEEP).
      "<link rel=\"preload\" as=\"style\" href=\"/a.css\" "
      "data-pagespeed-media=\"screen\" data-pagespeed-async=\"\">"
      // Injected critical CSS (SKIP).
      "<style data-pagespeed-critical=\"\">.x{color:red}</style>"
      // Injected async <noscript> + child fallback <link> (SKIP both).
      "<noscript data-pagespeed-async-fallback=\"\">"
      "<link rel=\"stylesheet\" href=\"/a.css\" "
      "data-pagespeed-async-fallback=\"\"></noscript>"
      // Injected async-CSS loader <script> (SKIP).
      "<script src=\"/pagespeed_static/async_css.js\" defer "
      "data-pagespeed-async-loader=\"\"></script>"
      // Injected preconnect hint on a <link> (SKIP).
      "<link rel=\"preconnect\" href=\"https://cdn.example.com\" "
      "data-pagespeed-hint=\"\">"
      "</head><body>"
      "<h1>Hi</h1>"
      "<p>x</p>"
      // Injected speculation-rules hint — the SAME data-pagespeed-hint marker
      // as the <link> hints, but on a <script> and sitting in <body> (not
      // <head>). The skip is tag-agnostic, so this must be dropped too; the
      // deferred customer <script> after it must keep its contiguous index,
      // which also exercises the depth balance for an injected node mid-body.
      "<script type=\"speculationrules\" data-pagespeed-hint=\"\">"
      "{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/next\"]}]}</script>"
      // Original customer <script>, deferred in place (KEEP).
      "<script src=\"/app.js\" data-pagespeed-defer=\"\"></script>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  ASSERT_TRUE(result.success);

  // Only the 7 original-document elements survive; all 6 injected nodes (style,
  // noscript, fallback link, loader script, hint <link>, hint <script>) drop.
  std::vector<std::string> tags;
  tags.reserve(result.elements.size());
  for (const auto& elem : result.elements) {
    tags.push_back(elem.tag_name);
  }
  EXPECT_EQ(tags, (std::vector<std::string>{"html", "head", "link", "body",
                                            "h1", "p", "script"}));

  // The kept <link> is the deferred primary (proves we skipped only the
  // injected markers, not the original element that carries -async/-media).
  ASSERT_EQ(1u, result.stylesheets.size());
  EXPECT_EQ("screen", result.stylesheets[0].media);

  // element_index must stay contiguous (0..N-1): skipped injected nodes must
  // NOT advance the counter, or real-element indices would shift on the
  // reprocessed pass and CriticalCssExtractor's "first N elements" cutoff
  // (element_index < max_elements) would no longer be a fixed point.
  for (size_t i = 0; i < result.elements.size(); ++i) {
    EXPECT_EQ(static_cast<int>(i), result.elements[i].element_index)
        << "at position " << i;
  }
}

// The combined stylesheet the critical block is derived from is
// the CSS a client running scripts applies. A <style> or <link> inside
// <noscript> is raw text for such a client (the lexer still parses it as
// markup), so collecting it put no-JS-only rules into the block every browser
// is served.
std::vector<std::string> Hrefs(const HtmlScanResult& result) {
  std::vector<std::string> out;
  out.reserve(result.stylesheets.size());
  for (const auto& s : result.stylesheets) out.push_back(s.href);
  return out;
}

TEST(HtmlScannerTest, SkipsNoscriptStyle) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head><style>.a{color:red}</style>"
      "<noscript><style>.n{display:block!important}</style></noscript>"
      "<style>.b{color:blue}</style></head>"
      "<body><noscript><style>.m{}</style></noscript><p>x</p></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ(".a{color:red}\n.b{color:blue}", result.inline_css);
}

TEST(HtmlScannerTest, SkipsNoscriptStylesheetLink) {
  HtmlScanner scanner;
  HtmlScanResult result =
      scanner.Scan("http://example.com/",
                   "<html><head><link rel=\"stylesheet\" href=\"/a.css\">"
                   "<noscript><link rel=\"stylesheet\" href=\"/n.css\">"
                   "</noscript></head><body></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ(std::vector<std::string>{"/a.css"}, Hrefs(result));
}

// The element list the critical-CSS extractor matches against is
// the page a browser running scripts renders. A <noscript> is raw text there,
// and <template>, <noembed> and <noframes> content never renders, so neither
// the element nor anything inside it is collected. They are kept aside, at the
// position they would have had, for the template hash; element_index still
// counts them.
TEST(HtmlScannerTest, ElementsInsideNoscriptAreNotCollected) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head><noscript><link rel=\"stylesheet\" href=\"/n.css\">"
      "</noscript></head><body>"
      "<noscript><div class=\"nojs-banner\" id=\"nojs\"><p class=\"nb\">"
      "Enable JS</p></div></noscript>"
      "<div class=\"hero\">Hero</div>"
      "<template><span class=\"tpl\"></span></template>"
      "<NOSCRIPT><img class=\"pixel\" src=\"/p.gif\"></NOSCRIPT>"
      "<noembed><b class=\"ne\"></b></noembed>"
      "<noframes><i class=\"nf\"></i></noframes>"
      "<svg><noscript><text class=\"svgns\"></text></noscript></svg>"
      "<p class=\"after\">x</p></body></html>");
  ASSERT_TRUE(result.success);

  std::vector<std::string> tags;
  tags.reserve(result.elements.size());
  for (const auto& e : result.elements) {
    tags.push_back(e.tag_name);
    for (const auto& cls : e.classes) {
      EXPECT_NE(cls, "nojs-banner");
      EXPECT_NE(cls, "nb");
      EXPECT_NE(cls, "tpl");
      EXPECT_NE(cls, "pixel");
      EXPECT_NE(cls, "ne");
      EXPECT_NE(cls, "nf");
      EXPECT_NE(cls, "svgns");
    }
    EXPECT_NE(e.id, "nojs");
  }
  EXPECT_EQ(tags, (std::vector<std::string>{"html", "head", "body", "div",
                                            "svg", "p"}));

  // html(0) head(1) [noscript(2) link(3)] body(4) [noscript(5) div(6) p(7)]
  // div(8): the hero keeps the index it has with the <noscript> elements
  // counted.
  ASSERT_GE(result.elements.size(), 4u);
  EXPECT_EQ(result.elements[3].element_index, 8);

  // Left-out elements, in document order, at the position they stood.
  std::vector<std::pair<size_t, std::string>> inert;
  inert.reserve(result.inert_elements.size());
  for (const auto& e : result.inert_elements) {
    inert.emplace_back(e.position, e.tag_name);
  }
  EXPECT_EQ(inert, (std::vector<std::pair<size_t, std::string>>{{2, "noscript"},
                                                                {2, "link"},
                                                                {3, "noscript"},
                                                                {3, "div"},
                                                                {3, "p"},
                                                                {4, "template"},
                                                                {4, "span"},
                                                                {4, "NOSCRIPT"},
                                                                {4, "img"},
                                                                {4, "noembed"},
                                                                {4, "b"},
                                                                {4, "noframes"},
                                                                {4, "i"},
                                                                {5, "noscript"},
                                                                {5, "text"}}));
}

// Which <noscript> content changes what a render with scripts
// off shows. Those pages get a salted validation binding and are validated
// again once; the GTM snippet and tracking pixels must not.
TEST(HtmlScannerTest, ClassifiesNoscriptContentThatRendersWithScriptsOff) {
  struct Case {
    const char* name;
    const char* body;
    bool affects;
  };
  const Case cases[] = {
      {"GTM snippet",
       "<noscript><iframe "
       "src=\"https://www.googletagmanager.com/ns.html?id=GTM-X\" "
       "height=\"0\" width=\"0\" style=\"display:none;visibility:hidden\">"
       "</iframe></noscript>",
       false},
      {"tracking pixel",
       "<noscript><img height=\"1\" width=\"1\" style=\"display:none\" "
       "src=\"https://www.facebook.com/tr?id=1&ev=PageView\"/></noscript>",
       false},
      {"meta description and script",
       "<noscript><meta name=description "
       "content=\"x\"><script>x()</script></noscript>",
       false},
      {"meta refresh",
       "<noscript><meta http-equiv=refresh "
       "content=\"0;url=/nojs\"></noscript>",
       true},
      {"meta refresh, uppercase",
       "<noscript><META HTTP-EQUIV=\"Refresh\" "
       "content=\"5\"></noscript>",
       true},
      {"whitespace only", "<noscript>\n  </noscript>", false},
      {"worker's own fallback copy",
       "<link rel=\"preload\" as=\"style\" href=\"/a.css\" "
       "data-pagespeed-async=\"\" data-pagespeed-media=\"all\">"
       "<noscript data-pagespeed-async-fallback=\"\"><link rel=\"stylesheet\" "
       "href=\"/a.css\" data-pagespeed-async-fallback=\"\"></noscript>",
       false},
      {"loadCSS twin",
       "<link rel=\"preload\" as=\"style\" href=\"/a.css\" "
       "onload=\"this.rel='stylesheet'\"><noscript><link rel=\"stylesheet\" "
       "href=\"/a.css\"></noscript>",
       false},
      {"in svg", "<svg><noscript><text>x</text></noscript></svg>", false},
      {"in template", "<template><noscript><p>x</p></noscript></template>",
       false},
      {"banner", "<noscript><div class=\"nojs\">Enable JS</div></noscript>",
       true},
      {"text", "<noscript>Please enable JavaScript</noscript>", true},
      {"style", "<noscript><style>.hero{display:none}</style></noscript>",
       true},
      {"style in a hidden element",
       "<noscript><div hidden><style>.h{}</style></div></noscript>", true},
      {"stylesheet link",
       "<noscript><link rel=\"stylesheet\" href=\"/n.css\">"
       "</noscript>",
       true},
      {"lazy-load image fallback",
       "<noscript><img src=\"/hero.jpg\" width=\"800\" height=\"400\">"
       "</noscript>",
       true},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    HtmlScanner scanner;
    HtmlScanResult result =
        scanner.Scan("http://example.com/",
                     absl::StrCat("<html><head></head><body>", c.body,
                                  "<div class=\"hero\">x</div></body></html>"));
    ASSERT_TRUE(result.success);
    EXPECT_EQ(result.noscript_affects_render, c.affects);
  }
}

TEST(HtmlScannerTest, SkipsInertSubtreesAndForeignStyleAndLink) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head><template><style>.t{}</style>"
      "<link rel=\"stylesheet\" href=\"/t.css\"></template></head><body>"
      "<noembed><style>.e{}</style>"
      "<link rel=\"stylesheet\" href=\"/e.css\"></noembed>"
      "<noframes><style>.f{}</style></noframes>"
      "<math><style>.m{}</style></math>"
      // An SVG <style> or <link> is an SVG element, not an HTML one: its
      // content is markup, not the page's CSS.
      "<svg><style>.s{fill:red}</style>"
      "<link rel=\"stylesheet\" href=\"/s.css\"></svg>"
      "<link rel=\"stylesheet\" href=\"/body.css\"></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ("", result.inline_css);
  EXPECT_EQ(std::vector<std::string>{"/body.css"}, Hrefs(result));
}

// The parser reads inline SVG and MathML as browsers do: a <style> there is an
// SVG or MathML element whose content is markup, so it is neither inline CSS
// for the critical block nor a stylesheet source for the combined CSS and the
// layer order, wherever it stands in foreign content.
TEST(HtmlScannerTest, ForeignStyleIsNotPageCss) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head></head><body>"
      "<svg><style>.s{fill:red}</style><g><style>.g{}</style></g></svg>"
      "<math><mrow><style>.m{}</style></mrow></math>"
      "<svg><desc><svg><style>.d{}</style></svg></desc></svg>"
      "<math><mi><mglyph><style>.mg{}</style></mglyph></mi></math>"
      "<math><annotation-xml><style>.ax{}</style></annotation-xml></math>"
      "<style>.page{}</style></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ(".page{}", result.inline_css);
  ASSERT_EQ(result.stylesheet_sources.size(), 1u);
  EXPECT_EQ(result.stylesheet_sources[0].css, ".page{}");
}

// Inside an integration point (SVG foreignObject, desc and title; MathML mi,
// mo, mn, ms and mtext; annotation-xml with an HTML encoding) elements are
// HTML again: a <style> or stylesheet <link> there applies to the document.
TEST(HtmlScannerTest, HtmlStyleAndLinkInIntegrationPointsApply) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head></head><body>"
      "<svg><foreignObject><style>.fo{}</style>"
      "<link rel=\"stylesheet\" href=\"/fo.css\"></foreignObject></svg>"
      "<math><mi><style>.mi{}</style></mi>"
      "<annotation-xml encoding=\"text/html\">"
      "<link rel=\"stylesheet\" href=\"/ax.css\"></annotation-xml></math>"
      "</body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ(".fo{}\n.mi{}", result.inline_css);
  EXPECT_EQ((std::vector<std::string>{"/fo.css", "/ax.css"}), Hrefs(result));
}

// A <noscript>, <template>, <noembed> or <noframes> in inline SVG or MathML
// stays out of `elements` with what it holds, as in HTML content.
TEST(HtmlScannerTest, LeavesForeignNoscriptAndTemplateOutOfElements) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><body><svg><noscript><text class=\"svgns\"></text></noscript>"
      "<template><g class=\"svgtpl\"></g></template></svg>"
      "<math><noembed><mi class=\"mathne\"></mi></noembed>"
      "<noframes><mn></mn></noframes></math></body></html>");
  ASSERT_TRUE(result.success);
  std::vector<std::string> tags;
  tags.reserve(result.elements.size());
  for (const auto& e : result.elements) tags.push_back(e.tag_name);
  EXPECT_EQ(tags, (std::vector<std::string>{"html", "body", "svg", "math"}));
  std::vector<std::string> inert;
  inert.reserve(result.inert_elements.size());
  for (const auto& e : result.inert_elements) inert.push_back(e.tag_name);
  EXPECT_EQ(inert,
            (std::vector<std::string>{"noscript", "text", "template", "g",
                                      "noembed", "mi", "noframes", "mn"}));
}

// An <svg> or <iframe> inside an integration point is an HTML-placed replaced
// element again, so its width before author CSS is read like any other.
TEST(HtmlScannerTest, ReplacedElementsInIntegrationPointsMayExceedAPhone) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><body><svg><foreignObject><svg class=\"fo\"></svg>"
      "<iframe class=\"fi\" width=\"560\"></iframe></foreignObject>"
      "<g><svg class=\"nested\"></svg></g></svg></body></html>");
  ASSERT_TRUE(result.success);
  auto wide = [&](const std::string& cls) -> std::optional<bool> {
    for (const auto& e : result.elements) {
      for (const auto& c : e.classes) {
        if (c == cls) return e.may_exceed_viewport;
      }
    }
    return std::nullopt;
  };
  EXPECT_EQ(wide("fo"), true) << "an svg inside foreignObject";
  EXPECT_EQ(wide("fi"), true) << "an iframe inside foreignObject";
  EXPECT_EQ(wide("nested"), false) << "an svg inside an svg";
}

TEST(HtmlScannerTest, SkipsNestedNonDocumentSubtrees) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head></head><body>"
      "<template><noscript><style>.tn{}</style></noscript></template>"
      "<noscript><template><style>.nt{}</style></template></noscript>"
      "<div><noscript><p><style>.deep{}</style></p></noscript></div>"
      // Closed subtrees do not leak: this one is collected.
      "<style>.after{}</style></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ(".after{}", result.inline_css);
  EXPECT_TRUE(result.stylesheets.empty());

  // SVG inside a <noscript>: the parser passes the rest of the page through
  // as text, so nothing after it is collected either.
  result = scanner.Scan(
      "http://example.com/",
      "<html><head></head><body>"
      "<noscript><div><svg><style>.ns{}</style></svg></div></noscript>"
      "<style>.after{}</style></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ("", result.inline_css);
}

// A `type` the browser does not treat as CSS: the element is ignored, so its
// bytes are not the page's CSS (Tailwind's browser build reads
// <style type="text/tailwindcss"> itself; LESS sources are compiled by
// script).
TEST(HtmlScannerTest, SkipsStyleAndLinkWithANonCssType) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head>"
      "<style type=\"text/tailwindcss\">@theme{--x:1}</style>"
      "<style type=\"text/plain\">.p{}</style>"
      "<style type=\"text/css; charset=utf-8\">.params{}</style>"
      "<style type=\"TEXT/CSS\">.a{}</style>"
      "<style type=\"\">.b{}</style>"
      "<style>.c{}</style>"
      "<link rel=\"stylesheet/less\" type=\"text/x-less\" href=\"/s.less\">"
      "<link rel=\"stylesheet\" type=\"text/x-less\" href=\"/t.less\">"
      "<link rel=\"stylesheet\" type=\"text/plain\" href=\"/p.txt\">"
      "<link rel=\"stylesheet\" type=\"text/css\" href=\"/a.css\">"
      "<link rel=\"stylesheet\" type=\"Text/CSS; charset=utf-8\" "
      "href=\"/b.css\">"
      "<link rel=\"stylesheet\" href=\"/c.css\">"
      "</head><body></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ(".a{}\n.b{}\n.c{}", result.inline_css);
  EXPECT_EQ((std::vector<std::string>{"/a.css", "/b.css", "/c.css"}),
            Hrefs(result));
}

// The loadCSS pattern: the author preloads the sheet and an onload handler
// flips that same element's rel to stylesheet; the <noscript> link is the
// sheet's only declaration. The sheet applies to a client running scripts,
// where the PRELOAD stands, so it is counted once, at the preload's position,
// with the preload's href and (when the preload has none) the twin's media.
constexpr char kOnload[] = " onload=\"this.onload=null;this.rel='stylesheet'\"";

TEST(HtmlScannerTest, CountsLoadCssSheetOnceAtThePreload) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      std::string("<html><head><link rel=\"stylesheet\" href=\"/first.css\">"
                  "<link rel=\"preload\" as=\"style\" href=\"/a.css\"") +
          kOnload +
          ">"
          // An applying sheet between the preload and its twin: the browser
          // applies a.css (at the preload) before b.css.
          "<link rel=\"stylesheet\" href=\"/b.css\">"
          "<noscript><link rel=\"stylesheet\" href=\"/a.css\" media=\"screen\">"
          "</noscript>"
          // The same twin again: still one sheet.
          "<noscript><link rel=\"stylesheet\" href=\"/a.css\"></noscript>"
          // Twin before its preload: the sheet sits at the preload.
          "<noscript><link rel=\"stylesheet\" href=\"/late.css\"></noscript>"
          "<link rel=\"stylesheet\" href=\"/c.css\">"
          "<link rel=\"PRELOAD\" as=\"STYLE\" href=\"/late.css\"" +
          kOnload +
          ">"
          // A twin whose sheet an applying link already declares: that link
          // is the declaration, the preload adds nothing.
          "<link rel=\"preload\" as=\"style\" href=\"/d.css\"" +
          kOnload +
          ">"
          "<noscript><link rel=\"stylesheet\" href=\"/d.css\"></noscript>"
          "<link rel=\"stylesheet\" href=\"/d.css\">"
          "</head><body></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ((std::vector<std::string>{"/first.css", "/a.css", "/b.css",
                                      "/c.css", "/late.css", "/d.css"}),
            Hrefs(result));
  ASSERT_EQ(6u, result.stylesheets.size());
  EXPECT_EQ("screen", result.stylesheets[1].media);
}

// What does NOT make a <noscript> twin count: a preload no script applies (no
// onload), the worker's own hint, a preload that is itself inside <noscript>,
// and no preload at all. Each would pull a no-JS-only sheet into the block.
TEST(HtmlScannerTest, NoscriptTwinNeedsAScriptLoadedPreload) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      std::string(
          "<html><head>"
          "<link rel=\"preload\" as=\"style\" href=\"/plain.css\">"
          "<noscript><link rel=\"stylesheet\" href=\"/plain.css\"></noscript>"
          "<link rel=\"preload\" as=\"style\" href=\"/h.css\" "
          "data-pagespeed-hint=\"\"") +
          kOnload +
          ">"
          "<noscript><link rel=\"stylesheet\" href=\"/h.css\"></noscript>"
          "<noscript><link rel=\"preload\" as=\"style\" href=\"/n.css\"" +
          kOnload +
          ">"
          "<link rel=\"stylesheet\" href=\"/n.css\"></noscript>"
          "<noscript><link rel=\"stylesheet\" href=\"/alone.css\"></noscript>"
          "</head><body></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_TRUE(result.stylesheets.empty()) << Hrefs(result).size();
}

// Under a cross-host <base href> the page host's absolute
// spelling of a root-relative href is a different sheet, so it is not the
// preload's twin (the preload is not counted) and, as a <noscript> stylesheet
// no applying link declares, it changes the no-JS render; the CDN spelling is
// the same sheet on both counts. Before the fix the identities were the other
// way round: the scanner stamped the page's host on the hostless href.
TEST(HtmlScannerTest, CrossHostBaseResolvesHostlessSheetsAgainstTheBase) {
  HtmlScanner scanner;
  const std::string head =
      "<html><head><base href=\"https://cdn.example.com/assets/\">";
  auto preload_with_twin = [&](std::string_view twin) {
    return scanner.Scan(
        "http://example.com/",
        absl::StrCat(head, "<link rel=\"preload\" as=\"style\" href=\"/a.css\"",
                     kOnload, "><noscript><link rel=\"stylesheet\" href=\"",
                     twin, "\"></noscript></head><body></body></html>"));
  };
  HtmlScanResult cdn = preload_with_twin("https://cdn.example.com/a.css");
  ASSERT_TRUE(cdn.success);
  EXPECT_EQ(std::vector<std::string>{"/a.css"}, Hrefs(cdn));
  EXPECT_FALSE(cdn.noscript_affects_render);
  HtmlScanResult page_host = preload_with_twin("http://example.com/a.css");
  ASSERT_TRUE(page_host.success);
  EXPECT_TRUE(page_host.stylesheets.empty()) << Hrefs(page_host)[0];
  EXPECT_TRUE(page_host.noscript_affects_render);

  auto declared_with_noscript = [&](std::string_view noscript_href) {
    return scanner.Scan(
        "http://example.com/",
        absl::StrCat(head, "<link rel=\"stylesheet\" href=\"/a.css\">",
                     "<noscript><link rel=\"stylesheet\" href=\"",
                     noscript_href,
                     "\"></noscript></head><body></body></html>"));
  };
  HtmlScanResult cdn_declared =
      declared_with_noscript("https://cdn.example.com/a.css");
  ASSERT_TRUE(cdn_declared.success);
  EXPECT_EQ(std::vector<std::string>{"/a.css"}, Hrefs(cdn_declared));
  EXPECT_FALSE(cdn_declared.noscript_affects_render);
  HtmlScanResult page_host_declared =
      declared_with_noscript("http://example.com/a.css");
  ASSERT_TRUE(page_host_declared.success);
  EXPECT_TRUE(page_host_declared.noscript_affects_render);
}

// The preload and its twin are matched as the sheet they fetch, not as
// strings: a relative, a root-relative and an absolute same-host spelling of
// one sheet are one sheet, resolved against the document's <base>. A hostless
// spelling takes the base URL's host, as the browser resolves it: under a
// cross-host <base href> a root-relative href is the CDN's sheet;
// a root-relative <base href> keeps the page's host, a
// protocol-relative one has its own.
TEST(HtmlScannerTest, LoadCssTwinMatchesTheResolvedSheet) {
  HtmlScanner scanner;
  const struct {
    const char* page;
    const char* head;
    const char* preload;
    const char* twin;
  } kCases[] = {
      {"http://example.com/", "", "/css/a.css", "css/a.css"},
      {"http://example.com/", "", "http://example.com/a.css", "/a.css"},
      {"http://example.com/", "", "//EXAMPLE.com/a.css#x", "./a.css"},
      {"http://example.com/p/page.html", "", "../a.css", "/a.css"},
      {"http://example.com/", "<base href=\"/sub/\">", "a.css", "/sub/a.css"},
      {"http://example.com/", "<base href=\"/sub/\">",
       "http://example.com/sub/a.css", "a.css"},
      {"http://example.com/", "<base href=\"https://cdn.example.com/assets/\">",
       "/css/a.css", "https://cdn.example.com/css/a.css"},
      {"http://example.com/", "<base href=\"https://cdn.example.com/assets/\">",
       "css/a.css", "//CDN.example.com/assets/css/a.css"},
      {"http://example.com/", "<base href=\"//cdn.example.com/\">", "/a.css",
       "https://cdn.example.com/a.css"},
  };
  for (const auto& c : kCases) {
    HtmlScanResult result = scanner.Scan(
        c.page, std::string("<html><head>") + c.head +
                    "<link rel=\"preload\" as=\"style\" href=\"" + c.preload +
                    "\"" + kOnload +
                    "><noscript><link rel=\"stylesheet\" href=\"" + c.twin +
                    "\"></noscript></head><body></body></html>");
    ASSERT_TRUE(result.success);
    EXPECT_EQ(std::vector<std::string>{c.preload}, Hrefs(result))
        << c.page << " " << c.preload << " vs " << c.twin;
  }

  // And a spelling of the same sheet already declared by an applying link
  // stops the preload counting a second time.
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      std::string("<html><head><link rel=\"stylesheet\" href=\"css/a.css\">"
                  "<link rel=\"preload\" as=\"style\" href=\"/css/a.css\"") +
          kOnload +
          "><noscript><link rel=\"stylesheet\" "
          "href=\"http://example.com/css/a.css\"></noscript>"
          "</head><body></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_EQ(std::vector<std::string>{"css/a.css"}, Hrefs(result));

  // A different host is a different sheet.
  result = scanner.Scan(
      "http://example.com/",
      std::string("<html><head>"
                  "<link rel=\"preload\" as=\"style\" "
                  "href=\"http://cdn.example.net/a.css\"") +
          kOnload +
          "><noscript><link rel=\"stylesheet\" href=\"/a.css\"></noscript>"
          "</head><body></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_TRUE(result.stylesheets.empty());
}

// A <noscript> sheet's origin is not render-blocking for a client running
// scripts, so it does not outrank a real render-blocking origin.
TEST(HtmlScannerTest, NoscriptStylesheetOriginIsNotRenderBlocking) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head>"
      "<noscript><link rel=\"stylesheet\" href=\"https://ns.example/a.css\">"
      "</noscript>"
      "<link rel=\"preload\" as=\"font\" href=\"https://f1.example/f.woff2\">"
      "<link rel=\"preload\" as=\"font\" href=\"https://f2.example/f.woff2\">"
      "<link rel=\"preload\" as=\"font\" href=\"https://f3.example/f.woff2\">"
      "<link rel=\"stylesheet\" href=\"https://rb.example/b.css\">"
      "</head><body></body></html>");
  ASSERT_TRUE(result.success);
  ASSERT_EQ(4u, result.third_party_origins.size());
  EXPECT_EQ("https://rb.example", result.third_party_origins[0].origin);
  EXPECT_EQ("https://ns.example", result.third_party_origins[1].origin);
}

// The scan of the worker's own output must equal the scan of the raw page
// (the template hash and the combined stylesheet are keyed on it). The
// deferral's <noscript> twin is never a second source, and neither is an
// author <noscript> sheet on either pass.
TEST(HtmlScannerTest, ReprocessedOutputScansLikeTheRawPage) {
  HtmlScanner scanner;
  const std::string raw =
      "<html><head><link rel=\"stylesheet\" href=\"/a.css\">"
      "<noscript><style>.n{}</style>"
      "<link rel=\"stylesheet\" href=\"/n.css\"></noscript>"
      "<style>.b{}</style></head><body><p>x</p></body></html>";
  const std::string reprocessed =
      "<html><head><style data-pagespeed-critical=\"\">.b{}</style>"
      "<link rel=\"preload\" href=\"/a.css\" as=\"style\" "
      "data-pagespeed-media=\"all\" data-pagespeed-async=\"\">"
      "<script src=\"/.pagespeed/async-css.js\" defer "
      "data-pagespeed-async-loader=\"\"></script>"
      "<noscript data-pagespeed-async-fallback=\"\">"
      "<link rel=\"stylesheet\" href=\"/a.css\" "
      "data-pagespeed-async-fallback=\"\"></noscript>"
      "<noscript><style>.n{}</style>"
      "<link rel=\"stylesheet\" href=\"/n.css\"></noscript>"
      "<style>.b{}</style></head><body><p>x</p></body></html>";
  // Output of a build that still deferred the author's <noscript> link: the
  // link became a deferred primary inside <noscript>, with a nested twin.
  const std::string legacy =
      "<html><head><link rel=\"stylesheet\" href=\"/a.css\">"
      "<noscript><style>.n{}</style>"
      "<link rel=\"preload\" href=\"/n.css\" as=\"style\" "
      "data-pagespeed-media=\"all\" data-pagespeed-async=\"\">"
      "<noscript data-pagespeed-async-fallback=\"\">"
      "<link rel=\"stylesheet\" href=\"/n.css\" "
      "data-pagespeed-async-fallback=\"\"></noscript></noscript>"
      "<style>.b{}</style></head><body><p>x</p></body></html>";
  for (const std::string& html : {raw, reprocessed, legacy}) {
    HtmlScanResult result = scanner.Scan("http://example.com/", html);
    ASSERT_TRUE(result.success);
    EXPECT_EQ(std::vector<std::string>{"/a.css"}, Hrefs(result)) << html;
    // Browsers end the legacy page's outer <noscript> at the nested twin's
    // end tag, so the parser passes the rest through from there and the
    // <style> after it is not collected.
    EXPECT_EQ(html == legacy ? "" : ".b{}", result.inline_css) << html;
  }
}

TEST(HtmlScannerTest, IgnoresNonStylesheetLinks) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<link rel=\"icon\" href=\"/favicon.ico\">"
      "<link rel=\"preload\" href=\"/font.woff2\">"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_TRUE(result.stylesheets.empty());
}

TEST(HtmlScannerTest, CollectsInlineCss) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<style>.container { max-width: 1200px; }</style>"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ(".container { max-width: 1200px; }", result.inline_css);
}

TEST(HtmlScannerTest, CollectsMultipleInlineStyleTags) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<style>.a { color: red; }</style>"
      "<style>.b { color: blue; }</style>"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  // Multiple style blocks should be joined with newlines
  EXPECT_EQ(".a { color: red; }\n.b { color: blue; }", result.inline_css);
}

TEST(HtmlScannerTest, TracksDepthCorrectly) {
  HtmlScanner scanner;
  std::string html =
      "<html>"
      "<body>"
      "<div>"
      "<p>Text</p>"
      "</div>"
      "</body>"
      "</html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(4u, result.elements.size());

  EXPECT_EQ("html", result.elements[0].tag_name);
  EXPECT_EQ(0, result.elements[0].depth);

  EXPECT_EQ("body", result.elements[1].tag_name);
  EXPECT_EQ(1, result.elements[1].depth);

  EXPECT_EQ("div", result.elements[2].tag_name);
  EXPECT_EQ(2, result.elements[2].depth);

  EXPECT_EQ("p", result.elements[3].tag_name);
  EXPECT_EQ(3, result.elements[3].depth);
}

TEST(HtmlScannerTest, HandlesNestedElements) {
  HtmlScanner scanner;
  std::string html =
      "<section id=\"hero\" class=\"header-section\">"
      "<div class=\"container\">"
      "<nav class=\"main-nav\">"
      "<ul><li><a href=\"/\">Home</a></li></ul>"
      "</nav>"
      "</div>"
      "</section>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(6u, result.elements.size());

  // section
  EXPECT_EQ("section", result.elements[0].tag_name);
  EXPECT_EQ("hero", result.elements[0].id);
  ASSERT_EQ(1u, result.elements[0].classes.size());
  EXPECT_EQ("header-section", result.elements[0].classes[0]);

  // div.container
  EXPECT_EQ("div", result.elements[1].tag_name);
  ASSERT_EQ(1u, result.elements[1].classes.size());
  EXPECT_EQ("container", result.elements[1].classes[0]);

  // nav.main-nav
  EXPECT_EQ("nav", result.elements[2].tag_name);
  ASSERT_EQ(1u, result.elements[2].classes.size());
  EXPECT_EQ("main-nav", result.elements[2].classes[0]);
}

TEST(HtmlScannerTest, HandlesElementsWithoutAttributes) {
  HtmlScanner scanner;
  HtmlScanResult result =
      scanner.Scan("http://example.com/", "<p>Plain paragraph</p>");

  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.elements.size());
  EXPECT_EQ("p", result.elements[0].tag_name);
  EXPECT_TRUE(result.elements[0].id.empty());
  EXPECT_TRUE(result.elements[0].classes.empty());
}

TEST(HtmlScannerTest, AssignsElementIndexesSequentially) {
  HtmlScanner scanner;
  std::string html = "<div></div><span></span><p></p><a></a>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(4u, result.elements.size());
  EXPECT_EQ(0, result.elements[0].element_index);
  EXPECT_EQ(1, result.elements[1].element_index);
  EXPECT_EQ(2, result.elements[2].element_index);
  EXPECT_EQ(3, result.elements[3].element_index);
}

TEST(HtmlScannerTest, HandlesWhitespaceInClassAttribute) {
  HtmlScanner scanner;
  // Test various whitespace characters between classes
  HtmlScanResult result =
      scanner.Scan("http://example.com/",
                   "<div class=\"  a  \t  b  \n  c  \">Content</div>");

  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.elements.size());
  ASSERT_EQ(3u, result.elements[0].classes.size());
  EXPECT_EQ("a", result.elements[0].classes[0]);
  EXPECT_EQ("b", result.elements[0].classes[1]);
  EXPECT_EQ("c", result.elements[0].classes[2]);
}

TEST(HtmlScannerTest, ScanMultipleCalls) {
  // Test that multiple scan calls work correctly
  HtmlScanner scanner;

  HtmlScanResult result1 =
      scanner.Scan("http://a.com/", "<div id=\"a\"></div>");
  EXPECT_TRUE(result1.success);
  EXPECT_EQ("a", result1.elements[0].id);

  HtmlScanResult result2 =
      scanner.Scan("http://b.com/", "<div id=\"b\"></div>");
  EXPECT_TRUE(result2.success);
  EXPECT_EQ("b", result2.elements[0].id);
}

TEST(HtmlScannerTest, HandlesCompleteHtmlDocument) {
  HtmlScanner scanner;
  std::string html =
      "<!DOCTYPE html>\n"
      "<html lang=\"en\">\n"
      "<head>\n"
      "<meta charset=\"UTF-8\">\n"
      "<title>Test Page</title>\n"
      "<link rel=\"stylesheet\" href=\"/styles.css\">\n"
      "<style>body { margin: 0; }</style>\n"
      "</head>\n"
      "<body>\n"
      "<header id=\"header\" class=\"site-header\">\n"
      "<nav class=\"main-nav\">Nav</nav>\n"
      "</header>\n"
      "<main class=\"content\">Main content</main>\n"
      "<footer>Footer</footer>\n"
      "</body>\n"
      "</html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);

  // Check stylesheets
  ASSERT_EQ(1u, result.stylesheets.size());
  EXPECT_EQ("/styles.css", result.stylesheets[0].href);

  // Check inline CSS
  EXPECT_EQ("body { margin: 0; }", result.inline_css);

  // Check that key elements are found
  bool found_header = false;
  bool found_nav = false;
  bool found_main = false;
  bool found_footer = false;

  for (const auto& elem : result.elements) {
    if (elem.tag_name == "header" && elem.id == "header") {
      found_header = true;
      EXPECT_EQ(1u, elem.classes.size());
      EXPECT_EQ("site-header", elem.classes[0]);
    }
    if (elem.tag_name == "nav" && !elem.classes.empty() &&
        elem.classes[0] == "main-nav") {
      found_nav = true;
    }
    if (elem.tag_name == "main") {
      found_main = true;
    }
    if (elem.tag_name == "footer") {
      found_footer = true;
    }
  }

  EXPECT_TRUE(found_header);
  EXPECT_TRUE(found_nav);
  EXPECT_TRUE(found_main);
  EXPECT_TRUE(found_footer);
}

// ========== LCP Candidate Detection Tests ==========

TEST(HtmlScannerTest, DetectsLcpCandidateInHeroSection) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div>Some content</div>"
      "<section class=\"hero\">"
      "<img src=\"/images/hero.jpg\">"
      "</section>"
      "<img src=\"/images/other.jpg\">"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/hero.jpg", result.lcp_candidate.src);
}

TEST(HtmlScannerTest, DetectsLcpCandidateInHeader) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<header>"
      "<img src=\"/images/logo.png\">"
      "</header>"
      "<img src=\"/images/content.jpg\">"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/logo.png", result.lcp_candidate.src);
}

TEST(HtmlScannerTest, FallsBackToFirstBodyImg) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div><img src=\"/images/first.jpg\"></div>"
      "<div><img src=\"/images/second.jpg\"></div>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/first.jpg", result.lcp_candidate.src);
}

TEST(HtmlScannerTest, HeroCandidateOverridesFallback) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div><img src=\"/images/first.jpg\"></div>"
      "<section class=\"hero-banner\">"
      "<img src=\"/images/hero.jpg\">"
      "</section>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/hero.jpg", result.lcp_candidate.src)
      << "Hero candidate should override the fallback first-img candidate";
}

TEST(HtmlScannerTest, SkipsDataUrlsForLcp) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<img src=\"data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP\">"
      "<img src=\"/images/real.jpg\">"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/real.jpg", result.lcp_candidate.src)
      << "data: URLs should be skipped for LCP candidate";
}

TEST(HtmlScannerTest, NoLcpCandidateWithoutImages) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div>Just text content</div>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_TRUE(result.lcp_candidate.src.empty());
}

TEST(HtmlScannerTest, DetectsLcpInArticleTag) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<article>"
      "<img src=\"/images/article-hero.jpg\">"
      "</article>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/article-hero.jpg", result.lcp_candidate.src);
}

TEST(HtmlScannerTest, DetectsLcpBySrcset) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<section class=\"hero\">"
      "<img src=\"/images/hero.jpg\" srcset=\"/images/hero-2x.jpg 2x\">"
      "</section>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/hero.jpg", result.lcp_candidate.src);
  EXPECT_EQ("/images/hero-2x.jpg 2x", result.lcp_candidate.srcset);
}

// ========== M1: LCP sizes attribute detection ==========

TEST(HtmlScannerTest, DetectsLcpWithSizes) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<section class=\"hero\">"
      "<img src=\"hero.jpg\" "
      "srcset=\"hero-800.jpg 800w\" "
      "sizes=\"(max-width: 600px) 100vw, 50vw\">"
      "</section>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("hero.jpg", result.lcp_candidate.src);
  EXPECT_EQ("hero-800.jpg 800w", result.lcp_candidate.srcset);
  EXPECT_EQ("(max-width: 600px) 100vw, 50vw", result.lcp_candidate.sizes);
}

// ========== M2: Hero class word-boundary matching ==========

TEST(HtmlScannerTest, SuperheroClassNotTreatedAsHero) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div class=\"superhero-card\"><img src=\"villain.jpg\"></div>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  // "superhero-card" should NOT match hero pattern; the image should be
  // selected only as the first-body-img fallback, not as a hero candidate.
  EXPECT_EQ("villain.jpg", result.lcp_candidate.src);
}

TEST(HtmlScannerTest, HeroPrefixWithHyphenMatches) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div><img src=\"other.jpg\"></div>"
      "<section class=\"hero-section\"><img src=\"real-hero.jpg\"></section>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  // "hero-section" should match as hero (prefix + hyphen)
  EXPECT_EQ("real-hero.jpg", result.lcp_candidate.src)
      << "hero-section class should be detected as hero container";
}

TEST(HtmlScannerTest, CookiebannerNotTreatedAsHero) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div class=\"cookiebanner\"><img src=\"close.png\"></div>"
      "<div><img src=\"real.jpg\"></div>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  // "cookiebanner" should NOT match "banner" pattern; fallback picks first img
  EXPECT_EQ("close.png", result.lcp_candidate.src)
      << "cookiebanner should not be treated as hero; first img is fallback";
}

TEST(HtmlScannerTest, CaseInsensitiveHeroClass) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div><img src=\"other.jpg\"></div>"
      "<section class=\"HERO\"><img src=\"upper.jpg\"></section>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("upper.jpg", result.lcp_candidate.src)
      << "HERO (uppercase) should match as hero container";
}

TEST(HtmlScannerTest, DetectsLcpInMainTag) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<main><img src=\"main-hero.jpg\"></main>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("main-hero.jpg", result.lcp_candidate.src)
      << "<main> should be detected as hero container";
}

TEST(HtmlScannerTest, NestedHeroContainerPropagates) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<main><section class=\"hero\"><div class=\"wrapper\">"
      "<img src=\"deep.jpg\">"
      "</div></section></main>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("deep.jpg", result.lcp_candidate.src)
      << "Hero ancestor status should propagate through nested containers";
}

TEST(HtmlScannerTest, MultipleHeroSectionsPicksFirst) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<section class=\"hero\"><img src=\"first-hero.jpg\"></section>"
      "<section class=\"hero\"><img src=\"second-hero.jpg\"></section>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("first-hero.jpg", result.lcp_candidate.src)
      << "First hero section image should be selected";
}

// ========== <picture> and non-LCP image handling ==========

TEST(HtmlScannerTest, LcpCandidateInsidePictureIsFlagged) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<section class=\"hero\"><picture>"
      "<source srcset=\"/images/hero.avif\" type=\"image/avif\">"
      "<img src=\"/images/hero.jpg\">"
      "</picture></section>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/hero.jpg", result.lcp_candidate.src);
  EXPECT_TRUE(result.lcp_candidate.in_picture)
      << "An <img> child of <picture> must be flagged: a <source> sibling "
         "may win selection, so preloading its src risks a double download";
}

TEST(HtmlScannerTest, LcpCandidateOutsidePictureNotFlagged) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<section class=\"hero\"><img src=\"/images/hero.jpg\"></section>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/hero.jpg", result.lcp_candidate.src);
  EXPECT_FALSE(result.lcp_candidate.in_picture);
}

TEST(HtmlScannerTest, LcpFallbackSkipsTrackingPixel) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<img src=\"/pixel.gif\" width=\"1\" height=\"1\">"
      "<img src=\"/images/real.jpg\">"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/real.jpg", result.lcp_candidate.src)
      << "A 1x1 beacon must not become the LCP candidate";
}

TEST(HtmlScannerTest, LcpHeroSkipsHiddenImage) {
  HtmlScanner scanner;
  std::string html =
      "<html><body><section class=\"hero\">"
      "<img src=\"/spacer.gif\" hidden>"
      "<img src=\"/lazy-placeholder.png\" style=\"display: none\">"
      "<img src=\"/images/hero.jpg\">"
      "</section></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("/images/hero.jpg", result.lcp_candidate.src)
      << "hidden / display:none images are not rendered and must not "
         "become the LCP candidate";
}

// A browser running scripts never creates an <img> inside
// <noscript> (its content is raw text there), so such an image cannot be the
// LCP element, and a preload or Early Hint for it fetches an image the page
// never shows. Here the hero container holds a <noscript> image and no
// placeholder before it (a no-JS fallback for a CSS background, say), so the
// next real image is the candidate; with the src-less placeholder in front it
// is the script-loaded hero, pinned by LcpHeroOnlyInsideNoscript. The
// candidate's element_index stays comparable with `elements`: the inert
// elements advance it like any other.
TEST(HtmlScannerTest, LcpSkipsImgInsideNoscript) {
  HtmlScanner scanner;
  HtmlScanResult result =
      scanner.Scan("http://example.com/",
                   "<html><body>"
                   "<div class=\"hero\">"
                   "<noscript><img src=\"/hero-noscript.jpg\" width=\"1200\" "
                   "height=\"600\"></noscript>"
                   "</div>"
                   "<main><img id=\"real\" src=\"/real.jpg\"></main>"
                   "</body></html>");

  ASSERT_TRUE(result.success);
  EXPECT_EQ("/real.jpg", result.lcp_candidate.src)
      << "the <noscript> image is not created by a scripting browser";
  EXPECT_FALSE(result.lcp_candidate.script_loaded_hero);
  // html(0) body(1) div(2) [noscript(3) img(4)] main(5) img(6).
  EXPECT_EQ(result.lcp_candidate.element_index, 6);
  bool found = false;
  for (const auto& e : result.elements) {
    if (e.id == "real") {
      found = true;
      EXPECT_EQ(e.element_index, result.lcp_candidate.element_index);
    }
  }
  EXPECT_TRUE(found);
}

// The script-loaded hero. The hero container holds a
// lazy-load placeholder (an <img> without src that the loader fills in) and
// its <noscript> copy, nothing else. The <noscript> image is never the
// candidate, and the page gets no candidate at all rather
// than the next image, which is probably below the fold: the hero is what the
// browser paints largest (Chromium 145 reports the loader-filled <img> as its
// LCP entry), and the markup does not say which bytes the loader fetches.
TEST(HtmlScannerTest, LcpHeroOnlyInsideNoscript) {
  HtmlScanner scanner;
  const std::string hero =
      "<div class=\"hero\">"
      "<img data-src=\"/hero.jpg\" class=\"lazy\">"
      "<noscript><img src=\"/hero.jpg\" width=\"1200\" height=\"600\">"
      "</noscript>"
      "</div>";

  HtmlScanResult none = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body>", hero, "<p>text</p></body></html>"));
  ASSERT_TRUE(none.success);
  EXPECT_TRUE(none.lcp_candidate.src.empty())
      << "got " << none.lcp_candidate.src;
  EXPECT_EQ(none.lcp_candidate.element_index, -1);
  EXPECT_TRUE(none.lcp_candidate.script_loaded_hero);

  HtmlScanResult next = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body>", hero,
                   "<div><img id=\"below\" src=\"/below.jpg\"></div>"
                   "</body></html>"));
  ASSERT_TRUE(next.success);
  EXPECT_TRUE(next.lcp_candidate.src.empty())
      << "the image after a script-loaded hero is not the candidate, got "
      << next.lcp_candidate.src;
  EXPECT_EQ(next.lcp_candidate.element_index, -1);
  EXPECT_TRUE(next.lcp_candidate.script_loaded_hero);

  // The decision drops a fallback found before the hero (a real hero image
  // would have overridden it) and rules out every image in a container that
  // was already open: here the <main> around everything, so /below.jpg and
  // /aside.jpg are not hinted either.
  HtmlScanResult wrapped = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body>"
                   "<div class=\"nav\"><img src=\"/logo.png\"></div>"
                   "<main>",
                   hero,
                   "<div><img src=\"/below.jpg\"></div>"
                   "<div class=\"grid\"><img src=\"/aside.jpg\"></div>"
                   "</main>"
                   "</body></html>"));
  ASSERT_TRUE(wrapped.success);
  EXPECT_TRUE(wrapped.lcp_candidate.src.empty())
      << "got " << wrapped.lcp_candidate.src;
  EXPECT_TRUE(wrapped.lcp_candidate.script_loaded_hero);

  // A hero container opened after the decision is new ground: its eligible
  // image is the candidate, and the decision is withdrawn.
  HtmlScanResult later_hero = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body>", hero,
                   "<div><img src=\"/below.jpg\"></div>"
                   "<section><img id=\"later\" src=\"/section.jpg\"></section>"
                   "</body></html>"));
  ASSERT_TRUE(later_hero.success);
  EXPECT_EQ("/section.jpg", later_hero.lcp_candidate.src);
  EXPECT_FALSE(later_hero.lcp_candidate.script_loaded_hero);
  // html(0) body(1) div(2) img(3) [noscript(4) img(5)] div(6) img(7)
  // section(8) img(9).
  EXPECT_EQ(later_hero.lcp_candidate.element_index, 9);
}

// <header> and every <section> are hero containers, so a
// lazy-loaded logo with its <noscript> copy alone in the <header> must not
// silence the real hero in the <section> or <main> after it. The decision
// made at the header's close yields to an eligible image whose innermost hero
// container was opened after the decision, whatever its depth, but not to one
// in a container already open at the decision.
TEST(HtmlScannerTest, LazyLogoInHeaderDoesNotSilenceTheRealHero) {
  HtmlScanner scanner;
  const std::string header =
      "<header><a href=\"/\"><img data-src=\"/logo.png\" class=\"lazy\"></a>"
      "<noscript><img src=\"/logo.png\"></noscript></header>";

  HtmlScanResult section =
      scanner.Scan("http://example.com/",
                   absl::StrCat("<html><body>", header,
                                "<section class=\"hero\"><img id=\"real\" "
                                "src=\"/real-hero.jpg\"></section>"
                                "</body></html>"));
  ASSERT_TRUE(section.success);
  EXPECT_EQ("/real-hero.jpg", section.lcp_candidate.src);
  EXPECT_FALSE(section.lcp_candidate.script_loaded_hero);
  // html(0) body(1) header(2) a(3) img(4) [noscript(5) img(6)] section(7)
  // img(8).
  EXPECT_EQ(section.lcp_candidate.element_index, 8);
  bool found = false;
  for (const auto& e : section.elements) {
    if (e.id == "real") {
      found = true;
      EXPECT_EQ(e.element_index, section.lcp_candidate.element_index);
    }
  }
  EXPECT_TRUE(found);

  HtmlScanResult main_after =
      scanner.Scan("http://example.com/",
                   absl::StrCat("<html><body>", header,
                                "<main><img src=\"/real-hero.jpg\"></main>"
                                "</body></html>"));
  ASSERT_TRUE(main_after.success);
  EXPECT_EQ("/real-hero.jpg", main_after.lcp_candidate.src);
  EXPECT_FALSE(main_after.lcp_candidate.script_loaded_hero);

  // The later container has to be a hero container: an image in a plain
  // <div> after the header is the fallback the decision rules out.
  HtmlScanResult plain_div = scanner.Scan(
      "http://example.com/", absl::StrCat("<html><body>", header,
                                          "<div><img src=\"/below.jpg\"></div>"
                                          "</body></html>"));
  ASSERT_TRUE(plain_div.success);
  EXPECT_TRUE(plain_div.lcp_candidate.src.empty())
      << "got " << plain_div.lcp_candidate.src;
  EXPECT_TRUE(plain_div.lcp_candidate.script_loaded_hero);

  // "Opened after the decision" is about when the container opened, at any
  // depth. A sibling <section> inside the same <main> is such a container
  // (its own landmark says hero, and this includes a content section below
  // the fold), while an image directly in that <main> is not (pinned above,
  // `wrapped` in LcpHeroOnlyInsideNoscript).
  HtmlScanResult nested = scanner.Scan(
      "http://example.com/",
      "<html><body><main>"
      "<div class=\"hero\"><img data-src=\"/hero.jpg\" class=\"lazy\">"
      "<noscript><img src=\"/hero.jpg\"></noscript></div>"
      "<section class=\"features\"><img src=\"/feature.jpg\"></section>"
      "</main></body></html>");
  ASSERT_TRUE(nested.success);
  EXPECT_EQ("/feature.jpg", nested.lcp_candidate.src);
  EXPECT_FALSE(nested.lcp_candidate.script_loaded_hero);

  // A fresh sibling container shallower than the decided one is fresh all
  // the same (review R1): the decision is made at the nested container's
  // close, and the <section> after its wrapper opened later.
  HtmlScanResult shallower = scanner.Scan(
      "http://example.com/",
      "<html><body>"
      "<main><div class=\"hero\"><img data-src=\"/hero.jpg\" class=\"lazy\">"
      "<noscript><img src=\"/hero.jpg\"></noscript></div></main>"
      "<section class=\"hero\"><img src=\"/real-hero.jpg\"></section>"
      "</body></html>");
  ASSERT_TRUE(shallower.success);
  EXPECT_EQ("/real-hero.jpg", shallower.lcp_candidate.src);
  EXPECT_FALSE(shallower.lcp_candidate.script_loaded_hero);

  HtmlScanResult banner_wrapper = scanner.Scan(
      "http://example.com/",
      "<html><body>"
      "<header><div class=\"banner\"><a href=\"/\"><img data-src=\"/logo.png\" "
      "class=\"lazy\"></a><noscript><img src=\"/logo.png\"></noscript></div>"
      "</header>"
      "<section class=\"hero\"><img src=\"/real-hero.jpg\"></section>"
      "</body></html>");
  ASSERT_TRUE(banner_wrapper.success);
  EXPECT_EQ("/real-hero.jpg", banner_wrapper.lcp_candidate.src);
  EXPECT_FALSE(banner_wrapper.lcp_candidate.script_loaded_hero);

  // The outer <section>'s own image /x.jpg is in a container already open at
  // the decision and stays ruled out; the next <section> is fresh and its
  // /y.jpg is the candidate.
  HtmlScanResult outer_then_sibling = scanner.Scan(
      "http://example.com/",
      "<html><body>"
      "<section><section><img data-src=\"/hero.jpg\" class=\"lazy\">"
      "<noscript><img src=\"/hero.jpg\"></noscript></section>"
      "<img src=\"/x.jpg\"></section>"
      "<section><img src=\"/y.jpg\"></section>"
      "</body></html>");
  ASSERT_TRUE(outer_then_sibling.success);
  EXPECT_EQ("/y.jpg", outer_then_sibling.lcp_candidate.src);
  EXPECT_FALSE(outer_then_sibling.lcp_candidate.script_loaded_hero);

  // The <img>'s own hero class is not a container that could hold the
  // <noscript> copy: such a placeholder starts nothing.
  HtmlScanResult own_class =
      scanner.Scan("http://example.com/",
                   "<html><body>"
                   "<img class=\"hero lazy\" data-src=\"/hero.jpg\">"
                   "<noscript><img src=\"/hero.jpg\"></noscript>"
                   "<div><img src=\"/below.jpg\"></div>"
                   "</body></html>");
  ASSERT_TRUE(own_class.success);
  EXPECT_EQ("/below.jpg", own_class.lcp_candidate.src);
  EXPECT_FALSE(own_class.lcp_candidate.script_loaded_hero);
}

// The rule is narrow. A lazy-load placeholder outside a hero
// container, or one without the <noscript> copy, or one whose container also
// holds an eligible image of its own, is not a script-loaded hero: the next
// eligible image (or that image) is the candidate, as before.
TEST(HtmlScannerTest, LazyPlaceholderOutsideHeroKeepsTheNextImage) {
  HtmlScanner scanner;

  // Not in a hero container: the placeholder's <div> has no hero class and
  // no landmark ancestor.
  HtmlScanResult not_hero = scanner.Scan(
      "http://example.com/",
      "<html><body>"
      "<div class=\"slot\">"
      "<img data-src=\"/ad.jpg\" class=\"lazy\">"
      "<noscript><img src=\"/ad.jpg\" width=\"300\" height=\"250\">"
      "</noscript>"
      "</div>"
      "<div><img id=\"real\" src=\"/real.jpg\"></div>"
      "</body></html>");
  ASSERT_TRUE(not_hero.success);
  EXPECT_EQ("/real.jpg", not_hero.lcp_candidate.src);
  EXPECT_FALSE(not_hero.lcp_candidate.script_loaded_hero);
  // html(0) body(1) div(2) img(3) [noscript(4) img(5)] div(6) img(7).
  EXPECT_EQ(not_hero.lcp_candidate.element_index, 7);
  bool found = false;
  for (const auto& e : not_hero.elements) {
    if (e.id == "real") {
      found = true;
      EXPECT_EQ(e.element_index, not_hero.lcp_candidate.element_index);
    }
  }
  EXPECT_TRUE(found);

  // In a hero container but without the <noscript> copy: not the pattern.
  HtmlScanResult no_twin =
      scanner.Scan("http://example.com/",
                   "<html><body>"
                   "<div class=\"hero\"><img data-src=\"/hero.jpg\" "
                   "class=\"lazy\"></div>"
                   "<div><img src=\"/next.jpg\"></div>"
                   "</body></html>");
  ASSERT_TRUE(no_twin.success);
  EXPECT_EQ("/next.jpg", no_twin.lcp_candidate.src);
  EXPECT_FALSE(no_twin.lcp_candidate.script_loaded_hero);

  // The hero container holds an eligible image of its own after the
  // placeholder: that image is the hero candidate.
  HtmlScanResult own_image =
      scanner.Scan("http://example.com/",
                   "<html><body>"
                   "<section class=\"hero\">"
                   "<img data-src=\"/deco.jpg\" class=\"lazy\">"
                   "<noscript><img src=\"/deco.jpg\"></noscript>"
                   "<img src=\"/hero.jpg\">"
                   "</section>"
                   "<div><img src=\"/below.jpg\"></div>"
                   "</body></html>");
  ASSERT_TRUE(own_image.success);
  EXPECT_EQ("/hero.jpg", own_image.lcp_candidate.src);
  EXPECT_FALSE(own_image.lcp_candidate.script_loaded_hero);

  // A page without any placeholder whose first eligible image is simply
  // later in the document gets that image, exactly as before.
  HtmlScanResult plain = scanner.Scan("http://example.com/",
                                      "<html><body>"
                                      "<div class=\"hero\"><h1>Title</h1></div>"
                                      "<div><img src=\"/later.jpg\"></div>"
                                      "</body></html>");
  ASSERT_TRUE(plain.success);
  EXPECT_EQ("/later.jpg", plain.lcp_candidate.src);
  EXPECT_FALSE(plain.lcp_candidate.script_loaded_hero);
}

// What counts as a lazy-load placeholder. No usable src (absent,
// empty or a data: stand-in) plus a data-* attribute naming the real source
// or a lazy-loader class; the <noscript> copy follows it in the same hero
// container. A src-less <img> with neither marker is not one. Since the
// stand-in placeholder rule an
// <img> with a lazy data attribute and a real src is one too once the copy's
// src differs (`/plain.jpg` here; LazyPlaceholderStandInSrc has the shapes),
// while a lazy class alone leaves a real src the hero.
TEST(HtmlScannerTest, LazyPlaceholderShapes) {
  HtmlScanner scanner;
  auto scan = [&](std::string_view img) {
    return scanner.Scan(
        "http://example.com/",
        absl::StrCat("<html><body><header>", img,
                     "<noscript><img src=\"/hero.jpg\"></noscript></header>"
                     "<div><img src=\"/below.jpg\"></div></body></html>"));
  };

  for (std::string_view img : {
           "<img data-lazy-src=\"/hero.jpg\">",
           "<img data-srcset=\"/hero.jpg 1200w\" data-sizes=\"auto\">",
           "<img data-original=\"/hero.jpg\">",
           "<img src=\"\" data-src=\"/hero.jpg\">",
           "<img src=\"data:image/gif;base64,R0lGOD\" data-src=\"/hero.jpg\">",
           "<img class=\"lazyload\" data-bg=\"/hero.jpg\">",
           "<img class=\"img-fluid lazy-img\">",
           "<img src=\"/plain.jpg\" data-src=\"/hero.jpg\">",
       }) {
    HtmlScanResult result = scan(img);
    ASSERT_TRUE(result.success);
    EXPECT_TRUE(result.lcp_candidate.script_loaded_hero) << img;
    EXPECT_TRUE(result.lcp_candidate.src.empty()) << img;
  }

  for (std::string_view img : {
           "<img alt=\"no source at all\">",
           "<img class=\"lazysizes-off\">",
           "<img src=\"/plain.jpg\" class=\"lazy\">",
           "<img src=\"/hero.jpg\" data-src=\"/hero.jpg\">",
       }) {
    HtmlScanResult result = scan(img);
    ASSERT_TRUE(result.success);
    EXPECT_FALSE(result.lcp_candidate.script_loaded_hero) << img;
    EXPECT_FALSE(result.lcp_candidate.src.empty()) << img;
  }

  // A hidden placeholder (the markup says it does not render) is not the
  // hero, so it starts nothing.
  HtmlScanResult hidden = scan("<img data-src=\"/hero.jpg\" hidden>");
  ASSERT_TRUE(hidden.success);
  EXPECT_FALSE(hidden.lcp_candidate.script_loaded_hero);
  EXPECT_EQ("/below.jpg", hidden.lcp_candidate.src);
}

// A lazy-load placeholder may carry a real-looking src. A
// stand-in file name (`/blank.gif`) next to a lazy data attribute is a
// placeholder outright, twin or not; any other src with a lazy data attribute
// is the candidate as before until its <noscript> copy turns out to carry a
// different src, which withdraws it. The twin leg applies inside a hero
// container, where the pattern lives; outside one only the name leg does.
TEST(HtmlScannerTest, LazyPlaceholderStandInSrc) {
  HtmlScanner scanner;
  const std::string twin = "<noscript><img src=\"/hero.jpg\"></noscript>";
  const std::string below = "<div><img src=\"/below.jpg\"></div>";

  // The issue's fixture (review probe P3b): before the fix /blank.gif was the
  // candidate and got the preload.
  HtmlScanResult blank = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img src=\"/blank.gif\" data-src=\"/hero.jpg\" "
                   "class=\"lazy\">",
                   twin, "</div>", below, "</body></html>"));
  ASSERT_TRUE(blank.success);
  EXPECT_TRUE(blank.lcp_candidate.src.empty()) << blank.lcp_candidate.src;
  EXPECT_EQ(blank.lcp_candidate.element_index, -1);
  EXPECT_TRUE(blank.lcp_candidate.script_loaded_hero);

  // A stand-in name without the twin is still a placeholder: the next
  // eligible image is the candidate, as for a src-less one (index pinned).
  HtmlScanResult named_no_twin =
      scanner.Scan("http://example.com/",
                   absl::StrCat("<html><body><div class=\"hero\">"
                                "<img src=\"/img/placeholder-300x200.png\" "
                                "data-src=\"/hero.jpg\"></div>",
                                below, "</body></html>"));
  ASSERT_TRUE(named_no_twin.success);
  EXPECT_EQ("/below.jpg", named_no_twin.lcp_candidate.src);
  EXPECT_FALSE(named_no_twin.lcp_candidate.script_loaded_hero);
  // html(0) body(1) div(2) img(3) div(4) img(5).
  EXPECT_EQ(named_no_twin.lcp_candidate.element_index, 5);

  // The name leg, token by token: whole stand-in names, sizes and numbers
  // match; a name that merely contains such a word does not.
  for (std::string_view src : {
           "/blank.gif",
           "/assets/Placeholder.PNG?v=3",
           "/lazy_pixel.svg#x",
           "/1x1.png",
           "/transparent-1x1.gif",
           "/spacer2.gif",
           "/loading.gif",
           "https://cdn.example.com/i/lazy-placeholder-640x360.jpg",
       }) {
    EXPECT_TRUE(IsLazyStandInSrc(src)) << src;
  }
  for (std::string_view src : {
           "/lazy-river.jpg",
           "/hero-loading-dock.jpg",
           "/blankets.jpg",
           "/placeholder/hero.jpg",
           "/img/300x200.jpg",
           "/.gif",
           "",
       }) {
    EXPECT_FALSE(IsLazyStandInSrc(src)) << src;
  }

  // A lazy data attribute with a real src and no twin stays the candidate,
  // exactly as before (index pinned).
  HtmlScanResult real_no_twin = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img src=\"/hero-lqip.jpg\" data-src=\"/hero.jpg\"></div>",
                   below, "</body></html>"));
  ASSERT_TRUE(real_no_twin.success);
  EXPECT_EQ("/hero-lqip.jpg", real_no_twin.lcp_candidate.src);
  EXPECT_FALSE(real_no_twin.lcp_candidate.script_loaded_hero);
  EXPECT_EQ(real_no_twin.lcp_candidate.element_index, 3);

  // With a twin whose src differs, the twin names the real image and the
  // <img> was a stand-in: no candidate.
  HtmlScanResult real_twin = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img src=\"/hero-lqip.jpg\" data-src=\"/hero.jpg\">",
                   twin, "</div>", below, "</body></html>"));
  ASSERT_TRUE(real_twin.success);
  EXPECT_TRUE(real_twin.lcp_candidate.src.empty())
      << real_twin.lcp_candidate.src;
  EXPECT_TRUE(real_twin.lcp_candidate.script_loaded_hero);

  // A twin with the same src confirms nothing: the <img> is the hero. "Same"
  // is the resolved reference, so an absolute spelling of the page's own
  // URL, or a `./` one, is the same image; a different
  // query is not known to be.
  for (std::string_view twin_src : {
           "/hero.jpg",
           "http://example.com/hero.jpg",
           "HTTP://EXAMPLE.COM/hero.jpg#top",
           "./hero.jpg",
           "//example.com/hero.jpg",
       }) {
    HtmlScanResult same_twin = scanner.Scan(
        "http://example.com/",
        absl::StrCat("<html><body><div class=\"hero\">"
                     "<img src=\"/hero.jpg\" data-src=\"/hero.jpg\">"
                     "<noscript><img src=\"",
                     twin_src, "\"></noscript></div>", below,
                     "</body></html>"));
    ASSERT_TRUE(same_twin.success);
    EXPECT_EQ("/hero.jpg", same_twin.lcp_candidate.src) << twin_src;
    EXPECT_FALSE(same_twin.lcp_candidate.script_loaded_hero) << twin_src;
    EXPECT_EQ(same_twin.lcp_candidate.element_index, 3) << twin_src;
  }
  HtmlScanResult query_twin = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img src=\"/hero.jpg\" data-src=\"/hero.jpg\">"
                   "<noscript><img src=\"/hero.jpg?v=2\"></noscript></div>",
                   below, "</body></html>"));
  ASSERT_TRUE(query_twin.success);
  EXPECT_TRUE(query_twin.lcp_candidate.script_loaded_hero);

  // Under a cross-host <base href> a root-relative src fetches from the
  // base's host, as the browser resolves it: the CDN spelling of the same
  // path is the same image, the page host's is not.
  auto with_base = [&](std::string_view twin_src) {
    return scanner.Scan(
        "http://example.com/",
        absl::StrCat("<html><head><base href=\"https://cdn.example.com/"
                     "assets/\"></head><body><div class=\"hero\">"
                     "<img src=\"/hero.jpg\" data-src=\"/hero.jpg\">"
                     "<noscript><img src=\"",
                     twin_src, "\"></noscript></div>", below,
                     "</body></html>"));
  };
  HtmlScanResult cdn_twin = with_base("https://cdn.example.com/hero.jpg");
  ASSERT_TRUE(cdn_twin.success);
  EXPECT_EQ("/hero.jpg", cdn_twin.lcp_candidate.src);
  EXPECT_FALSE(cdn_twin.lcp_candidate.script_loaded_hero);
  HtmlScanResult page_host_twin = with_base("http://example.com/hero.jpg");
  ASSERT_TRUE(page_host_twin.success);
  EXPECT_TRUE(page_host_twin.lcp_candidate.script_loaded_hero)
      << page_host_twin.lcp_candidate.src;
  // A root-relative <base href> has no host of its own, so a hostless src
  // keeps the page's host: the page host's spelling is the same image.
  HtmlScanResult sub_base_twin = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><head><base href=\"/sub/\"></head><body>"
                   "<div class=\"hero\">"
                   "<img src=\"/hero.jpg\" data-src=\"/hero.jpg\">"
                   "<noscript><img src=\"http://example.com/hero.jpg\">"
                   "</noscript></div>",
                   below, "</body></html>"));
  ASSERT_TRUE(sub_base_twin.success);
  EXPECT_EQ("/hero.jpg", sub_base_twin.lcp_candidate.src);
  EXPECT_FALSE(sub_base_twin.lcp_candidate.script_loaded_hero);

  // The copy has to be plausible: a <noscript> image the markup declares
  // invisible (a tracking pixel's no-JS fallback in the same landmark, a
  // hidden image) is not the author's copy of the hero, so the <img> stays
  // the candidate. Before the review fix the pixel
  // confirmed the pattern and the page got no candidate.
  for (std::string_view page : {
           "<html><body><main>"
           "<img src=\"/hero.jpg\" data-src=\"/hero.jpg\" class=\"lazyload\">"
           "<p>text</p><noscript><img src=\"https://px.example/tr?id=1\" "
           "width=\"1\" height=\"1\"></noscript></main></body></html>",
           "<html><body><div class=\"hero\">"
           "<img src=\"/hero.jpg\" data-src=\"/hero.jpg\">"
           "<noscript><img src=\"/other.jpg\" hidden></noscript></div>"
           "<div><img src=\"/below.jpg\"></div></body></html>",
       }) {
    HtmlScanResult pixel = scanner.Scan("http://example.com/", page);
    ASSERT_TRUE(pixel.success);
    EXPECT_EQ("/hero.jpg", pixel.lcp_candidate.src) << page;
    EXPECT_FALSE(pixel.lcp_candidate.script_loaded_hero) << page;
    EXPECT_EQ(pixel.lcp_candidate.element_index, 3) << page;
  }
  // The same for a src-less placeholder: a 1x1 copy is no
  // copy, so the pattern is not confirmed and the next image is the
  // candidate, as for a placeholder without a copy (review probe P22, which
  // gave no candidate before).
  HtmlScanResult pixel_copy = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img data-src=\"/hero.jpg\" class=\"lazy\">"
                   "<noscript><img src=\"/px.gif\" width=\"1\" height=\"1\">"
                   "</noscript></div>",
                   below, "</body></html>"));
  ASSERT_TRUE(pixel_copy.success);
  EXPECT_EQ("/below.jpg", pixel_copy.lcp_candidate.src);
  EXPECT_FALSE(pixel_copy.lcp_candidate.script_loaded_hero);

  // A lazy class alone says nothing about where the real source is: with a
  // real src the <img> is the hero, twin or not, even when the name looks
  // like a stand-in (the rule asks for the data attribute).
  HtmlScanResult class_only =
      scanner.Scan("http://example.com/",
                   absl::StrCat("<html><body><div class=\"hero\">"
                                "<img src=\"/blank.gif\" class=\"lazy\">",
                                twin, "</div>", below, "</body></html>"));
  ASSERT_TRUE(class_only.success);
  EXPECT_EQ("/blank.gif", class_only.lcp_candidate.src);
  EXPECT_FALSE(class_only.lcp_candidate.script_loaded_hero);

  // The container holds an eligible image of its own after the withdrawn
  // stand-in: that image is the hero candidate, as for a src-less placeholder.
  HtmlScanResult own_image = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img src=\"/hero-lqip.jpg\" data-src=\"/hero.jpg\">",
                   twin, "<img src=\"/real.jpg\"></div>", below,
                   "</body></html>"));
  ASSERT_TRUE(own_image.success);
  EXPECT_EQ("/real.jpg", own_image.lcp_candidate.src);
  EXPECT_FALSE(own_image.lcp_candidate.script_loaded_hero);
  // html(0) body(1) div(2) img(3) [noscript(4) img(5)] img(6).
  EXPECT_EQ(own_image.lcp_candidate.element_index, 6);

  // An eligible image before the twin arrives keeps the stand-in as the
  // candidate (the container holds more than the placeholder, so the pattern
  // is off, and the stand-in was the first eligible image), as before.
  HtmlScanResult image_before_twin = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img src=\"/hero-lqip.jpg\" data-src=\"/hero.jpg\">"
                   "<img src=\"/real.jpg\">",
                   twin, "</div>", below, "</body></html>"));
  ASSERT_TRUE(image_before_twin.success);
  EXPECT_EQ("/hero-lqip.jpg", image_before_twin.lcp_candidate.src);
  EXPECT_FALSE(image_before_twin.lcp_candidate.script_loaded_hero);

  // Outside a hero container the name leg applies (the stand-in is skipped
  // and the next image is the candidate, as for a src-less placeholder), the
  // twin leg does not (a real src with a lazy data attribute stays the
  // fallback candidate).
  HtmlScanResult outside_named = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"slot\">"
                   "<img src=\"/blank.gif\" data-src=\"/ad.jpg\">"
                   "<noscript><img src=\"/ad.jpg\"></noscript></div>",
                   below, "</body></html>"));
  ASSERT_TRUE(outside_named.success);
  EXPECT_EQ("/below.jpg", outside_named.lcp_candidate.src);
  EXPECT_FALSE(outside_named.lcp_candidate.script_loaded_hero);
  HtmlScanResult outside_real = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"slot\">"
                   "<img src=\"/ad-lqip.jpg\" data-src=\"/ad.jpg\">"
                   "<noscript><img src=\"/ad.jpg\"></noscript></div>",
                   below, "</body></html>"));
  ASSERT_TRUE(outside_real.success);
  EXPECT_EQ("/ad-lqip.jpg", outside_real.lcp_candidate.src);
  EXPECT_FALSE(outside_real.lcp_candidate.script_loaded_hero);

  // A fallback found before the hero is dropped by the decision, as for a
  // src-less placeholder.
  HtmlScanResult with_logo = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"nav\"><img src=\"/logo.png\">"
                   "</div><div class=\"hero\">"
                   "<img src=\"/blank.gif\" data-src=\"/hero.jpg\">",
                   twin, "</div>", below, "</body></html>"));
  ASSERT_TRUE(with_logo.success);
  EXPECT_TRUE(with_logo.lcp_candidate.src.empty())
      << with_logo.lcp_candidate.src;
  EXPECT_TRUE(with_logo.lcp_candidate.script_loaded_hero);
}

// A small eligible image inside the placeholder's hero
// container (an icon in the call-to-action) neither cancels the script-loaded
// hero pattern nor becomes the candidate. Small is a declared width x height
// under kSmallImageAreaPx2 (10,000: below 100x100); an image whose size is
// unknown or at the threshold cancels the pattern as before. On a page
// without the <noscript> copy, or without a placeholder at all, the icon is
// what the first-eligible-image rule picked before and still does.
TEST(HtmlScannerTest, SmallIconInsideLazyHeroIsNotTheCandidate) {
  HtmlScanner scanner;
  const std::string ph =
      "<img data-src=\"/hero.jpg\" class=\"lazy\">"
      "<noscript><img src=\"/hero.jpg\" width=\"1200\" height=\"600\">"
      "</noscript>";
  const std::string below = "<div><img src=\"/below.jpg\"></div>";
  auto icon = [](std::string_view attrs) {
    return absl::StrCat("<div class=\"cta\"><img src=\"/icon.png\" ", attrs,
                        "></div>");
  };

  // The issue's fixtures (review probes P15b and P15): before the fix
  // /icon.png was the candidate.
  for (std::string_view attrs : {
           "width=\"48\" height=\"48\"",
           "width=\"16\" height=\"16\"",
           "width=\"99\" height=\"99\"",
           "width=\"200\" height=\"40\"",
           "width=\"48px\" height=\" 48 \"",
           "style=\"width: 48px; height: 48px\"",
           "style=\"width:48px\" height=\"48\"",
           "style=\"width:600px;width:48px\" height=\"48\"",
       }) {
    HtmlScanResult result = scanner.Scan(
        "http://example.com/",
        absl::StrCat("<html><body><div class=\"hero\">", ph, icon(attrs),
                     "</div>", below, "</body></html>"));
    ASSERT_TRUE(result.success);
    EXPECT_TRUE(result.lcp_candidate.src.empty())
        << attrs << " got " << result.lcp_candidate.src;
    EXPECT_EQ(result.lcp_candidate.element_index, -1) << attrs;
    EXPECT_TRUE(result.lcp_candidate.script_loaded_hero) << attrs;
  }

  // At or above the threshold, or without a declared size on both axes, the
  // image is the container's own and cancels the pattern as before.
  for (std::string_view attrs : {
           "width=\"100\" height=\"100\"",
           "width=\"200\" height=\"50\"",
           "width=\"48\"",
           "alt=\"icon\"",
           "width=\"50%\" height=\"48\"",
           "style=\"width:auto\" width=\"48\" height=\"48\"",
           "style=\"max-width:48px\" width=\"48\"",
       }) {
    HtmlScanResult result = scanner.Scan(
        "http://example.com/",
        absl::StrCat("<html><body><div class=\"hero\">", ph, icon(attrs),
                     "</div>", below, "</body></html>"));
    ASSERT_TRUE(result.success);
    EXPECT_EQ("/icon.png", result.lcp_candidate.src) << attrs;
    EXPECT_FALSE(result.lcp_candidate.script_loaded_hero) << attrs;
  }

  // The icon before the copy is tolerated too.
  HtmlScanResult icon_first = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img data-src=\"/hero.jpg\" class=\"lazy\">",
                   icon("width=\"48\" height=\"48\""),
                   "<noscript><img src=\"/hero.jpg\"></noscript></div>", below,
                   "</body></html>"));
  ASSERT_TRUE(icon_first.success);
  EXPECT_TRUE(icon_first.lcp_candidate.src.empty())
      << icon_first.lcp_candidate.src;
  EXPECT_TRUE(icon_first.lcp_candidate.script_loaded_hero);

  // The general ranking is untouched: without a placeholder, an icon that is
  // the first eligible image in the hero container is the candidate exactly
  // as before (index pinned).
  HtmlScanResult no_placeholder = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\"><h1>Title</h1>",
                   icon("width=\"48\" height=\"48\""), "</div>", below,
                   "</body></html>"));
  ASSERT_TRUE(no_placeholder.success);
  EXPECT_EQ("/icon.png", no_placeholder.lcp_candidate.src);
  EXPECT_FALSE(no_placeholder.lcp_candidate.script_loaded_hero);
  // html(0) body(1) div(2) h1(3) div(4) img(5).
  EXPECT_EQ(no_placeholder.lcp_candidate.element_index, 5);

  // With a placeholder but no copy the pattern is not confirmed, and the icon
  // is the candidate as before: set aside, then taken at the container's
  // close (index pinned), or when a larger image of the container's own
  // arrives (that image is not the first eligible one).
  HtmlScanResult no_twin =
      scanner.Scan("http://example.com/",
                   absl::StrCat("<html><body><div class=\"hero\">"
                                "<img data-src=\"/hero.jpg\" class=\"lazy\">",
                                icon("width=\"48\" height=\"48\""), "</div>",
                                below, "</body></html>"));
  ASSERT_TRUE(no_twin.success);
  EXPECT_EQ("/icon.png", no_twin.lcp_candidate.src);
  EXPECT_FALSE(no_twin.lcp_candidate.script_loaded_hero);
  // html(0) body(1) div(2) img(3) div(4) img(5).
  EXPECT_EQ(no_twin.lcp_candidate.element_index, 5);
  HtmlScanResult no_twin_then_big = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img data-src=\"/hero.jpg\" class=\"lazy\">",
                   icon("width=\"48\" height=\"48\""),
                   "<img src=\"/big.jpg\"></div>", below, "</body></html>"));
  ASSERT_TRUE(no_twin_then_big.success);
  EXPECT_EQ("/icon.png", no_twin_then_big.lcp_candidate.src);
  EXPECT_FALSE(no_twin_then_big.lcp_candidate.script_loaded_hero);

  // With the copy seen, a larger image of the container's own cancels the
  // pattern and is the candidate; the icon stays set aside.
  HtmlScanResult twin_then_big = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">", ph,
                   icon("width=\"48\" height=\"48\""),
                   "<img src=\"/big.jpg\"></div>", below, "</body></html>"));
  ASSERT_TRUE(twin_then_big.success);
  EXPECT_EQ("/big.jpg", twin_then_big.lcp_candidate.src);
  EXPECT_FALSE(twin_then_big.lcp_candidate.script_loaded_hero);
  // html(0) body(1) div(2) img(3) [noscript(4) img(5)] div(6) img(7) img(8).
  EXPECT_EQ(twin_then_big.lcp_candidate.element_index, 8);

  // The stand-in shapes get the same tolerance.
  HtmlScanResult stand_in = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img src=\"/blank.gif\" data-src=\"/hero.jpg\">"
                   "<noscript><img src=\"/hero.jpg\"></noscript>",
                   icon("width=\"48\" height=\"48\""), "</div>", below,
                   "</body></html>"));
  ASSERT_TRUE(stand_in.success);
  EXPECT_TRUE(stand_in.lcp_candidate.src.empty()) << stand_in.lcp_candidate.src;
  EXPECT_TRUE(stand_in.lcp_candidate.script_loaded_hero);
  HtmlScanResult lqip = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img src=\"/hero-lqip.jpg\" data-src=\"/hero.jpg\">"
                   "<noscript><img src=\"/hero.jpg\"></noscript>",
                   icon("width=\"48\" height=\"48\""), "</div>", below,
                   "</body></html>"));
  ASSERT_TRUE(lqip.success);
  EXPECT_TRUE(lqip.lcp_candidate.src.empty()) << lqip.lcp_candidate.src;
  EXPECT_TRUE(lqip.lcp_candidate.script_loaded_hero);
  // Without the copy the provisional stand-in is the candidate, not the icon.
  HtmlScanResult lqip_no_twin = scanner.Scan(
      "http://example.com/",
      absl::StrCat("<html><body><div class=\"hero\">"
                   "<img src=\"/hero-lqip.jpg\" data-src=\"/hero.jpg\">",
                   icon("width=\"48\" height=\"48\""), "</div>", below,
                   "</body></html>"));
  ASSERT_TRUE(lqip_no_twin.success);
  EXPECT_EQ("/hero-lqip.jpg", lqip_no_twin.lcp_candidate.src);
  EXPECT_FALSE(lqip_no_twin.lcp_candidate.script_loaded_hero);

  // A hidden image is not small, it is not eligible at all: skipped as
  // before, whatever its size.
  HtmlScanResult hidden =
      scanner.Scan("http://example.com/",
                   absl::StrCat("<html><body><div class=\"hero\">", ph,
                                icon("width=\"400\" height=\"300\" hidden"),
                                "</div>", below, "</body></html>"));
  ASSERT_TRUE(hidden.success);
  EXPECT_TRUE(hidden.lcp_candidate.src.empty()) << hidden.lcp_candidate.src;
  EXPECT_TRUE(hidden.lcp_candidate.script_loaded_hero);
}

// <template>, <noembed> and <noframes> content is never rendered
// either (the scanner's `inert` rule), so an <img> in there is no candidate.
TEST(HtmlScannerTest, LcpSkipsImgInsideTemplateNoembedNoframes) {
  HtmlScanner scanner;
  HtmlScanResult result =
      scanner.Scan("http://example.com/",
                   "<html><body>"
                   "<template><img src=\"/t.jpg\"></template>"
                   "<noembed><img src=\"/ne.jpg\"></noembed>"
                   "<noframes><img src=\"/nf.jpg\"></noframes>"
                   "<img id=\"real\" src=\"/real.jpg\">"
                   "</body></html>");

  ASSERT_TRUE(result.success);
  EXPECT_EQ("/real.jpg", result.lcp_candidate.src);
  // html(0) body(1) [template(2) img(3) noembed(4) img(5) noframes(6)
  // img(7)] img(8).
  EXPECT_EQ(result.lcp_candidate.element_index, 8);
  ASSERT_FALSE(result.elements.empty());
  EXPECT_EQ(result.elements.back().id, "real");
  EXPECT_EQ(result.elements.back().element_index, 8);
}

// A browser's RAWTEXT rule ends the outer <noscript> at the FIRST
// `</noscript>` byte sequence, so Chromium 145 creates /outer.jpg
// (document.images = [/outer.jpg, /real.jpg]). The parser reads a nested
// <noscript> as markup, so it would end the outer one later; it passes the
// rest of the page through as text from the inner end tag instead, and the
// scan picks no candidate from what follows.
TEST(HtmlScannerTest, LcpNestedNoscriptPassesTheRestThrough) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><body>"
      "<noscript><noscript><img src=\"/inner.jpg\"></noscript>"
      "<img src=\"/outer.jpg\" width=\"1200\" height=\"600\"></noscript>"
      "<main><img id=\"real\" src=\"/real.jpg\"></main>"
      "</body></html>");

  ASSERT_TRUE(result.success);
  EXPECT_EQ("", result.lcp_candidate.src);
  EXPECT_EQ(result.lcp_candidate.element_index, -1);
  // html(0) body(1) [noscript(2) noscript(3) img(4)], then text.
  ASSERT_FALSE(result.elements.empty());
  EXPECT_EQ(result.elements.back().element_index, 1);
}

// The fallback considers the first 50 body images; images a
// scripting browser never creates do not use up that window.
TEST(HtmlScannerTest, InertImagesDoNotCountTowardLcpFallbackWindow) {
  HtmlScanner scanner;
  std::string html = "<html><body>";
  for (int i = 0; i < 50; ++i) {
    html += "<noscript><img src=\"/n.jpg\"></noscript>";
  }
  html += "<img src=\"/real.jpg\"></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  ASSERT_TRUE(result.success);
  EXPECT_EQ("/real.jpg", result.lcp_candidate.src);
  // html(0) body(1), then 50 x [noscript img] = 100 inert elements.
  EXPECT_EQ(result.lcp_candidate.element_index, 102);
}

// ========== Third-Party Origin Extraction Tests ==========

TEST(HtmlScannerTest, ExtractsThirdPartyOrigins) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<link rel=\"stylesheet\" href=\"https://cdn.example.com/style.css\">"
      "<script src=\"https://analytics.example.com/track.js\"></script>"
      "</head><body>"
      "<img src=\"https://images.example.com/photo.jpg\">"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(3u, result.third_party_origins.size());
  // Render-blocking resources should come first (stylesheet, sync script).
  EXPECT_EQ("https://cdn.example.com", result.third_party_origins[0].origin);
  EXPECT_EQ("https://analytics.example.com",
            result.third_party_origins[1].origin);
  EXPECT_EQ("https://images.example.com", result.third_party_origins[2].origin);
}

// Preconnect ordering must not flap between the raw and reprocessed passes.
// Origins are emitted best-first (stable_sort on a priority bucket), and a
// cross-origin stylesheet earns the render-blocking bucket. Once deferred, that
// same <link> reads rel="preload" — so unless the classifier recognises the
// deferred primary, the reprocessed pass drops it to the ordinary head-resource
// bucket and the preconnect list comes out in a different ORDER than the raw
// pass produced. Same page, same resources, different hints depending on who
// last processed it.
//
// The <link rel="icon"> is what makes the demotion observable and must come
// FIRST: it is a head resource in both worlds, so on a correct scan the
// stylesheet's higher bucket lifts it above the icon, while a demoted
// stylesheet ties with the icon and the stable sort leaves the icon in front.
// (An image would not work here — body resources sort after head ones either
// way, so the order would be identical under the bug.)
TEST(HtmlScannerTest, DeferredPrimaryKeepsItsRenderBlockingPreconnectRank) {
  HtmlScanner scanner;
  const char* kRawSheet =
      "<link rel=\"stylesheet\" href=\"https://cdn.example.com/style.css\">";
  const char* kDeferredSheet =
      "<link rel=\"preload\" as=\"style\" "
      "href=\"https://cdn.example.com/style.css\" "
      "data-pagespeed-media=\"all\" data-pagespeed-async=\"\">";

  for (const char* sheet : {kRawSheet, kDeferredSheet}) {
    std::string html =
        std::string("<html><head>") +
        "<link rel=\"icon\" href=\"https://icons.example.com/f.ico\">" + sheet +
        "</head><body>Hello</body></html>";

    HtmlScanResult result = scanner.Scan("http://example.com/", html);

    ASSERT_TRUE(result.success) << sheet;
    ASSERT_EQ(2u, result.third_party_origins.size()) << sheet;
    EXPECT_EQ("https://cdn.example.com", result.third_party_origins[0].origin)
        << "the deferred stylesheet's origin must keep the render-blocking "
           "rank it had before deferral, ahead of a mere head resource: "
        << sheet;
    EXPECT_EQ("https://icons.example.com", result.third_party_origins[1].origin)
        << sheet;
  }
}

TEST(HtmlScannerTest, FiltersSameOrigin) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<link rel=\"stylesheet\" href=\"http://example.com/style.css\">"
      "<script src=\"https://cdn.other.com/lib.js\"></script>"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.third_party_origins.size());
  EXPECT_EQ("https://cdn.other.com", result.third_party_origins[0].origin);
}

TEST(HtmlScannerTest, DeduplicatesOrigins) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<link rel=\"stylesheet\" href=\"https://cdn.example.com/a.css\">"
      "<link rel=\"stylesheet\" href=\"https://cdn.example.com/b.css\">"
      "<script src=\"https://cdn.example.com/app.js\"></script>"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.third_party_origins.size());
  EXPECT_EQ("https://cdn.example.com", result.third_party_origins[0].origin);
}

TEST(HtmlScannerTest, CapsOriginsAtFour) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<link rel=\"stylesheet\" href=\"https://cdn1.example.com/a.css\">"
      "<link rel=\"stylesheet\" href=\"https://cdn2.example.com/b.css\">"
      "<script src=\"https://cdn3.example.com/c.js\"></script>"
      "<script src=\"https://cdn4.example.com/d.js\"></script>"
      "<script src=\"https://cdn5.example.com/e.js\"></script>"
      "<script src=\"https://cdn6.example.com/f.js\"></script>"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ(4u, result.third_party_origins.size());
}

TEST(HtmlScannerTest, SkipsRelativeUrlsForOrigins) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<link rel=\"stylesheet\" href=\"/css/style.css\">"
      "<script src=\"/js/app.js\"></script>"
      "</head><body>"
      "<img src=\"/images/photo.jpg\">"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_TRUE(result.third_party_origins.empty())
      << "Relative URLs should not produce origins";
}

TEST(HtmlScannerTest, PrioritizesRenderBlockingResources) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<script defer src=\"https://defer.example.com/d.js\"></script>"
      "<link rel=\"stylesheet\" href=\"https://css.example.com/style.css\">"
      "<script src=\"https://sync.example.com/s.js\"></script>"
      "</head><body>"
      "<img src=\"https://img.example.com/photo.jpg\">"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(4u, result.third_party_origins.size());
  // Render-blocking (stylesheet, sync script) should come before
  // deferred script and body image.
  EXPECT_EQ("https://css.example.com", result.third_party_origins[0].origin);
  EXPECT_EQ("https://sync.example.com", result.third_party_origins[1].origin);
}

TEST(HtmlScannerTest, ProtocolRelativeOrigins) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<script src=\"//cdn.example.com/lib.js\"></script>"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.third_party_origins.size());
  // The page's scheme, as the browser fetches it.
  EXPECT_EQ("http://cdn.example.com", result.third_party_origins[0].origin);

  // On a page whose scheme is not known (a hostless page URL) it stays
  // protocol-relative.
  HtmlScanResult hostless = scanner.Scan("/", html);
  ASSERT_EQ(1u, hostless.third_party_origins.size());
  EXPECT_EQ("//cdn.example.com", hostless.third_party_origins[0].origin);
}

// Under a path page URL with the page's scheme and host known, a
// protocol-relative reference to the page's own host is not a third-party
// origin, so it takes none of the preconnect slots.
TEST(HtmlScannerTest, OwnHostIsNoThirdPartyOriginUnderAPathPageUrl) {
  HtmlScanner scanner;
  const std::string html =
      "<html><head>"
      "<script src=\"//example.com/x.js\"></script>"
      "<script src=\"https://EXAMPLE.com:443/y.js\"></script>"
      "<script src=\"//cdn.example.org/z.js\"></script>"
      "</head><body></body></html>";
  HtmlScanResult result =
      scanner.Scan("/a/p.html", html, "https", "example.com");
  ASSERT_TRUE(result.success);
  ASSERT_EQ(1u, result.third_party_origins.size());
  EXPECT_EQ("https://cdn.example.org", result.third_party_origins[0].origin);
}

// A decoded request path stays on the page's host. A reference that names no
// host of its own stays on the page's host and gives no origin hint, whether
// or not the scan resolves it ("https:y.js" is resolved: it has a scheme).
TEST(HtmlScannerTest, DecodedPathGivesNoForeignOriginHint) {
  HtmlScanner scanner;
  const std::string html =
      "<html><head><script src=\"x.js\"></script>"
      "<script src=\"https:y.js\"></script>"
      "<link rel=\"stylesheet\" href=\"../z.css\">"
      "<img src=\"?q\"></head><body></body></html>";
  HtmlScanResult result =
      scanner.Scan("//other.example/a/", html, "https", "example.com");
  ASSERT_TRUE(result.success);
  EXPECT_TRUE(result.third_party_origins.empty())
      << result.third_party_origins[0].origin;
  // Nor where the page's scheme and host are not known.
  HtmlScanResult hostless = scanner.Scan("//other.example/a/", html);
  ASSERT_TRUE(hostless.success);
  EXPECT_TRUE(hostless.third_party_origins.empty())
      << hostless.third_party_origins[0].origin;
  // Control: a reference that names the host still gets its origin.
  HtmlScanResult named = scanner.Scan(
      "//other.example/a/",
      "<html><head><script src=\"//cdn.example.org/x.js\"></script>"
      "</head><body></body></html>",
      "https", "example.com");
  ASSERT_EQ(1u, named.third_party_origins.size());
  EXPECT_EQ("https://cdn.example.org", named.third_party_origins[0].origin);
}

// References that start an authority in other spellings than "//" (a
// backslash for either slash, a tab between them, spaces and controls before
// them) name a host of their own and are still resolved and hinted under a
// path page URL.
TEST(HtmlScannerTest, AuthoritySpellingsAreStillHinted) {
  for (const char* src :
       {"/\\cdn.example.org/a.js", "\\/cdn.example.org/a.js",
        "\\\\cdn.example.org/a.js", "/\t/cdn.example.org/a.js",
        " \n//cdn.example.org/a.js"}) {
    SCOPED_TRACE(src);
    HtmlScanner scanner;
    const std::string html = absl::StrCat("<html><head><script src=\"", src,
                                          "\"></script></head><body></body>"
                                          "</html>");
    HtmlScanResult result =
        scanner.Scan("/a/p.html", html, "https", "example.com");
    ASSERT_TRUE(result.success);
    ASSERT_EQ(1u, result.third_party_origins.size());
    EXPECT_EQ("https://cdn.example.org", result.third_party_origins[0].origin);
  }
}

TEST(HtmlScannerTest, RecordsCorsModeEvidencePerOrigin) {
  HtmlScanner scanner;
  // Plain stylesheets/scripts/images fetch no-cors; a crossorigin attribute,
  // an ES module script, or a font preload marks the origin CORS-mode.
  std::string html =
      "<html><head>"
      "<link rel=\"stylesheet\" href=\"https://css.example.com/style.css\">"
      "<script src=\"https://cors.example.com/app.js\" crossorigin>"
      "</script>"
      "<script type=\"module\" src=\"https://mod.example.com/m.js\"></script>"
      "<link rel=\"preload\" as=\"font\" "
      "href=\"https://fonts.example.com/a.woff2\">"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(4u, result.third_party_origins.size());
  // Render-blocking (stylesheet + the sync crossorigin script) sort first.
  EXPECT_EQ("https://css.example.com", result.third_party_origins[0].origin);
  EXPECT_FALSE(result.third_party_origins[0].crossorigin)
      << "A plain stylesheet fetches no-cors";
  EXPECT_EQ("https://cors.example.com", result.third_party_origins[1].origin);
  EXPECT_TRUE(result.third_party_origins[1].crossorigin)
      << "An explicit crossorigin attribute marks the origin CORS-mode";
  EXPECT_EQ("https://mod.example.com", result.third_party_origins[2].origin);
  EXPECT_TRUE(result.third_party_origins[2].crossorigin)
      << "ES module scripts always fetch in CORS mode";
  EXPECT_EQ("https://fonts.example.com", result.third_party_origins[3].origin);
  EXPECT_TRUE(result.third_party_origins[3].crossorigin)
      << "Font fetches are always CORS-mode";
}

TEST(HtmlScannerTest, PlainImageOriginIsNoCors) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<img src=\"https://images.example.com/photo.jpg\">"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.third_party_origins.size());
  EXPECT_FALSE(result.third_party_origins[0].crossorigin)
      << "A plain <img> fetches no-cors";
}

TEST(HtmlScannerTest, MixedModeOriginFirstSeenDecides) {
  // An origin fetched in BOTH modes keeps the crossorigin bit of the
  // first-seen resource: warming one of its pools still beats the old
  // always-crossorigin behavior, and one entry per origin keeps the
  // 4-entry budget simple.
  HtmlScanner scanner;
  std::string plain_first =
      "<html><head>"
      "<script src=\"https://mixed.example.com/app.js\"></script>"
      "<link rel=\"preload\" as=\"font\" "
      "href=\"https://mixed.example.com/a.woff2\">"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", plain_first);
  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.third_party_origins.size());
  EXPECT_FALSE(result.third_party_origins[0].crossorigin)
      << "Plain script seen first: the origin stays no-cors";

  std::string cors_first =
      "<html><head>"
      "<link rel=\"preload\" as=\"font\" "
      "href=\"https://mixed.example.com/a.woff2\">"
      "<script src=\"https://mixed.example.com/app.js\"></script>"
      "</head><body></body></html>";

  result = scanner.Scan("http://example.com/", cors_first);
  EXPECT_TRUE(result.success);
  ASSERT_EQ(1u, result.third_party_origins.size());
  EXPECT_TRUE(result.third_party_origins[0].crossorigin)
      << "Font preload seen first: the origin is CORS-mode";
}

TEST(HtmlScannerTest, NoOriginsInEmptyPage) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan("http://example.com/",
                                       "<html><body>Just text</body></html>");

  EXPECT_TRUE(result.success);
  EXPECT_TRUE(result.third_party_origins.empty());
}

// ========== Coverage: URL edge cases ==========

TEST(HtmlScannerTest, UrlWithoutTrailingSlash) {
  HtmlScanner scanner;
  // URL without a path (no trailing slash): its origin is the URL itself.
  std::string html =
      "<html><head>"
      "<script src=\"https://cdn.example.com\"></script>"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  // The origin for "https://cdn.example.com" (no path) should be
  // "https://cdn.example.com" itself.
  ASSERT_EQ(1u, result.third_party_origins.size());
  EXPECT_EQ("https://cdn.example.com", result.third_party_origins[0].origin);
}

// The origin ends where the host does, at a query or a backslash as well as
// at a '/', and a src browsers cannot parse names no origin.
TEST(HtmlScannerTest, OriginEndsWhereTheHostDoes) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<script src=\"https://cdn.example.com?v=1\"></script>"
      "<script src=\"https:\\\\img.example.com\\a.js\"></script>"
      "<script src=\"https://exa mple.com/a.js\"></script>"
      "</head><body></body></html>";
  HtmlScanResult result = scanner.Scan("http://example.com/", html);
  EXPECT_TRUE(result.success);
  ASSERT_EQ(2u, result.third_party_origins.size());
  EXPECT_EQ("https://cdn.example.com", result.third_party_origins[0].origin);
  EXPECT_EQ("https://img.example.com", result.third_party_origins[1].origin);
}

TEST(HtmlScannerTest, InvalidUrlInSrcAttribute) {
  HtmlScanner scanner;
  // Malformed/relative URLs should not produce third-party origins.
  std::string html =
      "<html><head>"
      "<script src=\"not-a-url\"></script>"
      "<link rel=\"stylesheet\" href=\"also/not/absolute\">"
      "</head><body>"
      "<img src=\"relative/image.jpg\">"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_TRUE(result.third_party_origins.empty())
      << "Malformed/relative URLs should not produce origins";
}

// ========== Coverage: HasHeroClass dash-prefix branch ==========

// When a non-hero tag (e.g. <div>) has a hero-prefixed class like
// "hero-banner", the HasHeroClass function must detect it via the
// starts_with + dash check (lines 307-309 of html_scanner.cc).
// Previous tests used <section class="hero-section"> which triggered
// the hero check via the tag keyword, short-circuiting HasHeroClass.
TEST(HtmlScannerTest, DivWithHeroDashClassIsHeroContainer) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div><img src=\"fallback.jpg\"></div>"
      "<div class=\"hero-carousel\">"
      "<img src=\"hero-img.jpg\">"
      "</div>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  // "hero-carousel" on a <div> should match via HasHeroClass prefix+dash.
  // The hero candidate should override the fallback first-img.
  EXPECT_EQ("hero-img.jpg", result.lcp_candidate.src)
      << "div.hero-carousel should be detected as hero via class prefix";
}

// Test "banner-" prefix on a non-hero tag.
TEST(HtmlScannerTest, DivWithBannerDashClassIsHeroContainer) {
  HtmlScanner scanner;
  std::string html =
      "<html><body>"
      "<div><img src=\"fallback.jpg\"></div>"
      "<div class=\"banner-top\">"
      "<img src=\"banner-img.jpg\">"
      "</div>"
      "</body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  EXPECT_EQ("banner-img.jpg", result.lcp_candidate.src)
      << "div.banner-top should be detected as hero via class prefix";
}

// ========== Coverage: Empty URL causes StartParse failure ==========

TEST(HtmlScannerTest, EmptyUrlFailsParsing) {
  HtmlScanner scanner;
  // Passing an empty URL should cause StartParse to return false,
  // triggering the error path at lines 364-366.
  HtmlScanResult result = scanner.Scan("", "<html><body>Hello</body></html>");

  EXPECT_FALSE(result.success);
  EXPECT_EQ(result.error_message, "Failed to start parsing: invalid URL");
  EXPECT_TRUE(result.elements.empty());
}

// ========== SRI: integrity-pinned subresources (issue #656) ==========

TEST(HtmlScannerTest, CollectsIntegrityPinnedUrls) {
  HtmlScanner scanner;
  std::string html =
      "<html><head>"
      "<script src=\"/pinned.js\" integrity=\"sha384-abc\"></script>"
      "<link rel=\"stylesheet\" href=\"/pinned.css\" "
      "integrity=\"sha384-def\">"
      "<link rel=\"preload\" as=\"script\" href=\"/preload.js\" "
      "integrity=\"sha384-ghi\">"
      "<script src=\"/free.js\"></script>"
      "<link rel=\"stylesheet\" href=\"/free.css\">"
      "</head><body></body></html>";

  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  EXPECT_TRUE(result.success);
  ASSERT_EQ(3u, result.integrity_pinned_urls.size());
  EXPECT_EQ("/pinned.js", result.integrity_pinned_urls[0]);
  EXPECT_EQ("/pinned.css", result.integrity_pinned_urls[1]);
  EXPECT_EQ("/preload.js", result.integrity_pinned_urls[2]);
}

TEST(HtmlScannerTest, NoIntegrityNoPinnedUrls) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head><script src=\"/app.js\"></script>"
      "<link rel=\"stylesheet\" href=\"/style.css\"></head></html>");

  EXPECT_TRUE(result.success);
  EXPECT_TRUE(result.integrity_pinned_urls.empty());
}

// Browsers end the <noscript> at the "</noscript>" inside the comment, which
// the parser reads as comment text, so it passes the rest through from there
// and scans nothing after it. A text sweep still pins the SRI references
// there.
TEST(HtmlScannerTest, PinsIntegrityUrlsPastThePassThroughPoint) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head><script src=\"/early.js\" integrity=\"sha384-a\">"
      "</script><noscript><!--</noscript>-->"
      "<SCRIPT integrity=sha384-b SRC='/tail.js?a=1&amp;b=2'></SCRIPT>"
      "<link rel=stylesheet href=\"/tail.css\" integrity>"
      "<script src=\"/free.js\"></script>"
      "<linkx href=\"/not-a-link.css\" integrity=\"sha384-c\">"
      "</head><body></body></html>");

  ASSERT_TRUE(result.success);
  EXPECT_TRUE(result.passed_through);
  // No <base href> came first, so the base is not known; the tail has none.
  EXPECT_FALSE(result.base_known());
  EXPECT_TRUE(result.candidate_base_hrefs.empty());
  EXPECT_EQ((std::vector<std::string>{"/early.js", "/tail.js?a=1&amp;b=2",
                                      "/tail.js?a=1&b=2", "/tail.css"}),
            result.integrity_pinned_urls);
}

// One token past the parser's 10 MB token cap: the parser passes the rest of
// the page through as text from there, the scan reports it, and the text
// sweep still pins an SRI reference after the token.
TEST(HtmlScannerTest, TokenOverParserCapIsPassedThrough) {
  std::string html = "<html><head><script>var s=\"";
  html.append((size_t{10} << 20) + 2, 'x');
  html +=
      "\";</script><script src=\"/tail.js\" integrity=\"sha384-b\">"
      "</script></head><body></body></html>";

  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan("http://example.com/", html);

  ASSERT_TRUE(result.success) << result.error_message;
  EXPECT_TRUE(result.passed_through);
  EXPECT_EQ(std::vector<std::string>{"/tail.js"}, result.integrity_pinned_urls);
}

// A <base> past the pass-through point may set the document base, so an SRI
// reference before it may resolve against either base: both are pinned.
TEST(HtmlScannerTest, BaseIsUnknownWhenATailMayHoldIt) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/dir/page.html",
      "<html><head><link rel=stylesheet href=\"a.css\" integrity=\"x\">"
      "<noscript><!--</noscript>-->"
      "<base href=\"https://cdn.example.com/x/\"></head></html>");

  ASSERT_TRUE(result.success);
  EXPECT_TRUE(result.passed_through);
  EXPECT_FALSE(result.has_base_href);
  EXPECT_FALSE(result.base_known());
  EXPECT_EQ(std::vector<std::string>{"https://cdn.example.com/x/"},
            result.candidate_base_hrefs);
  EXPECT_EQ(std::vector<std::string>{"a.css"}, result.integrity_pinned_urls);
  const std::vector<DocumentBase> bases =
      PossibleDocumentBases("http://example.com/dir/page.html", result);
  ASSERT_EQ(2u, bases.size());
  EXPECT_EQ("http://example.com/dir/a.css",
            ResolveAgainstBase(bases[0], "a.css"));
  EXPECT_EQ("https://cdn.example.com/x/a.css",
            ResolveAgainstBase(bases[1], "a.css"));
}

// A <base href> adopted before the pass-through point is the document base
// whatever follows (only the first one counts).
TEST(HtmlScannerTest, BaseAdoptedBeforeThePassThroughPointIsKept) {
  HtmlScanner scanner;
  HtmlScanResult result =
      scanner.Scan("http://example.com/",
                   "<html><head><base href=\"/b/\"><noscript><!--</noscript>-->"
                   "<base href=\"/c/\"></head></html>");

  ASSERT_TRUE(result.success);
  EXPECT_TRUE(result.passed_through);
  EXPECT_TRUE(result.base_known());
  EXPECT_EQ("/b/", result.base_href);
  EXPECT_TRUE(result.candidate_base_hrefs.empty());
  EXPECT_EQ(1u, PossibleDocumentBases("http://example.com/", result).size());
}

// The sweep reads each <link>, <script> and <base> start tag from its own
// '<', so a run of tags that never close would be read to the end of the
// input from every start. Its work budget is linear in the input: such a
// page fails the scan, quickly, rather than being pinned in part.
TEST(HtmlScannerTest, SweepOfUnclosedTagsIsBoundedAndFailsTheScan) {
  const std::string head = "<html><head><noscript><!--</noscript>-->";
  // The sweep's work is counted, not timed: the wall-clock time of a scan is
  // mostly the parse, which a slow build on a loaded host can stretch past a
  // tight ceiling. Reading each unclosed tag to the end of the input
  // would make the sweep's work quadratic, four times as much for twice the
  // input; the budget keeps it linear.
  auto swept_bytes = [&](const char* unit, size_t size) {
    std::string html = head;
    while (html.size() < size) html += unit;
    HtmlScanner scanner;
    HtmlScanResult result = scanner.Scan("http://example.com/", html);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(result.passed_through);
    EXPECT_TRUE(absl::StrContains(result.error_message, "too much markup"))
        << result.error_message;
    EXPECT_GT(result.swept_bytes, 0u);
    return result.swept_bytes;
  };
  for (const char* unit : {"<link ", "<link/x=", "<script src="}) {
    SCOPED_TRACE(unit);
    // Small enough that a quadratic sweep still ends, and the test fails
    // rather than times out.
    const size_t size = 64 * 1024;
    const size_t once = swept_bytes(unit, size);
    const size_t twice = swept_bytes(unit, 2 * size);
    EXPECT_LE(once, 8 * size);
    EXPECT_LE(twice, 8 * 2 * size);
    EXPECT_LT(twice, 3 * once);
  }
  // A backstop for what the count does not see (the parse, and any sweep
  // work outside the attribute reads): a whole scan of a large page ends
  // well within a ceiling generous enough for a slow build on a busy host,
  // which a quadratic scan of this size would not.
  for (const char* unit : {"<link ", "<link/x=", "<script src="}) {
    SCOPED_TRACE(unit);
    const size_t size = 3 * 1024 * 1024;
    std::string html = head;
    while (html.size() < size) html += unit;
    HtmlScanner scanner;
    const auto start = std::chrono::steady_clock::now();
    HtmlScanResult result = scanner.Scan("http://example.com/", html);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_FALSE(result.success);
    EXPECT_LE(result.swept_bytes, 8 * size);
    EXPECT_LT(elapsed, std::chrono::seconds(
                           pagespeed::test::kSanitizerBuild ? 240 : 60));
  }
}

// More <base> tags past the pass-through point than the sweep keeps: the
// scan fails rather than pin under only some of them.
TEST(HtmlScannerTest, TooManyCandidateBasesFailTheScan) {
  auto page = [](size_t bases) {
    std::string html =
        "<html><head><script src=\"a.js\" integrity=\"x\"></script>"
        "<noscript><!--</noscript>-->";
    for (size_t i = 0; i < bases; ++i) {
      absl::StrAppend(&html, "<base href=\"/b", i, "/\">");
    }
    return html + "</head></html>";
  };
  HtmlScanner scanner;
  HtmlScanResult at_cap =
      scanner.Scan("http://example.com/", page(kMaxCandidateBaseHrefs));
  ASSERT_TRUE(at_cap.success);
  EXPECT_EQ(kMaxCandidateBaseHrefs, at_cap.candidate_base_hrefs.size());
  EXPECT_FALSE(
      scanner.Scan("http://example.com/", page(kMaxCandidateBaseHrefs + 1))
          .success);
}

// More pin keys than one page may register (pinned URLs times the bases
// each may resolve against) fail the scan rather than pin only some.
// The "integrity" member of an import map names modules with their hashes.
TEST(HtmlScannerTest, CollectsImportMapIntegrity) {
  const auto pins = [](const std::string& map, const std::string& type) {
    HtmlScanner scanner;
    const HtmlScanResult result = scanner.Scan(
        "http://example.com/", "<html><head><script type=\"" + type + "\">" +
                                   map + "</script></head></html>");
    EXPECT_TRUE(result.success);
    return result.integrity_pinned_urls;
  };
  const std::string map =
      R"({"imports":{"a":"/a.js"},"integrity":{"/a.js":"sha384-x"}})";
  EXPECT_EQ(std::vector<std::string>{"/a.js"}, pins(map, "importmap"));
  EXPECT_EQ(std::vector<std::string>{"/a.js"}, pins(map, " ImportMap "));
  EXPECT_TRUE(pins(map, "application/json").empty());
  EXPECT_EQ(std::vector<std::string>{"/a.js"},
            pins(R"({"\u0069ntegrity":{"\/a.js":"x"}})", "importmap"));
  for (const char* ignored : {"", "x", "[]", R"({"integrity":["/a.js"]})",
                              R"({"integrity":{"/a.js":"x"},})",
                              R"({"imports":{"integrity":"/a.js"}})"}) {
    EXPECT_TRUE(pins(ignored, "importmap").empty()) << ignored;
  }
}

TEST(HtmlScannerTest, AnImportMapThatIsTooLongFailsTheScan) {
  HtmlScanner scanner;
  const HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<script src=/b.js integrity=x></script><script type=importmap>" +
          std::string(1024 * 1024, ' ') +
          R"({"integrity":{"/a.js":"x"}}</script>)");
  EXPECT_FALSE(result.success);
  EXPECT_TRUE(result.import_map_too_long);
  EXPECT_EQ(std::vector<std::string>{"/b.js"}, result.integrity_pinned_urls);
}

// A map past a limit counts as not read, like one that is too long.
TEST(HtmlScannerTest, ImportMapLimits) {
  // The URLs of the scan, or nothing when the map was not read.
  const auto pins =
      [](const std::string& integrity,
         const std::string& more) -> std::optional<std::vector<std::string>> {
    HtmlScanner scanner;
    HtmlScanResult result = scanner.Scan(
        "http://example.com/",
        absl::StrCat("<script type=importmap>{\"integrity\":{", integrity,
                     "},\"more\":", more, "}</script>"));
    EXPECT_NE(result.success, result.import_map_too_long);
    if (result.import_map_too_long) return std::nullopt;
    return std::move(result.integrity_pinned_urls);
  };
  const std::string name = R"("/a.js":"x")";
  const std::vector<std::string> read = {"/a.js"};
  // The map itself is a level too.
  const auto nested = [](size_t levels) {
    return std::string(levels - 1, '[') + std::string(levels - 1, ']');
  };
  EXPECT_EQ(read, pins(name, nested(100)));
  EXPECT_EQ(std::nullopt, pins(name, nested(101)));
  // Also when it is not valid.
  EXPECT_EQ(std::nullopt, pins(name, std::string(500000, '[')));
  // The map, two members, their two brackets and the commas in the second.
  const auto wide = [](int values) {
    std::string list = "[0";
    for (int i = 5; i < values; ++i) list += ",0";
    return list + "]";
  };
  EXPECT_EQ(read, pins(name, wide(65536)));
  EXPECT_EQ(std::nullopt, pins(name, wide(65537)));
  // Brackets and commas in a name or a hash do not count.
  EXPECT_EQ(read, pins(name, "\"\\\"" + std::string(1000, '[') +
                                 std::string(70000, ',') + "\""));
  // About as many names with a real hash as fit in the longest map.
  std::string hashes = R"("/0":"")";
  for (int i = 1; i <= 12000; ++i) {
    absl::StrAppend(&hashes, ",\"/", i, "\":\"sha384-", std::string(64, 'x'),
                    "\"");
  }
  EXPECT_EQ(read, pins(name, "{" + hashes + "}"));
}

TEST(HtmlScannerTest, TooManyIntegrityPinsFailTheScan) {
  auto scripts = [](size_t n) {
    std::string html;
    for (size_t i = 0; i < n; ++i) {
      absl::StrAppend(&html, "<script src=\"/s", i,
                      ".js\" integrity=\"x\"></script>");
    }
    return html;
  };
  // Each reference counts kIntegrityPinFormsPerBase pins under each base.
  constexpr size_t kReferences =
      kMaxIntegrityPinsPerPage / kIntegrityPinFormsPerBase;
  HtmlScanner scanner;
  EXPECT_TRUE(
      scanner.Scan("http://example.com/", scripts(kReferences)).success);
  EXPECT_FALSE(
      scanner.Scan("http://example.com/", scripts(kReferences + 1)).success);
  // Half that, each under the page URL and one tail <base>: at the cap.
  const std::string tail = "<noscript><!--</noscript>--><base href=\"/b/\">";
  EXPECT_TRUE(
      scanner.Scan("http://example.com/", scripts(kReferences / 2) + tail)
          .success);
  EXPECT_FALSE(
      scanner.Scan("http://example.com/", scripts(kReferences / 2 + 1) + tail)
          .success);
}

// A scan that fails on its sweep budget, the base cap or the pin cap still
// holds what it collected before it stopped, and those references are
// pinned (Worker::RegisterIntegrityPinnedUrls runs on a failed scan too).
TEST(HtmlScannerTest, FailedScansStillPinTheirEarlyReferences) {
  const std::string head =
      "<html><head><script src=\"/early.js\" integrity=\"x\"></script>"
      "<noscript><!--</noscript>-->";
  std::string budget = head;
  while (budget.size() < 1024 * 1024) budget += "<link ";
  std::string bases = head;
  for (size_t i = 0; i <= kMaxCandidateBaseHrefs; ++i) {
    absl::StrAppend(&bases, "<base href=\"/b", i, "/\">");
  }
  std::string pins = head;
  for (size_t i = 0; i <= kMaxIntegrityPinsPerPage; ++i) {
    absl::StrAppend(&pins, "<script src=\"/t", i,
                    ".js\" integrity=\"x\"></script>");
  }
  HtmlScanner scanner;
  for (const std::string* html : {&budget, &bases, &pins}) {
    HtmlScanResult result = scanner.Scan("http://example.com/", *html);
    EXPECT_FALSE(result.success);
    const std::vector<std::string> resolved =
        ResolvedIntegrityPinnedUrls("http://example.com/", result);
    ASSERT_FALSE(resolved.empty());
    EXPECT_EQ("http://example.com/early.js", resolved.front());
    EXPECT_LE(resolved.size(), kMaxIntegrityPinsPerPage);
  }
}

// A page with more SRI references than the per-page cap fails its scan
// but still pins the first kMaxIntegrityPinsPerPage of them.
TEST(HtmlScannerTest, PinsTheFirstReferencesUpToTheCap) {
  std::string html;
  for (size_t i = 0; i < kMaxIntegrityPinsPerPage + 50; ++i) {
    absl::StrAppend(&html, "<script src=\"/s", i,
                    ".js\" integrity=\"x\"></script>");
  }
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan("http://example.com/", html);
  EXPECT_FALSE(result.success);
  const std::vector<std::string> resolved =
      ResolvedIntegrityPinnedUrls("http://example.com/", result);
  ASSERT_EQ(kMaxIntegrityPinsPerPage, resolved.size());
  EXPECT_EQ("http://example.com/s0.js", resolved.front());
  EXPECT_EQ(
      absl::StrCat("http://example.com/s", kMaxIntegrityPinsPerPage - 1, ".js"),
      resolved.back());
}

// Under an unknown base the page-URL resolutions come first, so the cap
// never drops one of them for a resolution under a tail <base>.
TEST(HtmlScannerTest, PageUrlResolutionsComeFirstUnderTheCap) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<script src=\"a.js\" integrity=\"x\"></script>"
      "<noscript><!--</noscript>--><base href=\"https://cdn.example.com/\">");
  EXPECT_EQ((std::vector<std::string>{"http://example.com/a.js",
                                      "https://cdn.example.com/a.js"}),
            ResolvedIntegrityPinnedUrls("http://example.com/", result));
}

// ========== Script src collection + author <base> detection ==========

TEST(HtmlScannerTest, CollectsScriptSrcsInDocumentOrder) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head><script src=\"/a.js\"></script>"
      "<script>var inline = 1;</script>"
      "<script src=\"https://cdn.example.net/b.js\"></script></head>"
      "<body><script src=\"c.js\"></script></body></html>");

  EXPECT_TRUE(result.success);
  ASSERT_EQ(3u, result.script_srcs.size());
  EXPECT_EQ("/a.js", result.script_srcs[0]);
  EXPECT_EQ("https://cdn.example.net/b.js", result.script_srcs[1]);
  EXPECT_EQ("c.js", result.script_srcs[2]);
}

TEST(HtmlScannerTest, DetectsAuthorBaseHref) {
  HtmlScanner scanner;
  HtmlScanResult with_base = scanner.Scan(
      "http://example.com/",
      "<html><head><base href=\"/sub/\"></head><body></body></html>");
  EXPECT_TRUE(with_base.success);
  EXPECT_TRUE(with_base.has_base_href);
  EXPECT_EQ("/sub/", with_base.base_href);

  HtmlScanner scanner2;
  HtmlScanResult without_href = scanner2.Scan(
      "http://example.com/",
      "<html><head><base target=\"_blank\"></head><body></body></html>");
  EXPECT_TRUE(without_href.success);
  // An href-less <base> sets no base URL and must not count.
  EXPECT_FALSE(without_href.has_base_href);
  EXPECT_TRUE(without_href.base_href.empty());

  HtmlScanner scanner3;
  HtmlScanResult no_base = scanner3.Scan(
      "http://example.com/", "<html><head></head><body></body></html>");
  EXPECT_TRUE(no_base.success);
  EXPECT_FALSE(no_base.has_base_href);
}

// Only the FIRST base-with-href sets the document base URL (HTML spec); an
// href-less <base target> before it must not block the capture.
TEST(HtmlScannerTest, FirstBaseHrefWins) {
  HtmlScanner scanner;
  HtmlScanResult result =
      scanner.Scan("http://example.com/",
                   "<html><head><base target=\"_blank\">"
                   "<base href=\"/first/\"><base href=\"/second/\"></head>"
                   "<body></body></html>");
  EXPECT_TRUE(result.success);
  EXPECT_TRUE(result.has_base_href);
  EXPECT_EQ("/first/", result.base_href);
}

// A root- or path-relative reference whose dot segments leave a path that
// starts with "//" ("/.//x/y.js", "/a/..//x/y.js", "/%2e//x/y.js") is a path
// on the base's host, as the browser fetches it, never host x. Only a
// protocol-relative reference, or a path-relative one under a
// protocol-relative base, names a host.
TEST(ResolveAgainstBaseTest, DotSegmentsLeavingDoubleSlashStayOnTheBaseHost) {
  HtmlScanResult scan;
  const DocumentBase page =
      DocumentBaseOf("/a/p.html", scan, "example.com", "https");
  for (const char* href : {"/.//x/y.js", "/a/..//x/y.js", "/%2e//x/y.js",
                           "..//x/y.js", ".//x/y.js"}) {
    // Control: ".//x/y.js" leaves "/a//x/y.js", a hostless path as any
    // same-host reference is.
    const std::string want = std::string_view(href).starts_with(".//")
                                 ? "/a//x/y.js"
                                 : "https://example.com//x/y.js";
    EXPECT_EQ(want, ResolveAgainstBase(page, href)) << href;
  }
  // Where the page's host is not known it stays a hostless path.
  const DocumentBase hostless = DocumentBaseOf("/a/p.html", scan);
  EXPECT_EQ("/.//x/y.js", ResolveAgainstBase(hostless, "/.//x/y.js"));
  // A <base href> that is such a path is on the page's host too.
  HtmlScanResult based;
  based.has_base_href = true;
  based.base_href = "/.//x/";
  const DocumentBase base =
      DocumentBaseOf("/a/p.html", based, "example.com", "https");
  EXPECT_EQ("example.com", base.host);
  EXPECT_FALSE(base.cross_host);
  EXPECT_EQ("https://example.com//x/a.js", ResolveAgainstBase(base, "a.js"));
  // Controls: a protocol-relative reference names its host, and so does a
  // path-relative one under a protocol-relative base.
  EXPECT_EQ("https://cdn.example.com/x/y.js",
            ResolveAgainstBase(page, "//cdn.example.com/x/y.js"));
  HtmlScanResult cdn;
  cdn.has_base_href = true;
  cdn.base_href = "//cdn.example.com/d/";
  EXPECT_EQ(
      "https://cdn.example.com/d/a.js",
      ResolveAgainstBase(
          DocumentBaseOf("/a/p.html", cdn, "example.com", "https"), "a.js"));
  EXPECT_EQ("/x/y.js", ResolveAgainstBase(page, "/./x/y.js"));
}

// A decoded request path stays on the page's host: the document base is that
// path on the page's own host, so every reference that names no host
// resolves there. A protocol-relative <base href> still names its host.
TEST(ResolveAgainstBaseTest, DecodedPathResolvesOnThePageHost) {
  const std::string page_url = "//other.example/a/p.html";
  HtmlScanResult scan;
  const DocumentBase page =
      DocumentBaseOf(page_url, scan, "example.com", "https");
  EXPECT_EQ("example.com", page.host);
  EXPECT_FALSE(page.cross_host);
  EXPECT_EQ("https://example.com//other.example/a/x.js",
            ResolveAgainstBase(page, "x.js"));
  EXPECT_EQ("https://example.com//other.example/a/p.html?v=1",
            ResolveAgainstBase(page, "?v=1"));
  EXPECT_EQ("/x.js", ResolveAgainstBase(page, "/x.js"));
  EXPECT_EQ("https://example.com//other.example/x.js",
            ResolveAgainstBase(page, "../x.js"));
  EXPECT_EQ("https://example.com//other.example/a/y.js",
            ResolveAgainstBase(page, "https:y.js"));
  // Where the page's host is not known it stays a hostless path.
  const DocumentBase hostless = DocumentBaseOf(page_url, scan);
  EXPECT_EQ("", hostless.host);
  EXPECT_EQ("/.//other.example/a/x.js", ResolveAgainstBase(hostless, "x.js"));
  // Every possible base reads it so too.
  for (const DocumentBase& base :
       PossibleDocumentBases(page_url, scan, "example.com", "https")) {
    EXPECT_EQ("https://example.com//other.example/a/x.js",
              ResolveAgainstBase(base, "x.js"));
  }
  // A relative <base href> under it is on the page's host too.
  HtmlScanResult sub;
  sub.has_base_href = true;
  sub.base_href = "sub/";
  const DocumentBase sub_base =
      DocumentBaseOf(page_url, sub, "example.com", "https");
  EXPECT_EQ("example.com", sub_base.host);
  EXPECT_FALSE(sub_base.cross_host);
  EXPECT_EQ("https://example.com//other.example/a/sub/x.js",
            ResolveAgainstBase(sub_base, "x.js"));
  // Control: a protocol-relative <base href> names its host.
  HtmlScanResult cdn;
  cdn.has_base_href = true;
  cdn.base_href = "//cdn.example.com/d/";
  const DocumentBase cdn_base =
      DocumentBaseOf(page_url, cdn, "example.com", "https");
  EXPECT_EQ("cdn.example.com", cdn_base.host);
  EXPECT_TRUE(cdn_base.cross_host);
  EXPECT_EQ("https://cdn.example.com/d/x.js",
            ResolveAgainstBase(cdn_base, "x.js"));
  // And where the page's scheme is not known, it names that host still.
  const DocumentBase cdn_unknown_scheme =
      DocumentBaseOf(page_url, cdn, "example.com", "");
  EXPECT_EQ("cdn.example.com", cdn_unknown_scheme.host);
  EXPECT_TRUE(cdn_unknown_scheme.cross_host);
  EXPECT_EQ("//cdn.example.com/d/x.js",
            ResolveAgainstBase(cdn_unknown_scheme, "x.js"));
}

// Browsers ignore a <base> inside a <template> (a declarative shadow root
// included): template content is not part of the document. They also ignore
// one inside a <noscript>, <noembed> or <noframes>, whose content a browser
// running scripts reads as text. Such a <base> neither sets the document base
// nor counts as the page's <base>; the first <base href> outside them does.
// (A browser running no scripts uses one inside a <noscript>; see
// BaseInsideNoscriptIsACandidate.)
void ExpectBaseIgnored(const char* ignored) {
  HtmlScanner scanner;
  HtmlScanResult scan =
      scanner.Scan("https://example.com/a/p.html",
                   absl::StrCat("<html><head>", ignored,
                                "<link rel=\"stylesheet\" href=\"/css/a.css\">"
                                "</head><body></body></html>"));
  ASSERT_TRUE(scan.success) << ignored;
  EXPECT_FALSE(scan.has_base_href) << ignored;
  EXPECT_TRUE(scan.base_href.empty()) << ignored;
  const DocumentBase base =
      DocumentBaseOf("https://example.com/a/p.html", scan);
  EXPECT_EQ("example.com", base.host) << ignored;
  EXPECT_FALSE(base.cross_host) << ignored;
  EXPECT_EQ("https://example.com/css/a.css",
            ResolveAgainstBase(base, "/css/a.css"))
      << ignored;

  // A later <base href> outside them is the page's.
  HtmlScanner later;
  HtmlScanResult with_later =
      later.Scan("https://example.com/a/p.html",
                 absl::StrCat("<html><head>", ignored, "<base href=\"/sub/\">",
                              "</head><body></body></html>"));
  ASSERT_TRUE(with_later.success) << ignored;
  EXPECT_TRUE(with_later.has_base_href) << ignored;
  EXPECT_EQ("/sub/", with_later.base_href) << ignored;
}

TEST(HtmlScannerTest, BaseBrowsersIgnoreDoesNotSetTheDocumentBase) {
  for (const char* ignored : {
           "<template><base href=\"https://other.example.org/\"></template>",
           "<div><template shadowrootmode=\"open\">"
           "<base href=\"https://other.example.org/\"></template></div>",
           "<template><div><base href=\"https://other.example.org/\"></div>"
           "</template>",
           "<noscript><base href=\"https://other.example.org/\"></noscript>",
           "<noembed><base href=\"https://other.example.org/\"></noembed>",
           "<noframes><base href=\"https://other.example.org/\"></noframes>",
       }) {
    ExpectBaseIgnored(ignored);
  }
}

// A <base> after a closed <template> or <noscript> is the page's, and an
// earlier page <base> still wins over one inside a <template>.
TEST(HtmlScannerTest, BaseOutsideIgnoredSubtreesIsThePageBase) {
  HtmlScanner scanner;
  HtmlScanResult after = scanner.Scan(
      "https://example.com/",
      "<html><head><template><p>x</p></template><noscript><p>y</p></noscript>"
      "<base href=\"https://cdn.example.com/\"></head><body></body></html>");
  ASSERT_TRUE(after.success);
  EXPECT_TRUE(after.has_base_href);
  EXPECT_EQ("https://cdn.example.com/", after.base_href);

  HtmlScanner scanner2;
  HtmlScanResult first = scanner2.Scan(
      "https://example.com/",
      "<html><head><base href=\"/first/\"><template>"
      "<base href=\"https://other.example.org/\"></template></head>"
      "<body></body></html>");
  ASSERT_TRUE(first.success);
  EXPECT_EQ("/first/", first.base_href);
}

// A <base> in SVG or MathML content is not the HTML <base> element.
TEST(HtmlScannerTest, ForeignBaseIsNotThePageBase) {
  for (const char* tag : {"svg", "math"}) {
    HtmlScanner scanner;
    HtmlScanResult scan = scanner.Scan(
        "https://example.com/",
        absl::StrCat("<html><body><", tag,
                     "><base href=\"https://other.example.org/\"/></", tag,
                     "></body></html>"));
    ASSERT_TRUE(scan.success) << tag;
    EXPECT_FALSE(scan.has_base_href) << tag;
  }
}

// The SRI pins and stylesheet hrefs of a page whose only <base> is one
// browsers ignore resolve against the page itself.
TEST(HtmlScannerTest, SheetUrlsResolveAgainstThePageWhenTheOnlyBaseIsIgnored) {
  HtmlScanner scanner;
  const std::string page = "https://example.com/a/p.html";
  HtmlScanResult scan = scanner.Scan(
      page,
      "<html><head><template><base href=\"https://other.example.org/\">"
      "</template><link rel=\"stylesheet\" href=\"s.css\" "
      "integrity=\"sha384-x\"></head><body></body></html>");
  ASSERT_TRUE(scan.success);
  ASSERT_EQ(std::vector<std::string>{"s.css"}, Hrefs(scan));
  ASSERT_EQ(1u, scan.integrity_pinned_urls.size());
  const DocumentBase base = DocumentBaseOf(page, scan);
  EXPECT_FALSE(base.cross_host);
  EXPECT_EQ("https://example.com/a/s.css",
            ResolveAgainstBase(base, scan.integrity_pinned_urls[0]));
}

// A "/>" on a start tag does not close an HTML element that is neither void
// nor foreign: browsers ignore the slash. After <template/> or <noscript/> a
// <base> is inside that element, after <title/> or <script/> it is text up to
// the end tag, and after <plaintext> everything is text. None of them is the
// page's <base>.
TEST(HtmlScannerTest, BaseAfterAnIgnoredStartTagSlashIsNotThePageBase) {
  for (const char* opener :
       {"<template/>", "<noscript/>", "<title/>", "<script/>", "<plaintext>"}) {
    HtmlScanner scanner;
    HtmlScanResult scan = scanner.Scan(
        "https://example.com/a/p.html",
        absl::StrCat("<html><head>", opener,
                     "<base href=\"https://other.example.org/\">"
                     "<link rel=\"stylesheet\" href=\"/css/a.css\">"
                     "</head><body></body></html>"));
    ASSERT_TRUE(scan.success) << opener;
    EXPECT_FALSE(scan.has_base_href) << opener;
    EXPECT_TRUE(scan.base_href.empty()) << opener;
    const DocumentBase base =
        DocumentBaseOf("https://example.com/a/p.html", scan);
    EXPECT_EQ("example.com", base.host) << opener;
    EXPECT_FALSE(base.cross_host) << opener;
  }
}

// Once the element is closed by its end tag, a later <base> is the page's.
TEST(HtmlScannerTest, BaseAfterAClosedSlashStartTagIsThePageBase) {
  for (const char* closed : {"<template/></template>", "<noscript/></noscript>",
                             "<title/></title>", "<script/></script>"}) {
    HtmlScanner scanner;
    HtmlScanResult scan = scanner.Scan(
        "https://example.com/",
        absl::StrCat("<html><head>", closed,
                     "<base href=\"/sub/\"></head><body></body></html>"));
    ASSERT_TRUE(scan.success) << closed;
    EXPECT_TRUE(scan.has_base_href) << closed;
    EXPECT_EQ("/sub/", scan.base_href) << closed;
  }
}

// Browsers read everything after a <plaintext> start tag as text, to the end
// of the input, so a <base> there has no effect. The parser lets an end tag
// close a <plaintext> (its own, or an ancestor's such as </head>) and honours
// a slash on its start tag, so the <base> is no longer inside it; it is still
// not the page's <base>.
TEST(HtmlScannerTest, BaseAnywhereAfterPlaintextIsNotThePageBase) {
  for (const char* opener :
       {"<plaintext></plaintext>", "<plaintext></head>", "<plaintext/>",
        "<PLAINTEXT></PLAINTEXT>", "<template><plaintext></template>"}) {
    HtmlScanner scanner;
    HtmlScanResult scan =
        scanner.Scan("https://example.com/a/p.html",
                     absl::StrCat("<html><head>", opener,
                                  "<base href=\"https://other.example.org/\">"
                                  "</head><body></body></html>"));
    ASSERT_TRUE(scan.success) << opener;
    EXPECT_FALSE(scan.has_base_href) << opener;
    EXPECT_TRUE(scan.base_href.empty()) << opener;
    const DocumentBase base =
        DocumentBaseOf("https://example.com/a/p.html", scan);
    EXPECT_EQ("example.com", base.host) << opener;
    EXPECT_FALSE(base.cross_host) << opener;
  }
}

// A <base> before the <plaintext> is the page's base. So is one after a
// <plaintext> that a browser running scripts reads as text (in <noscript>,
// <noembed> or <noframes>) or that is not the HTML element (in SVG).
TEST(HtmlScannerTest, BaseBeforePlaintextOrAfterATextPlaintextCounts) {
  for (const std::string& html :
       {std::string("<html><head><base href=\"/sub/\"><plaintext>"
                    "<base href=\"/other/\">"),
        std::string("<html><head><noscript><plaintext></noscript>"
                    "<base href=\"/sub/\"></head><body></body></html>"),
        std::string("<html><head></head><body><noembed><plaintext></noembed>"
                    "<base href=\"/sub/\"></body></html>"),
        std::string("<html><head></head><body><svg><plaintext/></svg>"
                    "<base href=\"/sub/\"></body></html>")}) {
    HtmlScanner scanner;
    HtmlScanResult scan = scanner.Scan("https://example.com/", html);
    ASSERT_TRUE(scan.success) << html;
    EXPECT_TRUE(scan.has_base_href) << html;
    EXPECT_EQ("/sub/", scan.base_href) << html;
  }
}

// Inside an SVG <foreignObject> the HTML rules apply again, so a
// <plaintext> there is the HTML element and makes the rest of the page text.
TEST(HtmlScannerTest, PlaintextInForeignObjectHidesALaterBase) {
  HtmlScanner scanner;
  HtmlScanResult scan =
      scanner.Scan("https://example.com/",
                   "<html><head></head><body><svg><foreignObject><plaintext>"
                   "</foreignObject></svg><base href=\"/sub/\"></body></html>");
  ASSERT_TRUE(scan.success);
  EXPECT_FALSE(scan.has_base_href);
  EXPECT_TRUE(scan.base_href.empty());
}

// ========== Base order: tables, selects and framesets ==========

// The href of every <base href="..."> in `html`, in order.
std::vector<std::string> BaseHrefsIn(std::string_view html) {
  std::vector<std::string> hrefs;
  const std::string_view key = "base href=\"";
  for (size_t i = html.find(key); i != std::string_view::npos;
       i = html.find(key, i + 1)) {
    const size_t start = i + key.size();
    hrefs.emplace_back(html.substr(start, html.find('"', start) - start));
  }
  return hrefs;
}

// What "s.css" resolves to under each base `scan` says it may resolve
// against.
std::vector<std::string> PossibleSheetUrls(std::string_view page_url,
                                           const HtmlScanResult& scan) {
  std::vector<std::string> urls;
  for (const DocumentBase& base : PossibleDocumentBases(page_url, scan)) {
    urls.push_back(ResolveAgainstBase(base, "s.css"));
  }
  return urls;
}

// Why the base of a page is not known.
enum class Unknown : std::uint8_t {
  kOrder,          // a table, select or frameset (base_order_unknown)
  kPassedThrough,  // the parse passed through before any <base href>
};

// The base of `page` is not known, for the reason `why` only, and every base
// it may resolve against is covered: the page URL and each of `hrefs` (by
// default, each <base href> in the page).
void ExpectBaseOrderUnknown(const std::string& page,
                            std::vector<std::string> hrefs = {},
                            Unknown why = Unknown::kOrder) {
  const std::string page_url = "http://example.com/dir/p.html";
  HtmlScanner scanner;
  HtmlScanResult scan = scanner.Scan(page_url, page);
  ASSERT_TRUE(scan.success) << page;
  EXPECT_EQ(why == Unknown::kOrder, scan.base_order_unknown) << page;
  EXPECT_EQ(why == Unknown::kPassedThrough, scan.passed_through) << page;
  EXPECT_FALSE(scan.base_known()) << page;
  if (hrefs.empty()) hrefs = BaseHrefsIn(page);
  const std::vector<std::string> urls = PossibleSheetUrls(page_url, scan);
  EXPECT_NE(std::find(urls.begin(), urls.end(), "http://example.com/dir/s.css"),
            urls.end())
      << page;
  for (const std::string& href : hrefs) {
    const std::string sheet = absl::StrCat(href, "s.css");
    EXPECT_NE(std::find(urls.begin(), urls.end(), sheet), urls.end())
        << page << " " << sheet;
  }
}

// `page` adopts `base` as the page's base, and that base is known.
void ExpectPageBase(const std::string& page, const char* base) {
  HtmlScanner scanner;
  HtmlScanResult scan = scanner.Scan("http://example.com/dir/p.html", page);
  ASSERT_TRUE(scan.success) << page;
  EXPECT_FALSE(scan.base_order_unknown) << page;
  EXPECT_TRUE(scan.base_known()) << page;
  if (base == nullptr) {
    EXPECT_FALSE(scan.has_base_href) << page;
  } else {
    EXPECT_TRUE(scan.has_base_href) << page;
    EXPECT_EQ(base, scan.base_href) << page;
  }
  EXPECT_TRUE(scan.candidate_base_hrefs.empty()) << page;
  EXPECT_EQ(1u,
            PossibleDocumentBases("http://example.com/dir/p.html", scan).size())
      << page;
}

// Browsers with the older select parsing drop a <base> inside a <select>; the
// newer one may keep it. Browsers drop a <base> after a <frameset>, or keep
// it where they ignore the <frameset>. So the base is not known.
TEST(HtmlScannerTest, BaseInsideSelectOrAfterFramesetLeavesTheBaseUnknown) {
  for (const char* page : {
           "<select><base href=\"http://other.example.org/\"></select>",
           "<head><select><base href=\"http://other.example.org/\"></head>",
           "<select><option>x<base href=\"http://other.example.org/\">"
           "</select>",
           "<select><optgroup><base href=\"http://other.example.org/\">"
           "</select>",
           "<table><tr><td><select><base href=\"http://other.example.org/\">"
           "</select></td></tr></table>",
           "<frameset><base href=\"http://other.example.org/\"></frameset>",
           "<frameset></frameset><base href=\"http://other.example.org/\">",
           "<FRAMESET></FRAMESET><base href=\"http://other.example.org/\">",
           "<p>x</p><frameset><base href=\"http://other.example.org/\">",
           "<noscript><frameset></noscript>"
           "<base href=\"http://other.example.org/\">",
           "<template><frameset></template>"
           "<base href=\"http://other.example.org/\">",
       }) {
    ExpectBaseOrderUnknown(page);
    HtmlScanner scanner;
    EXPECT_FALSE(scanner.Scan("http://example.com/", page).has_base_href)
        << page;
  }
  // The parser passes the rest of this page through at the misnested end
  // tags, before the <base>, which the sweep then finds.
  ExpectBaseOrderUnknown(
      "<svg><foreignObject><frameset></foreignObject></svg>"
      "<base href=\"http://other.example.org/\">",
      {}, Unknown::kPassedThrough);
}

// Browsers move a <base> inside a table, but not inside a cell or caption, to
// before the table. There it can come before a <base> earlier in the source,
// as in the last two pages, so the base is not known.
TEST(HtmlScannerTest, BaseMovedOutOfATableLeavesTheBaseUnknown) {
  for (const char* page : {
           "<table><base href=\"http://other.example.org/\"></table>",
           "<table><tbody><base href=\"http://other.example.org/\"></table>",
           "<table><thead><base href=\"http://other.example.org/\"></table>",
           "<table><tfoot><base href=\"http://other.example.org/\"></table>",
           "<table><tr><base href=\"http://other.example.org/\"></tr></table>",
           "<table><colgroup><base href=\"http://other.example.org/\">"
           "</table>",
           "<table><div><base href=\"http://other.example.org/\"></div>"
           "</table>",
           "<table><tr><td>x</td></tr><base href=\"http://other.example.org/\">"
           "</table>",
           "<table><tr><td><table><base href=\"http://other.example.org/\">"
           "</table></td></tr></table>",
           // The <base> in the cell comes first in the source; the later one
           // comes first in browsers.
           "<table><tr><td><base href=\"http://example.com/a/\">"
           "</td></tr><base href=\"http://other.example.org/\"></table>",
           "<table><tr><td><table><tr><td>"
           "<base href=\"http://example.com/a/\"></td></tr></table>"
           "</td></tr><base href=\"http://other.example.org/\"></table>",
       }) {
    ExpectBaseOrderUnknown(page);
  }
}

// After the page's <base>, when it comes before every table and select, a
// <base> browsers drop or move changes nothing: the page's <base> still comes
// first.
TEST(HtmlScannerTest, BaseDroppedOrMovedAfterThePageBaseKeepsIt) {
  const char kNewBase[] = "http://example.com/index.html";
  for (const char* stray : {
           "<select><base href=\"http://other.example.org/\"></select>",
           "<select><optgroup><base href=\"http://other.example.org/\">"
           "</select>",
           "<table><base href=\"http://other.example.org/\"></table>",
           "<table><tr><base href=\"http://other.example.org/\"></tr></table>",
       }) {
    ExpectPageBase(
        absl::StrCat("<head><base href=\"", kNewBase, "\"></head>", stray),
        kNewBase);
  }
}

// Browsers may close a cell, a row or a select where this parser keeps it
// open, drop the <svg> or <math> start tag inside a <select>, and drop the
// page's <base> with the body a <frameset> replaces. So a <base> after a
// table, select or frameset start tag is not known to be the page's, nor one
// before a <frameset>.
TEST(HtmlScannerTest, BaseAfterTableSelectOrFramesetLeavesTheBaseUnknown) {
  for (const char* page : {
           "<table></table><base href=\"http://other.example.org/\">",
           "<select/><base href=\"http://other.example.org/\">",
           "<div><select></div><base href=\"http://other.example.org/\">",
           "<div><base href=\"http://example.com/a/\"><frameset>",
           "<table><td><base href=\"http://example.com/a/\"></tr>"
           "<base href=\"http://other.example.org/\">",
           "<table><tr><td><base href=\"http://example.com/a/\"><col>"
           "<base href=\"http://other.example.org/\">",
           "<b><table><td><base href=\"http://example.com/a/\"></td></b>"
           "<base href=\"http://other.example.org/\">",
           "<div><table><td></div><base href=\"http://example.com/a/\"></td>"
           "<base href=\"http://other.example.org/\">",
           "<table><tr><td><base href=\"http://example.com/a/\"></td></tr>"
           "</table>",
           "<head><base href=\"http://example.com/a/\"></head><frameset>",
           "<a><head><base href=\"http://example.com/a/\"><frameset>",
           "<select><svg><select><article>"
           "<base href=\"http://other.example.org/\">",
           "<select><math><input type=hidden>"
           "<base href=\"http://other.example.org/\">",
       }) {
    ExpectBaseOrderUnknown(page);
  }
  // Browsers drop a <base> after a <frameset>, and the <frameset> may drop
  // the adopted one: the page URL or the adopted <base>.
  ExpectBaseOrderUnknown(
      "<div><base href=\"http://example.com/a/\"><frameset>"
      "<base href=\"http://other.example.org/\">",
      {"http://example.com/a/"});
}

// A <base> before any table or select is the page's base, also with tables
// or selects after it, as is one after an SVG <frameset>. A <base> in a
// <template> with a <select> or a table never is, and changes nothing.
TEST(HtmlScannerTest, BaseBeforeAnyTableOrSelectIsThePageBase) {
  const char kNewBase[] = "http://example.com/index.html";
  for (const char* page : {
           "<head><base href=\"%s\"></head>",
           "<head><base href=\"%s\"></head><table><tr><td>x</td></tr></table>",
           "<base href=\"%s\"><select></select>",
           "<svg><frameset></frameset></svg><base href=\"%s\">",
       }) {
    ExpectPageBase(absl::StrReplaceAll(page, {{"%s", kNewBase}}), kNewBase);
  }
  for (const char* page : {
           "<select><template><base href=\"http://other.example.org/\">"
           "</template></select>",
           "<table><template><base href=\"http://other.example.org/\">"
           "</template></table>",
           "<template><table><base href=\"http://other.example.org/\">"
           "</table></template>",
       }) {
    ExpectPageBase(page, nullptr);
  }
  // The template's table counts for nothing: a <base> after it is the
  // page's.
  ExpectPageBase(absl::StrCat("<template><table></table></template><base "
                              "href=\"",
                              kNewBase, "\">"),
                 kNewBase);
}

// An SRI reference on a page whose base is not known is pinned under the
// page URL and under each <base> that may be the page's.
TEST(HtmlScannerTest, PinsIntegrityUrlsUnderEveryBaseWhenTheOrderIsUnknown) {
  const std::string page_url = "http://example.com/dir/p.html";
  HtmlScanner scanner;
  HtmlScanResult after_table = scanner.Scan(
      page_url,
      "<html><head><script src=\"s.js\" integrity=\"x\"></script></head>"
      "<body><table></table><base href=\"https://cdn.example.com/x/\">"
      "<select><base href=\"https://cdn2.example.com/y/\"></select>"
      "</body></html>");
  ASSERT_TRUE(after_table.success);
  EXPECT_FALSE(after_table.has_base_href);
  EXPECT_EQ((std::vector<std::string>{"https://cdn.example.com/x/",
                                      "https://cdn2.example.com/y/"}),
            after_table.candidate_base_hrefs);
  EXPECT_EQ((std::vector<std::string>{"http://example.com/dir/s.js",
                                      "https://cdn.example.com/x/s.js",
                                      "https://cdn2.example.com/y/s.js"}),
            ResolvedIntegrityPinnedUrls(page_url, after_table));

  // A <frameset> after the adopted <base> may drop it: the page URL too.
  HtmlScanResult frameset = scanner.Scan(
      page_url,
      "<html><head><base href=\"https://cdn.example.com/x/\">"
      "<script src=\"s.js\" integrity=\"x\"></script></head><frameset>");
  ASSERT_TRUE(frameset.success);
  EXPECT_TRUE(frameset.has_base_href);
  EXPECT_FALSE(frameset.base_known());
  EXPECT_EQ((std::vector<std::string>{"https://cdn.example.com/x/s.js",
                                      "http://example.com/dir/s.js"}),
            ResolvedIntegrityPinnedUrls(page_url, frameset));
}

// More <base> tags whose order is not known than the scan keeps: the scan
// fails rather than pin under only some of them.
TEST(HtmlScannerTest, TooManyBasesWhoseOrderIsUnknownFailTheScan) {
  auto page = [](size_t bases) {
    std::string html =
        "<html><head><script src=\"a.js\" integrity=\"x\"></script></head>"
        "<body><table></table>";
    for (size_t i = 0; i < bases; ++i) {
      absl::StrAppend(&html, "<base href=\"/b", i, "/\">");
    }
    return html + "</body></html>";
  };
  HtmlScanner scanner;
  HtmlScanResult at_cap =
      scanner.Scan("http://example.com/", page(kMaxCandidateBaseHrefs));
  ASSERT_TRUE(at_cap.success);
  EXPECT_EQ(kMaxCandidateBaseHrefs, at_cap.candidate_base_hrefs.size());
  EXPECT_FALSE(
      scanner.Scan("http://example.com/", page(kMaxCandidateBaseHrefs + 1))
          .success);
}

// A <base> the parser reads as SVG after a table changes nothing when the
// page's <base> came before the table.
TEST(HtmlScannerTest, ForeignBaseAfterATableKeepsAnEarlierPageBase) {
  ExpectPageBase(
      "<head><base href=\"/a/\"></head><body><table></table>"
      "<svg><base href=\"http://other.example.org/\"/></svg>",
      "/a/");
}

// A <base target> sets no base URL, so it is not adopted: a <base href> after
// a table that follows it is not known to be the page's.
TEST(HtmlScannerTest, BaseTargetBeforeATableDoesNotKeepTheBase) {
  ExpectBaseOrderUnknown(
      "<head><base target=\"_blank\"></head><body><table></table>"
      "<base href=\"http://other.example.org/\">");
}

// The same href twice is one candidate base.
TEST(HtmlScannerTest, RepeatedCandidateBasesAreKeptOnce) {
  HtmlScanner scanner;
  HtmlScanResult scan = scanner.Scan(
      "http://example.com/",
      "<table></table><base href=\"/x/\"><select><base href=\"/x/\">"
      "</select><base href=\"/y/\">");
  ASSERT_TRUE(scan.success);
  EXPECT_EQ((std::vector<std::string>{"/x/", "/y/"}),
            scan.candidate_base_hrefs);
}

// Candidate bases from the parse and from the sweep of passed-through text
// count together: past kMaxCandidateBaseHrefs the scan fails. A scan that
// fails at the parse-side cap still pins its references under every base it
// collected.
TEST(HtmlScannerTest, CandidateBasesFromParseAndSweepShareTheCap) {
  auto page = [](size_t parsed, size_t swept) {
    std::string html =
        "<html><head><script src=\"early.js\" integrity=\"x\"></script>"
        "</head><body><table></table>";
    for (size_t i = 0; i < parsed; ++i) {
      absl::StrAppend(&html, "<base href=\"/p", i, "/\">");
    }
    html += "<noscript><!--</noscript>-->";
    for (size_t i = 0; i < swept; ++i) {
      absl::StrAppend(&html, "<base href=\"/s", i, "/\">");
    }
    return html + "</body></html>";
  };
  HtmlScanner scanner;
  HtmlScanResult at_cap = scanner.Scan("http://example.com/", page(10, 6));
  ASSERT_TRUE(at_cap.success);
  EXPECT_TRUE(at_cap.passed_through);
  EXPECT_EQ(kMaxCandidateBaseHrefs, at_cap.candidate_base_hrefs.size());
  EXPECT_FALSE(scanner.Scan("http://example.com/", page(10, 7)).success);

  // Past the cap on the parse side alone (the parse stops collecting at one
  // over the cap).
  const std::string over = page(kMaxCandidateBaseHrefs + 1, 0);
  HtmlScanResult failed = scanner.Scan("http://example.com/", over);
  EXPECT_FALSE(failed.success);
  const std::vector<std::string> pins =
      ResolvedIntegrityPinnedUrls("http://example.com/", failed);
  const std::vector<DocumentBase> bases =
      PossibleDocumentBases("http://example.com/", failed);
  ASSERT_EQ(1 + kMaxCandidateBaseHrefs + 1, bases.size());
  ASSERT_EQ(bases.size(), pins.size());
  for (const DocumentBase& base : bases) {
    const std::string pin = ResolveAgainstBase(base, "early.js");
    EXPECT_NE(std::find(pins.begin(), pins.end(), pin), pins.end()) << pin;
  }
}

// Past the per-page key cap, the pins leave out whole trailing references:
// each earlier reference is pinned under every base, the likely one included.
TEST(HtmlScannerTest, PinCapLeavesOutWholeReferencesNotOneBase) {
  const size_t refs = kMaxIntegrityPinsPerPage * 3 / 5;  // 600
  std::string html = "<html><head>";
  for (size_t i = 0; i < refs; ++i) {
    absl::StrAppend(&html, "<script src=\"s", i,
                    ".js\" integrity=\"x\"></script>");
  }
  html += "</head><body><table></table><base href=\"/x/\"></body></html>";
  HtmlScanner scanner;
  HtmlScanResult scan = scanner.Scan("http://example.com/p.html", html);
  EXPECT_FALSE(scan.success) << "600 references times 2 bases is over the cap";
  const std::vector<DocumentBase> bases =
      PossibleDocumentBases("http://example.com/p.html", scan);
  ASSERT_EQ(2u, bases.size());
  const std::vector<std::string> pins =
      ResolvedIntegrityPinnedUrls("http://example.com/p.html", scan);
  ASSERT_EQ(kMaxIntegrityPinsPerPage, pins.size());
  const size_t kept = kMaxIntegrityPinsPerPage / 2;
  for (size_t i = 0; i < refs; ++i) {
    const std::string src = absl::StrCat("s", i, ".js");
    for (const DocumentBase& base : bases) {
      const bool pinned =
          std::find(pins.begin(), pins.end(), ResolveAgainstBase(base, src)) !=
          pins.end();
      EXPECT_EQ(i < kept, pinned) << src << " under " << base.url;
    }
  }
}

// A reference resolves under every possible base alike, or depends on which
// base the browser uses.
TEST(HtmlScannerTest, ResolveUnderEveryBaseNeedsOneResult) {
  HtmlScanner scanner;
  const std::string page = "http://example.com/dir/p.html";
  HtmlScanResult same_host =
      scanner.Scan(page, "<table></table><base href=\"/x/\">");
  ASSERT_FALSE(same_host.base_known());
  const std::vector<DocumentBase> same = PossibleDocumentBases(page, same_host);
  EXPECT_EQ(std::nullopt, ResolveUnderEveryBase(same, "a.css"));
  EXPECT_EQ("http://example.com/a.css", ResolveUnderEveryBase(same, "/a.css"));
  EXPECT_EQ("https://cdn.example.com/a.css",
            ResolveUnderEveryBase(same, "https://cdn.example.com/a.css"));
  EXPECT_EQ("http://cdn.example.com/a.css",
            ResolveUnderEveryBase(same, "//cdn.example.com/a.css"));

  HtmlScanResult other_host = scanner.Scan(
      page, "<table></table><base href=\"https://cdn.example.com/x/\">");
  const std::vector<DocumentBase> other =
      PossibleDocumentBases(page, other_host);
  EXPECT_EQ(std::nullopt, ResolveUnderEveryBase(other, "/a.css"));
  EXPECT_EQ(std::nullopt, ResolveUnderEveryBase(other, "//cdn.example.com/a"));
  EXPECT_EQ("data:text/css,a", ResolveUnderEveryBase(other, "data:text/css,a"));

  // A hostless <base> naming the page's own directory fetches what the page
  // URL does.
  HtmlScanResult own_dir =
      scanner.Scan(page, "<table></table><base href=\"/dir/\">");
  ASSERT_FALSE(own_dir.base_known());
  EXPECT_EQ(
      "http://example.com/dir/a.css",
      ResolveUnderEveryBase(PossibleDocumentBases(page, own_dir), "a.css"));

  // A known base: always the resolved URL.
  HtmlScanResult known =
      scanner.Scan(page, "<base href=\"https://cdn.example.com/x/\"><table>");
  ASSERT_TRUE(known.base_known());
  EXPECT_EQ("https://cdn.example.com/x/a.css",
            ResolveUnderEveryBase(PossibleDocumentBases(page, known), "a.css"));
}

// A token over the parser's 10 MB limit stops the parse there: nothing after
// it is scanned. The scan says so through passed_through, as for a parse that
// passed the rest through, and a text sweep still pins the SRI references
// after that token.
TEST(HtmlScannerTest, TokenOverTheParserLimitMarksTheScanPassedThrough) {
  std::string page = "<html><body><script>var a = \"";
  page.append(size_t{10} * 1024 * 1024 + 2, 'A');
  page +=
      "\";</script><link rel=\"stylesheet\" href=\"late.css\">"
      "<script src=\"/late.js\" integrity=\"sha384-a\"></script>"
      "</body></html>";
  HtmlScanner scanner;
  HtmlScanResult scan = scanner.Scan("http://example.com/p.html", page);
  ASSERT_TRUE(scan.success) << scan.error_message;
  EXPECT_TRUE(scan.passed_through);
  EXPECT_FALSE(scan.base_known());
  EXPECT_EQ(std::vector<std::string>{"/late.js"}, scan.integrity_pinned_urls);
}

// Just under the limit the whole page is scanned.
TEST(HtmlScannerTest, TokenUnderTheParserLimitScansTheWholePage) {
  std::string page = "<html><body><script>var a = \"";
  page.append(size_t{1} * 1024 * 1024, 'A');
  page +=
      "\";</script><link rel=\"stylesheet\" href=\"late.css\">"
      "</body></html>";
  HtmlScanner scanner;
  HtmlScanResult scan = scanner.Scan("http://example.com/p.html", page);
  ASSERT_TRUE(scan.success) << scan.error_message;
  EXPECT_FALSE(scan.passed_through);
  EXPECT_EQ(1u, scan.stylesheets.size());
}

// Text the parser passes through may hold a <frameset> start tag, which may
// drop the page's <base>: the base is then not known, and the SRI reference
// after it is pinned under the page URL and the page's <base>. The scan
// parses the page in one piece and the sweep reads all of it, so the
// <frameset> counts wherever it sits in that text. Without one, the page's
// <base> is kept.
TEST(HtmlScannerTest, FramesetInPassedThroughTextLeavesTheBaseUnknown) {
  const char kNewBase[] = "http://example.com/index.html";
  const std::string head =
      absl::StrCat("<head><base href=\"", kNewBase, "\"></head>");
  for (const char* tail : {
           "<svg><desc><th>x<FrameSet>",
           "<svg><desc><th>x<frameset rows=\"*\">"
           "<script src=\"s.js\" integrity=\"x\"></script>",
           "<svg><desc><th>x<script src=\"s.js\" integrity=\"x\"></script>"
           "<FRAMESET>",
       }) {
    const std::string page = head + tail;
    HtmlScanner scanner;
    HtmlScanResult scan = scanner.Scan("http://example.com/dir/p.html", page);
    ASSERT_TRUE(scan.success) << page;
    EXPECT_TRUE(scan.passed_through) << page;
    EXPECT_TRUE(scan.base_order_unknown) << page;
    EXPECT_FALSE(scan.base_known()) << page;
    const std::vector<std::string> urls =
        PossibleSheetUrls("http://example.com/dir/p.html", scan);
    EXPECT_NE(
        std::find(urls.begin(), urls.end(), "http://example.com/dir/s.css"),
        urls.end())
        << page;
    EXPECT_NE(std::find(urls.begin(), urls.end(), "http://example.com/s.css"),
              urls.end())
        << page;
    if (absl::StrContains(page, "s.js")) {
      const std::vector<std::string> pins =
          ResolvedIntegrityPinnedUrls("http://example.com/dir/p.html", scan);
      EXPECT_NE(std::find(pins.begin(), pins.end(), "http://example.com/s.js"),
                pins.end())
          << page;
      EXPECT_NE(
          std::find(pins.begin(), pins.end(), "http://example.com/dir/s.js"),
          pins.end())
          << page;
    }
  }
}

TEST(HtmlScannerTest, PassedThroughTextWithoutFramesetKeepsTheBase) {
  const char kNewBase[] = "http://example.com/index.html";
  HtmlScanner scanner;
  HtmlScanResult scan =
      scanner.Scan("http://example.com/dir/p.html",
                   absl::StrCat("<head><base href=\"", kNewBase,
                                "\"></head><svg><desc><th>x<frame>"));
  ASSERT_TRUE(scan.success);
  EXPECT_TRUE(scan.passed_through);
  EXPECT_FALSE(scan.base_order_unknown);
  EXPECT_TRUE(scan.base_known());
  EXPECT_EQ(kNewBase, scan.base_href);
}

// An <img> after a <plaintext> start tag is text in browsers, so it is not
// the LCP candidate; one before it is.
TEST(HtmlScannerTest, ImageAfterPlaintextIsNotTheLcpCandidate) {
  HtmlScanner scanner;
  HtmlScanResult after = scanner.Scan(
      "http://example.com/",
      "<html><body><plaintext></plaintext>"
      "<section class=\"hero\"><img src=\"/images/hero.jpg\"></section>"
      "</body></html>");
  ASSERT_TRUE(after.success);
  EXPECT_TRUE(after.lcp_candidate.src.empty()) << after.lcp_candidate.src;

  HtmlScanResult before = scanner.Scan(
      "http://example.com/",
      "<html><body>"
      "<section class=\"hero\"><img src=\"/images/hero.jpg\"></section>"
      "<plaintext><img src=\"/images/other.jpg\"></body></html>");
  ASSERT_TRUE(before.success);
  EXPECT_EQ("/images/hero.jpg", before.lcp_candidate.src);
}

// Everything after a <plaintext> start tag is text in browsers, wherever the
// parser closes the element: no stylesheet, <style> or <script> from there
// on is the page's, and the elements stay out of `elements`. The
// <plaintext> itself renders and stays in.
TEST(HtmlScannerTest, ElementsAfterPlaintextAreInert) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "https://example.com/",
      "<html><head><link rel=\"stylesheet\" href=\"/a.css\">"
      "<plaintext></head><body><link rel=\"stylesheet\" href=\"/b.css\">"
      "<style>.x{color:red}</style><div class=\"after\"></div>"
      "</body></html>");
  ASSERT_TRUE(result.success);
  std::vector<std::string> tags;
  tags.reserve(result.elements.size());
  for (const auto& e : result.elements) {
    tags.push_back(e.tag_name);
    for (const auto& cls : e.classes) EXPECT_NE(cls, "after");
  }
  EXPECT_EQ(tags,
            (std::vector<std::string>{"html", "head", "link", "plaintext"}));
  std::vector<std::string> inert;
  inert.reserve(result.inert_elements.size());
  for (const auto& e : result.inert_elements) inert.push_back(e.tag_name);
  EXPECT_EQ(inert, (std::vector<std::string>{"body", "link", "style", "div"}));
  ASSERT_EQ(1u, result.stylesheets.size());
  EXPECT_EQ("/a.css", result.stylesheets[0].href);
  EXPECT_TRUE(result.inline_css.empty());
}

// In HTML content browsers read "<![CDATA[" as a bogus comment that ends at
// the first ">", so a <base> after that ">" is an element and the page's
// base. In SVG content the CDATA section runs to "]]>" and holds only text.
TEST(HtmlScannerTest, CdataInHtmlEndsAtTheFirstGreaterThan) {
  HtmlScanner scanner;
  HtmlScanResult scan =
      scanner.Scan("https://example.com/",
                   "<html><head><![CDATA[ > <base href=\"/cdata/\"> ]]></head>"
                   "<body></body></html>");
  ASSERT_TRUE(scan.success);
  EXPECT_TRUE(scan.has_base_href);
  EXPECT_EQ("/cdata/", scan.base_href);

  HtmlScanner svg_scanner;
  HtmlScanResult in_svg = svg_scanner.Scan(
      "https://example.com/",
      "<html><body><svg><![CDATA[ > <base href=\"/cdata/\"> ]]></svg>"
      "</body></html>");
  ASSERT_TRUE(in_svg.success);
  EXPECT_FALSE(in_svg.has_base_href);
}

}  // namespace

// The hidden bit is the markup's own visibility evidence, so consumers that
// walk the element list (the critical-CSS extractor's position:fixed
// anchoring) can tell a closed panel from an open one without re-parsing.
TEST(HtmlScannerTest, CollectsTheMarkupsVisibilityEvidence) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><body><div class=\"a\">x</div><div class=\"b\" hidden>y</div>"
      "<div class=\"c\" style=\"display: none\">z</div>"
      "<img class=\"d\" width=\"1\" height=\"1\" src=\"p.gif\"></body></html>");
  ASSERT_TRUE(result.success);
  auto find = [&](const std::string& cls) -> const CollectedElement* {
    for (const auto& e : result.elements) {
      for (const auto& c : e.classes) {
        if (c == cls) return &e;
      }
    }
    return nullptr;
  };
  ASSERT_NE(find("a"), nullptr);
  EXPECT_FALSE(find("a")->hidden);
  ASSERT_NE(find("b"), nullptr);
  EXPECT_TRUE(find("b")->hidden) << "the hidden attribute";
  ASSERT_NE(find("c"), nullptr);
  EXPECT_TRUE(find("c")->hidden) << "inline display:none";
  ASSERT_NE(find("d"), nullptr);
  EXPECT_TRUE(find("d")->hidden) << "a 1 px beacon";
}

// The wide bit marks a rendered replaced element whose width, before author
// CSS, may exceed a 320 px phone: the critical-CSS extractor keeps its rules
// for the mobile and tablet blocks wherever it sits.
TEST(HtmlScannerTest, CollectsWhetherAReplacedElementMayExceedAPhone) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><body>"
      "<svg class=\"a\" viewBox=\"0 0 24 24\"><svg class=\"a2\"></svg></svg>"
      "<svg class=\"b\" width=\"24\" viewBox=\"0 0 24 24\"></svg>"
      "<svg class=\"c\" width=\"100%\"></svg>"
      "<iframe class=\"d\" style=\"border:0; WIDTH : 20rem\"></iframe>"
      "<iframe class=\"e\" width=\"560\" height=\"315\"></iframe>"
      "<img class=\"f\" src=\"big.jpg\">"
      "<img class=\"g\" src=\"big.jpg\" width=\"1600\" "
      "style=\"max-width: 100%\">"
      "<img class=\"h\" src=\"x.jpg\" width=\"\" style=\"width:\">"
      "<video class=\"i\" style=\"width: 300px; width: 640px\"></video>"
      "<audio class=\"j\" src=\"a.mp3\"></audio>"
      "<audio class=\"k\" src=\"a.mp3\" controls></audio>"
      "<noscript><img class=\"l\" src=\"big.jpg\"></noscript>"
      "<div class=\"m\"></div>"
      "<img class=\"n\" src=\"s.png\" width=\"320\">"
      "</body></html>");
  ASSERT_TRUE(result.success);
  auto wide = [&](const std::string& cls) -> std::optional<bool> {
    for (const auto& e : result.elements) {
      for (const auto& c : e.classes) {
        if (c == cls) return e.may_exceed_viewport;
      }
    }
    return std::nullopt;
  };
  EXPECT_EQ(wide("a"), true) << "an svg without a width (300 px fallback)";
  EXPECT_EQ(wide("a2"), false) << "an svg inside an svg";
  EXPECT_EQ(wide("b"), false) << "a width attribute that fits";
  EXPECT_EQ(wide("c"), false) << "a percentage width";
  EXPECT_EQ(wide("d"), false) << "an inline width that fits (20rem = 320px)";
  EXPECT_EQ(wide("e"), true) << "the YouTube snippet's width=\"560\"";
  EXPECT_EQ(wide("f"), true) << "an image sized by its own pixels";
  EXPECT_EQ(wide("g"), false) << "an inline max-width that fits";
  EXPECT_EQ(wide("h"), true) << "empty widths are no width";
  EXPECT_EQ(wide("i"), true) << "the last inline width wins";
  EXPECT_EQ(wide("j"), false) << "audio without controls renders nothing";
  EXPECT_EQ(wide("k"), true) << "audio with controls";
  EXPECT_EQ(wide("m"), false) << "not a replaced element";
  EXPECT_EQ(wide("n"), false) << "exactly 320 fits";
  // <noscript> content is not rendered with scripting on; the scanner may or
  // may not collect it, but it is never wide.
  EXPECT_NE(wide("l"), true);
}

// The one resolution rule every consumer of a scan shares. A
// reference resolves against the page URL, or the first <base href> resolved
// against it; a hostless result is the page's own path unless the base names
// another host, in which case it gets that host (and the document's scheme),
// as the browser fetches it. A root-relative <base href> keeps the page's
// host, an explicit default port does not make a base foreign, and a
// protocol-relative reference takes the document's scheme.
TEST(HtmlScannerTest, DocumentBaseResolvesReferencesAsTheBrowserDoes) {
  HtmlScanner scanner;
  const struct {
    const char* page;
    const char* head;
    const char* href;
    const char* resolved;
    const char* host;
    bool cross_host;
  } kCases[] = {
      {"https://example.com/a/p.html", "", "/css/a.css",
       "https://example.com/css/a.css", "example.com", false},
      {"https://example.com/a/p.html", "", "b.css",
       "https://example.com/a/b.css", "example.com", false},
      {"https://example.com/a/p.html", "", "//cdn.example.com/c.css",
       "https://cdn.example.com/c.css", "example.com", false},
      {"https://example.com/a/p.html", "<base href=\"/sub/\">", "a.css",
       "https://example.com/sub/a.css", "example.com", false},
      {"https://example.com/a/p.html", "<base href=\"/sub/\">", "/a.css",
       "https://example.com/a.css", "example.com", false},
      {"https://example.com/a/p.html",
       "<base href=\"https://EXAMPLE.com:443/\">", "/a.css",
       "https://example.com/a.css", "example.com", false},
      {"https://example.com/a/p.html",
       "<base href=\"https://cdn.example.com/assets/\">", "/css/a.css",
       "https://cdn.example.com/css/a.css", "cdn.example.com", true},
      {"https://example.com/a/p.html",
       "<base href=\"https://cdn.example.com/assets/\">", "css/a.css",
       "https://cdn.example.com/assets/css/a.css", "cdn.example.com", true},
      {"https://example.com/a/p.html",
       "<base href=\"https://cdn.example.com/assets/\">",
       "https://example.com/own.css", "https://example.com/own.css",
       "cdn.example.com", true},
      {"http://example.com/a/p.html", "<base href=\"//cdn.example.com/\">",
       "/a.css", "http://cdn.example.com/a.css", "cdn.example.com", true},
      {"http://example.com/a/p.html", "<base href=\"//cdn.example.com/\">",
       "a.css", "http://cdn.example.com/a.css", "cdn.example.com", true},
      // Only the first <base href> counts.
      {"https://example.com/a/p.html",
       "<base href=\"https://cdn.example.com/\"><base href=\"/other/\">",
       "a.css", "https://cdn.example.com/a.css", "cdn.example.com", true},
  };
  for (const auto& c : kCases) {
    HtmlScanResult scan = scanner.Scan(
        c.page,
        absl::StrCat("<html><head>", c.head, "<link rel=\"stylesheet\" href=\"",
                     c.href, "\"></head><body></body></html>"));
    ASSERT_TRUE(scan.success) << c.page << " " << c.head;
    const DocumentBase base = DocumentBaseOf(c.page, scan);
    EXPECT_EQ(c.host, base.host) << c.head << " " << c.href;
    EXPECT_EQ(c.cross_host, base.cross_host) << c.head << " " << c.href;
    EXPECT_EQ(c.resolved, ResolveAgainstBase(base, c.href))
        << c.head << " " << c.href;
  }

  // The worker's page URL is the cache-normalized path, so the page's own
  // host and scheme come from the caller (nginx's Host header and scheme).
  // A <base href> that is an absolute URL makes every result absolute, on
  // the page's own host or not; whether it is foreign needs the page's host.
  HtmlScanResult scan = scanner.Scan(
      "/a/p.html",
      "<html><head><base href=\"https://cdn.example.com/assets/\">"
      "<link rel=\"stylesheet\" href=\"/css/a.css\"></head><body></body>"
      "</html>");
  ASSERT_TRUE(scan.success);
  const DocumentBase known =
      DocumentBaseOf("/a/p.html", scan, "example.com", "https");
  EXPECT_TRUE(known.cross_host);
  EXPECT_EQ("https://cdn.example.com/css/a.css",
            ResolveAgainstBase(known, "/css/a.css"));
  const DocumentBase own =
      DocumentBaseOf("/a/p.html", scan, "CDN.example.com", "https");
  EXPECT_FALSE(own.cross_host);
  EXPECT_EQ("https://cdn.example.com/css/a.css",
            ResolveAgainstBase(own, "/css/a.css"));
  const DocumentBase unknown = DocumentBaseOf("/a/p.html", scan);
  EXPECT_FALSE(unknown.cross_host);
  EXPECT_EQ("cdn.example.com", unknown.host);
  EXPECT_EQ("https://cdn.example.com/css/a.css",
            ResolveAgainstBase(unknown, "/css/a.css"));
  // A reference with a scheme resolves against nothing: an absolute URL as
  // it is, and a data: or javascript: href is no location on any host, with
  // or without a cross-host base.
  for (std::string_view href :
       {"data:text/css,x", "javascript:void(0)", "https://x.example/a.css",
        "mailto:a@example.com"}) {
    EXPECT_EQ(href, ResolveAgainstBase(known, href)) << href;
    EXPECT_EQ(href, ResolveAgainstBase(own, href)) << href;
  }
  // In the form the URL parser writes it.
  EXPECT_EQ("https://x.example/a.css",
            ResolveAgainstBase(known, "HTTPS://X.example:443/a.css"));
  // Not a scheme: a colon after a slash or a query is part of the path.
  EXPECT_EQ("https://cdn.example.com/a/b:c.css",
            ResolveAgainstBase(known, "/a/b:c.css"));
  // A hostless page URL without a base: relative hrefs stay the page's own
  // path, which the caller keys by the page host.
  HtmlScanResult plain =
      scanner.Scan("/a/p.html",
                   "<html><head><link rel=\"stylesheet\" href=\"b.css\"></head>"
                   "<body></body></html>");
  ASSERT_TRUE(plain.success);
  EXPECT_EQ(
      "/a/b.css",
      ResolveAgainstBase(
          DocumentBaseOf("/a/p.html", plain, "example.com", "https"), "b.css"));
}

namespace {

// ---------------------------------------------------------------------------
// The URL parser's reading of base and reference URLs (WHATWG URL Standard).
// Each test names the input, what a browser resolves it to, and a control.
// ---------------------------------------------------------------------------

std::vector<std::string> PinsOf(const std::string& page_url,
                                const std::string& html) {
  HtmlScanner scanner;
  HtmlScanResult scan = scanner.Scan(page_url, html);
  EXPECT_TRUE(scan.success) << html;
  return ResolvedIntegrityPinnedUrls(page_url, scan);
}

// Browsers read '\' as '/' in an http(s) URL: under
// <base href="..\other\"> on http://example.com/a/p.html, a.js is
// http://example.com/other/a.js, and "/\other.example/a.js" is
// http://other.example/a.js.
TEST(HtmlScannerTest, BackslashIsASlashInBaseAndReferences) {
  const std::string page = "http://example.com/a/p.html";
  EXPECT_EQ((std::vector<std::string>{"http://example.com/other/a.js"}),
            PinsOf(page,
                   "<head><base href=\"..\\other\\\">"
                   "<script src=\"a.js\" integrity=\"x\"></script></head>"));
  EXPECT_EQ((std::vector<std::string>{"http://other.example/a.js"}),
            PinsOf(page,
                   "<script src=\"/\\other.example/a.js\" "
                   "integrity=\"x\"></script>"));
  // A cross-host <base> with a backslash after its host.
  HtmlScanner scanner;
  HtmlScanResult cdn =
      scanner.Scan(page, "<base href=\"https://cdn.example.com\\assets\\\">");
  const DocumentBase base = DocumentBaseOf(page, cdn);
  EXPECT_EQ("cdn.example.com", base.host);
  EXPECT_TRUE(base.cross_host);
  EXPECT_EQ("https://cdn.example.com/assets/a.js",
            ResolveAgainstBase(base, "a.js"));
  // In the query a '\' is itself.
  EXPECT_EQ(
      (std::vector<std::string>{"http://example.com/a/a.js?x=\\y"}),
      PinsOf(page, "<script src=\"a.js?x=\\y\" integrity=\"x\"></script>"));
  // Control.
  EXPECT_EQ((std::vector<std::string>{"http://example.com/other/a.js"}),
            PinsOf(page,
                   "<head><base href=\"../other/\">"
                   "<script src=\"a.js\" integrity=\"x\"></script></head>"));
}

// Browsers remove tabs, LFs and CRs, and strip leading and trailing C0
// controls and spaces: <base href=" /x/"> is http://example.com/x/, and
// src="a&#9;.js" is a.js.
TEST(HtmlScannerTest, TabsNewlinesAndSurroundingSpaceAreRemoved) {
  const std::string page = "http://example.com/a/p.html";
  EXPECT_EQ((std::vector<std::string>{"http://example.com/x/a.js"}),
            PinsOf(page,
                   "<head><base href=\" /x/\">"
                   "<script src=\"a.js\" integrity=\"x\"></script></head>"));
  EXPECT_EQ((std::vector<std::string>{"http://example.com/a/a.js"}),
            PinsOf(page, "<script src=\"a&#9;.js\" integrity=\"x\"></script>"));
  EXPECT_EQ((std::vector<std::string>{"http://example.com/x/a.js"}),
            PinsOf(page,
                   "<script src=\"&#10;/x/a&#13;.js \" integrity=\"x\">"
                   "</script>"));
  // A reference that is only spaces names nothing to pin.
  EXPECT_TRUE(
      PinsOf(page, "<script src=\" &#9; \" integrity=\"x\"></script>").empty());
  // Control.
  EXPECT_EQ((std::vector<std::string>{"http://example.com/x/a.js"}),
            PinsOf(page,
                   "<head><base href=\"/x/\">"
                   "<script src=\"a.js\" integrity=\"x\"></script></head>"));
}

// Browsers: on http://example.com/a/p.html?q=1, "?v=2" is
// http://example.com/a/p.html?v=2, "#g" is http://example.com/a/p.html?q=1#g
// and "" is http://example.com/a/p.html?q=1.
TEST(HtmlScannerTest, QueryAndFragmentOnlyReferencesKeepTheFileName) {
  const std::string page = "http://example.com/a/p.html?q=1";
  HtmlScanner scanner;
  const DocumentBase base = DocumentBaseOf(page, scanner.Scan(page, "<p>"));
  EXPECT_EQ("http://example.com/a/p.html?v=2",
            ResolveAgainstBase(base, "?v=2"));
  EXPECT_EQ("http://example.com/a/p.html?q=1#g",
            ResolveAgainstBase(base, "#g"));
  EXPECT_EQ("http://example.com/a/p.html?q=1", ResolveAgainstBase(base, ""));
  EXPECT_EQ((std::vector<std::string>{"http://example.com/a/p.html?v=2"}),
            PinsOf(page, "<script src=\"?v=2\" integrity=\"x\"></script>"));
  // Under a <base href> with a file name, against that file.
  const DocumentBase with_file =
      DocumentBaseOf(page, scanner.Scan(page, "<base href=\"/x/y.html?z#f\">"));
  EXPECT_EQ("http://example.com/x/y.html?v=2",
            ResolveAgainstBase(with_file, "?v=2"));
  EXPECT_EQ("http://example.com/x/y.html?z#g",
            ResolveAgainstBase(with_file, "#g"));
  EXPECT_EQ("http://example.com/x/a.js", ResolveAgainstBase(with_file, "a.js"));
  // Control.
  EXPECT_EQ("http://example.com/a/b.js", ResolveAgainstBase(base, "b.js"));
}

// Only a scheme at the start makes a reference absolute: under
// http://example.com/a/p.html "a.js?cb=http://x" is
// http://example.com/a/a.js?cb=http://x, and under a cross-host
// <base href="https://cdn.example.com/assets/"> "/p?u=https://y" is
// https://cdn.example.com/p?u=https://y.
TEST(HtmlScannerTest, ALaterSchemeDoesNotMakeAReferenceAbsolute) {
  const std::string page = "http://example.com/a/p.html";
  EXPECT_EQ(
      (std::vector<std::string>{"http://example.com/a/a.js?cb=http://x"}),
      PinsOf(page,
             "<script src=\"a.js?cb=http://x\" integrity=\"x\"></script>"));
  EXPECT_EQ((std::vector<std::string>{"https://cdn.example.com/p?u=https://y"}),
            PinsOf(page,
                   "<head><base href=\"https://cdn.example.com/assets/\">"
                   "<script src=\"/p?u=https://y\" integrity=\"x\"></script>"
                   "</head>"));
  // A <base href> with a "://" in its query is still on the page's host.
  HtmlScanner scanner;
  const DocumentBase base = DocumentBaseOf(
      page, scanner.Scan(page, "<base href=\"/x/?u=http://y/\">"));
  EXPECT_FALSE(base.cross_host);
  EXPECT_EQ("example.com", base.host);
  EXPECT_EQ("http://example.com/x/a.js", ResolveAgainstBase(base, "a.js"));
  // Control: an absolute reference.
  EXPECT_EQ((std::vector<std::string>{"https://x.example/a.js"}),
            PinsOf(page,
                   "<script src=\"https://x.example/a.js\" integrity=\"x\">"
                   "</script>"));
}

// A protocol-relative <base href> without a path names its host:
// "a.js" under <base href="//cdn.example.com"> is
// http://cdn.example.com/a.js.
TEST(HtmlScannerTest, ProtocolRelativeBaseWithoutAPathKeepsItsHost) {
  EXPECT_EQ((std::vector<std::string>{"http://cdn.example.com/a.js"}),
            PinsOf("http://example.com/a/p.html",
                   "<head><base href=\"//cdn.example.com\">"
                   "<script src=\"a.js\" integrity=\"x\"></script></head>"));
}

// Browsers use the first <base> with an href attribute, a valueless or empty
// one included (its URL is the page URL), and ignore every later one: under
// <base href><base href=/x/>, a.js is http://example.com/a/a.js.
TEST(HtmlScannerTest, EmptyOrValuelessBaseHrefIsThePageBase) {
  const std::string page = "http://example.com/a/p.html";
  for (const char* first :
       {"<base href>", "<base href=\"\">", "<base href=\" \">"}) {
    const std::string html = absl::StrCat(
        "<head>", first,
        "<base href=\"/x/\"><script src=\"a.js\" integrity=\"x\"></script>"
        "</head>");
    HtmlScanner scanner;
    HtmlScanResult scan = scanner.Scan(page, html);
    ASSERT_TRUE(scan.success) << first;
    EXPECT_TRUE(scan.has_base_href) << first;
    EXPECT_TRUE(scan.base_known()) << first;
    EXPECT_EQ((std::vector<std::string>{"http://example.com/a/a.js"}),
              ResolvedIntegrityPinnedUrls(page, scan))
        << first;
    EXPECT_EQ(page, DocumentBaseOf(page, scan).url) << first;
  }
  // After a table, a valueless <base href> is a candidate like any other.
  HtmlScanner scanner;
  HtmlScanResult after_table = scanner.Scan(
      page, "<table></table><base href><script src=\"a.js\" integrity=\"x\">");
  EXPECT_FALSE(after_table.base_known());
  EXPECT_EQ((std::vector<std::string>{""}), after_table.candidate_base_hrefs);
  // Control: without the first one, /x/ is the page's.
  EXPECT_EQ((std::vector<std::string>{"http://example.com/x/a.js"}),
            PinsOf(page,
                   "<head><base href=\"/x/\">"
                   "<script src=\"a.js\" integrity=\"x\"></script></head>"));
}

// A browser that runs no scripts reads <noscript> content as markup and uses
// a <base href> there: the base is not known, and SRI references are pinned
// under the page URL and that <base> both.
TEST(HtmlScannerTest, BaseInsideNoscriptIsACandidate) {
  const std::string page = "http://example.com/a/p.html";
  HtmlScanner scanner;
  HtmlScanResult scan =
      scanner.Scan(page,
                   "<head><noscript><base href=\"/x/\"></noscript>"
                   "<script src=\"a.js\" integrity=\"x\"></script></head>");
  ASSERT_TRUE(scan.success);
  EXPECT_FALSE(scan.has_base_href);
  EXPECT_TRUE(scan.noscript_base);
  EXPECT_FALSE(scan.base_known());
  EXPECT_TRUE(scan.base_known_with_scripts());
  EXPECT_EQ((std::vector<std::string>{"/x/"}), scan.candidate_base_hrefs);
  EXPECT_EQ((std::vector<std::string>{"http://example.com/a/a.js",
                                      "http://example.com/x/a.js"}),
            ResolvedIntegrityPinnedUrls(page, scan));
  // Base-dependent consumers use only what every base resolves alike.
  const std::vector<DocumentBase> bases = PossibleDocumentBases(page, scan);
  EXPECT_EQ(std::nullopt, ResolveUnderEveryBase(bases, "a.css"));
  EXPECT_EQ("http://example.com/a.css", ResolveUnderEveryBase(bases, "/a.css"));

  // A later <base href> is still the page's for a browser running scripts.
  HtmlScanResult later =
      scanner.Scan(page,
                   "<head><noscript><base href=\"/x/\"></noscript>"
                   "<base href=\"/y/\">"
                   "<script src=\"a.js\" integrity=\"x\"></script></head>");
  EXPECT_TRUE(later.has_base_href);
  EXPECT_EQ("/y/", later.base_href);
  EXPECT_FALSE(later.base_known());
  const std::vector<std::string> pins =
      ResolvedIntegrityPinnedUrls(page, later);
  EXPECT_NE(std::find(pins.begin(), pins.end(), "http://example.com/y/a.js"),
            pins.end());
  EXPECT_NE(std::find(pins.begin(), pins.end(), "http://example.com/x/a.js"),
            pins.end());

  // Controls: a <base href> before the <noscript> is the page's in every
  // browser, and one in a <template> or <noembed> inside the <noscript>, or
  // in a <noscript> inside a <noembed>, is no browser's.
  for (const char* html :
       {"<base href=\"/y/\"><noscript><base href=\"/x/\"></noscript>",
        "<noscript><template><base href=\"/x/\"></template></noscript>",
        "<noscript><noembed><base href=\"/x/\"></noembed></noscript>",
        "<noembed><noscript><base href=\"/x/\"></noscript></noembed>"}) {
    HtmlScanResult control = scanner.Scan(page, html);
    ASSERT_TRUE(control.success) << html;
    EXPECT_TRUE(control.base_known()) << html;
    EXPECT_FALSE(control.noscript_base) << html;
    EXPECT_TRUE(control.candidate_base_hrefs.empty()) << html;
  }
}

// A scan that fails on the candidate <base> cap still sweeps the text the
// parse passed through: the SRI references there are pinned too.
TEST(HtmlScannerTest, FailedCandidateCapStillPinsTheSweptTail) {
  auto page = [](size_t parsed, size_t swept) {
    std::string html =
        "<html><head><script src=\"early.js\" integrity=\"x\"></script>"
        "</head><body><table></table>";
    for (size_t i = 0; i < parsed; ++i) {
      absl::StrAppend(&html, "<base href=\"/p", i, "/\">");
    }
    html += "<noscript><!--</noscript>-->";
    for (size_t i = 0; i < swept; ++i) {
      absl::StrAppend(&html, "<base href=\"/s", i, "/\">");
    }
    return html + "<script src=\"/tail.js\" integrity=\"x\"></script>";
  };
  HtmlScanner scanner;
  for (const auto& [parsed, swept] :
       {std::pair<size_t, size_t>{kMaxCandidateBaseHrefs + 1, 0},
        std::pair<size_t, size_t>{10, 7}}) {
    HtmlScanResult failed =
        scanner.Scan("http://example.com/", page(parsed, swept));
    EXPECT_FALSE(failed.success) << parsed << " " << swept;
    EXPECT_TRUE(failed.passed_through) << parsed << " " << swept;
    EXPECT_LE(failed.candidate_base_hrefs.size(), kMaxCandidateBaseHrefs + 2);
    const std::vector<std::string> pins =
        ResolvedIntegrityPinnedUrls("http://example.com/", failed);
    EXPECT_NE(std::find(pins.begin(), pins.end(), "http://example.com/tail.js"),
              pins.end())
        << parsed << " " << swept;
  }
  // Control: at the cap the scan succeeds and pins the tail.
  HtmlScanResult at_cap = scanner.Scan("http://example.com/", page(10, 6));
  ASSERT_TRUE(at_cap.success);
  const std::vector<std::string> pins =
      ResolvedIntegrityPinnedUrls("http://example.com/", at_cap);
  EXPECT_NE(std::find(pins.begin(), pins.end(), "http://example.com/tail.js"),
            pins.end());
}

// A reference browsers cannot parse (a host with a space, an unclosed IPv6
// literal) names nothing: it is not pinned, not gathered, not hinted, and
// its identity equals only its own text.
TEST(HtmlScannerTest, UnparseableReferenceNamesNothing) {
  const std::string page = "http://example.com/a/p.html";
  for (const char* src : {"https://exa mple.com/a.js", "https://[::1/a.js",
                          "//exa mple.com/a.js"}) {
    EXPECT_TRUE(PinsOf(page, absl::StrCat("<script integrity=\"x\" src=\"", src,
                                          "\"></script>"))
                    .empty())
        << src;
    HtmlScanner scanner;
    const std::vector<DocumentBase> bases =
        PossibleDocumentBases(page, scanner.Scan(page, "<p>"));
    EXPECT_EQ(std::nullopt, ResolveUnderEveryBase(bases, src)) << src;
    EXPECT_EQ("", ResolveAgainstBase(bases.front(), src)) << src;
  }
}

// Browsers remove dot segments from root-relative, protocol-relative and
// absolute http(s) references too, and read "%2e" as ".": under
// http://example.com/a/p.html, "/static/../js/app.js" fetches
// http://example.com/js/app.js. A data: URL is left as it is.
TEST(HtmlScannerTest, DotSegmentsAreRemovedFromEveryHttpReference) {
  const std::string page = "http://example.com/a/p.html";
  EXPECT_EQ((std::vector<std::string>{"http://example.com/js/app.js"}),
            PinsOf(page,
                   "<script integrity=\"x\" src=\"/static/../js/app.js\">"
                   "</script>"));
  EXPECT_EQ(
      (std::vector<std::string>{"https://h.example/y.js"}),
      PinsOf(page,
             "<script integrity=\"x\" src=\"https://h.example/x/../y.js\">"
             "</script>"));
  EXPECT_EQ((std::vector<std::string>{"http://h.example/y.js"}),
            PinsOf(page,
                   "<script integrity=\"x\" src=\"//h.example/x/%2e%2E/y.js\">"
                   "</script>"));
  EXPECT_EQ((std::vector<std::string>{"http://example.com/y.js"}),
            PinsOf(page,
                   "<script integrity=\"x\" src=\".%2e/x/%2e/../y.js\">"
                   "</script>"));
  // A <base href> with dot segments.
  EXPECT_EQ((std::vector<std::string>{"http://example.com/b/a.js"}),
            PinsOf(page,
                   "<head><base href=\"/x/../b/\">"
                   "<script integrity=\"x\" src=\"a.js\"></script></head>"));
  HtmlScanner scanner;
  const DocumentBase base = DocumentBaseOf(page, scanner.Scan(page, "<p>"));
  EXPECT_EQ("data:text/javascript,/x/../y",
            ResolveAgainstBase(base, "data:text/javascript,/x/../y"));
  // Controls.
  EXPECT_EQ("http://example.com/js/app.js",
            ResolveAgainstBase(base, "/js/app.js"));
  EXPECT_EQ("http://example.com/b?q=/x/../y",
            ResolveAgainstBase(base, "/a/../b?q=/x/../y"));
}

// What a browser reads from a URL attribute the parser cannot decode.
TEST(HtmlScannerTest, PercentEncodedUrlAttributeIsTheUrlParsersForm) {
  EXPECT_EQ("/%D0%B1%D0%BB%D0%BE%D0%B3/",
            PercentEncodedUrlAttribute("/\xD0\xB1\xD0\xBB\xD0\xBE\xD0\xB3/"));
  EXPECT_EQ("/%D0%B1.js", PercentEncodedUrlAttribute("/&#1073;.js"));
  EXPECT_EQ("/%D0%B1.js", PercentEncodedUrlAttribute("/&#x431;.js"));
  EXPECT_EQ("/%C3%BC/?a=1&b=2",
            PercentEncodedUrlAttribute("/&uuml;/?a=1&amp;b=2"));
  // Not references: kept.
  EXPECT_EQ("/a&b&#;", PercentEncodedUrlAttribute("/a&b&#;"));
  // Control: plain ASCII is unchanged.
  EXPECT_EQ("/x/a.js", PercentEncodedUrlAttribute("/x/a.js"));
}

// Browsers use a <base href> the parser cannot decode like any other: it is
// the page's first <base>. Its URL-parser form is a candidate, the base is
// not known, and a later <base> is not adopted: under <base href="/блог/">,
// a.js is http://example.com/%D0%B1%D0%BB%D0%BE%D0%B3/a.js.
TEST(HtmlScannerTest, UndecodableBaseHrefIsTheFirstBase) {
  const std::string page = "http://example.com/a/p.html";
  HtmlScanner scanner;
  HtmlScanResult cyrillic =
      scanner.Scan(page,
                   "<head><base href=\"/\xD0\xB1\xD0\xBB\xD0\xBE\xD0\xB3/\">"
                   "<script integrity=\"x\" src=\"a.js\"></script></head>");
  ASSERT_TRUE(cyrillic.success);
  EXPECT_FALSE(cyrillic.has_base_href);
  EXPECT_FALSE(cyrillic.base_known());
  EXPECT_EQ((std::vector<std::string>{"/%D0%B1%D0%BB%D0%BE%D0%B3/"}),
            cyrillic.candidate_base_hrefs);
  EXPECT_EQ((std::vector<std::string>{
                "http://example.com/a/a.js",
                "http://example.com/%D0%B1%D0%BB%D0%BE%D0%B3/a.js"}),
            ResolvedIntegrityPinnedUrls(page, cyrillic));

  for (const char* first :
       {"<base href=\"/\xC3\xBC/\">", "<base href=\"/&#252;&#1073;/\">"}) {
    HtmlScanResult later = scanner.Scan(
        page, absl::StrCat("<head>", first, "<base href=\"/x/\"></head>"));
    ASSERT_TRUE(later.success) << first;
    EXPECT_FALSE(later.has_base_href) << first;
    EXPECT_FALSE(later.base_known()) << first;
    EXPECT_EQ(1u, later.candidate_base_hrefs.size()) << first;
    EXPECT_EQ(std::nullopt, ResolveUnderEveryBase(
                                PossibleDocumentBases(page, later), "a.css"))
        << first;
  }
  // Control: a decodable one is adopted, in the browser's form.
  ExpectPageBase("<head><base href=\"/&#252;/\"><base href=\"/x/\"></head>",
                 "/%C3%BC/");
}

// An SRI reference the parser cannot decode is pinned as the URL parser
// encodes it (and as written): src="/ü.js" fetches /%C3%BC.js.
TEST(HtmlScannerTest, UndecodableIntegrityReferenceIsPinned) {
  const std::string page = "http://example.com/a/p.html";
  // Both readings are the same URL once the URL parser has encoded the
  // bytes as written.
  EXPECT_EQ((std::vector<std::string>{"http://example.com/%C3%BC.js",
                                      "http://example.com/%C3%BC.js"}),
            PinsOf(page,
                   "<script integrity=\"x\" src=\"/\xC3\xBC.js\">"
                   "</script>"));
  EXPECT_EQ((std::vector<std::string>{"http://example.com/&#1073;.js",
                                      "http://example.com/%D0%B1.js"}),
            PinsOf(page,
                   "<link rel=\"stylesheet\" integrity=\"x\" "
                   "href=\"/&#1073;.js\">"));
  // In text the parse passed through.
  HtmlScanner scanner;
  HtmlScanResult swept = scanner.Scan(
      page,
      "<head><base href=\"/b/\"><noscript><!--</noscript>-->"
      "<script integrity=\"x\" src=\"/\xC3\xBC.js\"></script></head>");
  ASSERT_TRUE(swept.passed_through);
  EXPECT_NE(std::find(swept.integrity_pinned_urls.begin(),
                      swept.integrity_pinned_urls.end(), "/%C3%BC.js"),
            swept.integrity_pinned_urls.end());
  // Control.
  EXPECT_EQ((std::vector<std::string>{"http://example.com/u.js"}),
            PinsOf(page, "<script integrity=\"x\" src=\"/u.js\"></script>"));
}

// A <base href> inside a <noscript> in the body is a candidate too.
TEST(HtmlScannerTest, BaseInsideABodyNoscriptIsACandidate) {
  const std::string page = "http://example.com/a/p.html";
  HtmlScanner scanner;
  HtmlScanResult scan = scanner.Scan(
      page,
      "<html><head><script integrity=\"x\" src=\"a.js\"></script></head>"
      "<body><p>x</p><noscript><base href=\"/x/\"></noscript></body></html>");
  ASSERT_TRUE(scan.success);
  EXPECT_TRUE(scan.noscript_base);
  EXPECT_FALSE(scan.base_known());
  EXPECT_EQ((std::vector<std::string>{"http://example.com/a/a.js",
                                      "http://example.com/x/a.js"}),
            ResolvedIntegrityPinnedUrls(page, scan));
}

// The sweep of passed-through text reads a valueless <base href> as the page
// URL: a candidate whose pins are the page URL's.
TEST(HtmlScannerTest, SweptValuelessBaseHrefIsThePageUrl) {
  const std::string page = "http://example.com/a/p.html";
  HtmlScanner scanner;
  HtmlScanResult scan =
      scanner.Scan(page,
                   "<head><script integrity=\"x\" src=\"s.js\"></script>"
                   "<noscript><!--</noscript>--><base href>"
                   "<script integrity=\"x\" src=\"t.js\"></script></head>");
  ASSERT_TRUE(scan.success);
  ASSERT_TRUE(scan.passed_through);
  EXPECT_EQ((std::vector<std::string>{""}), scan.candidate_base_hrefs);
  EXPECT_EQ((std::vector<std::string>{"http://example.com/a/s.js",
                                      "http://example.com/a/t.js"}),
            ResolvedIntegrityPinnedUrls(page, scan));
}

// Browsers decode character references in a URL attribute to Unicode and
// percent-encode the UTF-8: "&uuml;" and "&#252;" are %C3%BC, "&euro;" is
// %E2%82%AC, a numeric 0x80-0x9F is read as Windows-1252 ("&#x80;" is the
// euro sign), and NUL, a surrogate or a value past U+10FFFF is U+FFFD. A
// named reference without its ';' followed by '=' stays as written.
TEST(HtmlScannerTest, PercentEncodedUrlAttributeDecodesAsBrowsersDo) {
  const struct {
    const char* escaped;
    const char* browser;
  } kCases[] = {
      {"/m&uuml;.js", "/m%C3%BC.js"},
      {"/m&#252;.js", "/m%C3%BC.js"},
      {"/m&#xFC.js", "/m%C3%BC.js"},
      {"/a&euro;.js", "/a%E2%82%AC.js"},
      {"/a&hellip;.js", "/a%E2%80%A6.js"},
      {"/a&rsquo;.js", "/a%E2%80%99.js"},
      {"/a&#x80;.js", "/a%E2%82%AC.js"},
      {"/a&#150;.js", "/a%E2%80%93.js"},
      {"/a&#x81;.js", "/a%C2%81.js"},
      {"/a&#0;.js", "/a%EF%BF%BD.js"},
      {"/a&#xD800;.js", "/a%EF%BF%BD.js"},
      {"/a&#x110000;.js", "/a%EF%BF%BD.js"},
      {"?a=1&copy=2", "?a=1&copy=2"},
      {"?x=1&reg=us", "?x=1&reg=us"},
      {"?a=1&copy;=2", "?a=1%C2%A9=2"},
      {"?a=1&copy&b", "?a=1%C2%A9&b"},
      {"?a=1&copyx", "?a=1&copyx"},
      {"?a=1&euro", "?a=1&euro"},
      {"?a=1&amp;b=2", "?a=1&b=2"},
      // Control: plain ASCII.
      {"/x/a.js?v=1", "/x/a.js?v=1"},
  };
  for (const auto& c : kCases) {
    EXPECT_EQ(c.browser, PercentEncodedUrlAttribute(c.escaped)) << c.escaped;
  }
}

// An integrity reference whose characters references are non-ASCII is
// pinned at the URL the browser fetches too, not only at the parser's
// decoding: src="/m&uuml;.js" fetches /m%C3%BC.js.
TEST(HtmlScannerTest, IntegrityReferenceIsPinnedInTheBrowsersForm) {
  const std::string page = "http://example.com/a/p.html";
  const auto pins = [&](const char* src) {
    return PinsOf(page, absl::StrCat("<script integrity=\"x\" src=\"", src,
                                     "\"></script>"));
  };
  // The parser's decoding (the byte 0xFC) as the URL parser encodes it,
  // and the browser's.
  EXPECT_EQ((std::vector<std::string>{"http://example.com/m%FC.js",
                                      "http://example.com/m%C3%BC.js"}),
            pins("/m&uuml;.js"));
  EXPECT_EQ((std::vector<std::string>{"http://example.com/m%FC.js",
                                      "http://example.com/m%C3%BC.js"}),
            pins("/m&#252;.js"));
  for (const auto& [src, browser] :
       {std::pair<const char*, const char*>{"/a&euro;.js",
                                            "http://example.com/a%E2%82%AC.js"},
        {"/a&hellip;.js", "http://example.com/a%E2%80%A6.js"},
        {"/a&rsquo;.js", "http://example.com/a%E2%80%99.js"}}) {
    const std::vector<std::string> got = pins(src);
    EXPECT_NE(std::find(got.begin(), got.end(), browser), got.end()) << src;
  }
  const std::vector<std::string> copy = pins("/a.js?a=1&copy=2");
  EXPECT_NE(
      std::find(copy.begin(), copy.end(), "http://example.com/a.js?a=1&copy=2"),
      copy.end());
  // Control: plain ASCII is pinned once.
  EXPECT_EQ((std::vector<std::string>{"http://example.com/a.js?a=1&b=2"}),
            pins("/a.js?a=1&amp;b=2"));
}

// The work of resolving against many possible bases is counted, not timed:
// each base is parsed once, however many references resolve against it. A
// page with the most candidate <base href>s, each a long path, and many
// integrity references parses no more base spellings than it has bases
// times the spellings each is read under.
TEST(HtmlScannerTest, BasesAreParsedOncePerPage) {
  std::string html = "<html><head><table></table>";
  const std::string long_dir(2000, 'd');
  for (size_t i = 0; i < kMaxCandidateBaseHrefs; ++i) {
    absl::StrAppend(&html, "<base href=\"/", long_dir, i, "/\">");
  }
  for (int i = 0; i < 50; ++i) {
    absl::StrAppend(&html, "<script integrity=\"x\" src=\"s", i,
                    ".js\"></script>");
  }
  HtmlScanner scanner;
  const HtmlScanResult scan = scanner.Scan("/a/p.html", html);
  const size_t bases = PossibleDocumentBaseCount(scan);
  ASSERT_GT(bases, 10u);
  const size_t before = UrlBaseParsesForTest();
  const std::vector<std::string> pins =
      ResolvedIntegrityPinnedUrls("/a/p.html", scan, "example.com", "https");
  EXPECT_EQ(50u * bases, pins.size());
  // Two spellings per path base (its host read two ways).
  EXPECT_LE(UrlBaseParsesForTest() - before, 2 * bases);
}

// The URL parses a scan does are counted, not timed, and weighted by the
// length of the reference (every reference on the page has the same length).
// The count grows with the input as the input grows, whether the page has
// twice the references or references twice as long: a resolution that
// re-read earlier references, or parsed each reference once per byte of it,
// would do four times the parses for twice the input. What one parse costs
// is not measured here; the URL corpus and fuzz lanes cover the parser.
TEST(HtmlScannerTest, ParseCountGrowsLinearlyWithTheInput) {
  // A page of `count` references of each kind, every one `length` bytes:
  // relative, root-relative, protocol-relative and absolute, with dot
  // segments and a query, as stylesheets, scripts and images.
  auto page = [](size_t count, size_t length) {
    auto reference = [length](std::string_view prefix, size_t i) {
      std::string ref = absl::StrCat(prefix, i, "/");
      const std::string tail = absl::StrCat("../f", i, ".css?v=1");
      EXPECT_LT(ref.size() + tail.size(), length);
      ref.append(length - ref.size() - tail.size(), 'x');
      ref += tail;
      return ref;
    };
    std::string html = "<html><head>";
    for (size_t i = 0; i < count; ++i) {
      absl::StrAppend(&html, "<link rel=\"stylesheet\" href=\"",
                      reference("css/", i), "\"><script src=\"",
                      reference("/js/", i), "\"></script>",
                      "<link rel=\"stylesheet\" href=\"",
                      reference("//cdn.example.org/", i), "\"><script src=\"",
                      reference("https://cdn.example.net/", i), "\"></script>");
    }
    html += "</head><body>";
    for (size_t i = 0; i < count; ++i) {
      absl::StrAppend(&html, "<img src=\"", reference("img/./", i), "\">");
    }
    return html + "</body></html>";
  };
  struct Work {
    size_t input = 0;
    size_t parsed = 0;  // parses times the reference length
  };
  for (const char* page_url : {"/a/p.html", "https://example.com/a/p.html"}) {
    for (const char* scheme : {"https", ""}) {
      SCOPED_TRACE(absl::StrCat(page_url, " scheme=", scheme));
      auto work = [&](size_t count, size_t length) {
        const std::string html = page(count, length);
        HtmlScanner scanner;
        const size_t before = UrlParsesForTest();
        const HtmlScanResult scan = scanner.Scan(page_url, html, scheme);
        EXPECT_TRUE(scan.success) << scan.error_message;
        EXPECT_GE(scan.stylesheets.size(), count);
        const size_t parses = UrlParsesForTest() - before;
        // A floor: every one of the 5 * count references is parsed, so a
        // scan that skipped resolution cannot pass the bounds below.
        EXPECT_GE(parses, 5 * count);
        return Work{html.size(), parses * length};
      };
      const size_t count = 200;
      const size_t length = 64;
      const Work once = work(count, length);
      const Work more = work(2 * count, length);
      const Work longer = work(count, 2 * length);
      EXPECT_GT(once.parsed, 0u);
      for (const Work& w : {once, more, longer}) {
        EXPECT_LE(w.parsed, 16 * w.input) << w.parsed << " for " << w.input;
      }
      std::printf("url parses %s scheme=%s: %zu/%zu, %zu/%zu, %zu/%zu\n",
                  page_url, scheme, once.parsed, once.input, more.parsed,
                  more.input, longer.parsed, longer.input);
      EXPECT_LT(more.parsed, 3 * once.parsed) << once.parsed;
      EXPECT_LT(longer.parsed, 3 * once.parsed) << once.parsed;
    }
  }
}

// With the page's scheme known (the worker passes the notification's), a
// reference under the path page URL is read under that one scheme: two
// parses per resolution (its host read two ways), not four. Without it each reference is
// read under http and https too, so a reference whose resource depends on
// the scheme names none.
TEST(HtmlScannerTest, KnownSchemeResolvesUnderOneReading) {
  std::string html = "<html><head>";
  constexpr int kSheets = 100;
  for (int i = 0; i < kSheets; ++i) {
    absl::StrAppend(&html, "<link rel=\"stylesheet\" href=\"css/s", i,
                    ".css\">");
  }
  html += "</head><body></body></html>";
  HtmlScanner scanner;
  size_t before = UrlParsesForTest();
  HtmlScanResult known = scanner.Scan("/a/p.html", html, "https");
  ASSERT_TRUE(known.success);
  const size_t known_parses = UrlParsesForTest() - before;
  before = UrlParsesForTest();
  HtmlScanResult unknown = scanner.Scan("/a/p.html", html);
  ASSERT_TRUE(unknown.success);
  const size_t unknown_parses = UrlParsesForTest() - before;
  // Each sheet is resolved once in a scan (its identity; a reference that
  // names no host has no preconnect origin to resolve) and read once more
  // for whether it names the page; the known scheme saves the two extra
  // readings of the resolution.
  EXPECT_LE(known_parses, 3u * kSheets) << unknown_parses;
  EXPECT_GE(unknown_parses, known_parses + 2u * kSheets) << known_parses;

  // The scheme decides what "https:x.css" names: a path on an https page,
  // the host x.css on an http one; unknown, nothing.
  const char* kRef = "<link rel=\"stylesheet\" href=\"https:x.css\">";
  const DocumentBase https_base =
      DocumentBaseOf("/a/p.html", scanner.Scan("/a/p.html", kRef, "https"),
                     "example.com", "https");
  EXPECT_EQ("/a/x.css", ResolveAgainstBase(https_base, "https:x.css"));
  const DocumentBase http_base =
      DocumentBaseOf("/a/p.html", scanner.Scan("/a/p.html", kRef, "http"),
                     "example.com", "http");
  EXPECT_EQ("https://x.css/", ResolveAgainstBase(http_base, "https:x.css"));
  const DocumentBase no_scheme =
      DocumentBaseOf("/a/p.html", scanner.Scan("/a/p.html", kRef));
  EXPECT_EQ("", ResolveAgainstBase(no_scheme, "https:x.css"));
}

// Browsers ignore a <base href> that is a data: or javascript: URL: the
// page URL stays the base (the fallback base URL). Other URLs without a
// host (about:blank, mailto:) are adopted, and resolve nothing.
TEST(HtmlScannerTest, DataAndJavascriptBaseHrefsAreIgnored) {
  for (const char* href : {"javascript:void(0)", "data:text/html,x",
                           "JavaScript:;", "java&#9;script:x", " data:,"}) {
    const std::string html =
        absl::StrCat("<head><base href=\"", href,
                     "\"><script src=\"/a.js\" integrity=\"x\"></script>"
                     "<link rel=\"stylesheet\" href=\"s.css\"></head>");
    HtmlScanner scanner;
    const HtmlScanResult scan =
        scanner.Scan("/a/p.html", html, "https", "example.com");
    ASSERT_TRUE(scan.success) << href;
    EXPECT_EQ(
        (std::vector<std::string>{"/a.js"}),
        ResolvedIntegrityPinnedUrls("/a/p.html", scan, "example.com", "https"))
        << href;
    EXPECT_EQ("/a/p.html",
              DocumentBaseOf("/a/p.html", scan, "example.com", "https").url)
        << href;
    // The gather resolves against the page URL too.
    EXPECT_EQ("/a/s.css", ResolveUnderEveryBase(
                              PossibleDocumentBases("/a/p.html", scan,
                                                    "example.com", "https"),
                              "s.css"))
        << href;
  }
  // Control: an about:blank base is adopted, and a relative reference under
  // it names nothing.
  HtmlScanner scanner;
  const HtmlScanResult blank =
      scanner.Scan("/a/p.html",
                   "<head><base href=\"about:blank\">"
                   "<script src=\"a.js\" integrity=\"x\"></script></head>",
                   "https", "example.com");
  EXPECT_TRUE(
      ResolvedIntegrityPinnedUrls("/a/p.html", blank, "example.com", "https")
          .empty());
}

// The query-as-written pin is also made on the decoded path, the key nginx
// makes for a client that sends the query's bytes as written and the path
// encoded: "/js/gr\xC3\xB6\xC3\x9F" "e.js?v='1'" and "/js/a b.js?v='1'".
TEST(HtmlScannerTest, QueryAsWrittenIsPinnedOnTheDecodedPathToo) {
  HtmlScanner scanner;
  for (const auto& [src, decoded] :
       std::vector<std::pair<std::string, std::string>>{
           {"/js/gr\xC3\xB6\xC3\x9F"
            "e.js?v='1'",
            "/js/gr\xC3\xB6\xC3\x9F"
            "e.js?v='1'"},
           {"/js/a b.js?v='1'", "/js/a b.js?v='1'"},
           {"js/a.js?v='1'", "/a b/js/a.js?v='1'"},
       }) {
    const HtmlScanResult scan = scanner.Scan(
        "/a b/p.html",
        absl::StrCat("<script integrity=\"x\" src=\"", src, "\"></script>"),
        "https", "example.com");
    const std::vector<std::string> pins = ResolvedIntegrityPinnedUrls(
        "/a b/p.html", scan, "example.com", "https");
    EXPECT_NE(std::find(pins.begin(), pins.end(), decoded), pins.end()) << src;
  }
}

// The same count with a long <base href>: every reference resolves against
// it, and the base is parsed a constant number of times however many
// references there are, so the parse work counted here (the base's parses
// times its length plus the references' parses times theirs) is linear in
// the page: twice the references, or a base twice as long, at most doubles
// it. Not counted: each resolved URL under such a base is as long as the
// base, so writing it out still costs the base's length per reference.
TEST(HtmlScannerTest, ParseCountGrowsLinearlyWithALongBase) {
  constexpr size_t kRefLength = 32;
  auto page = [](size_t base_length, size_t count) {
    std::string html = absl::StrCat("<html><head><base href=\"/",
                                    std::string(base_length, 'b'), "/\">");
    for (size_t i = 0; i < count; ++i) {
      std::string ref = absl::StrCat("css/s", i, ".css?v=");
      ref.append(kRefLength - ref.size(), 'x');
      absl::StrAppend(&html, "<link rel=\"stylesheet\" href=\"", ref, "\">");
    }
    return html + "</head><body></body></html>";
  };
  struct Work {
    size_t input = 0;
    size_t parsed = 0;
  };
  for (const char* scheme : {"https", ""}) {
    SCOPED_TRACE(absl::StrCat("scheme=", scheme));
    auto work = [&](size_t base_length, size_t count) {
      const std::string html = page(base_length, count);
      HtmlScanner scanner;
      const size_t parses_before = UrlParsesForTest();
      const size_t bases_before = UrlBaseParsesForTest();
      const HtmlScanResult scan = scanner.Scan("/a/p.html", html, scheme);
      EXPECT_TRUE(scan.success) << scan.error_message;
      EXPECT_EQ(count, scan.stylesheets.size());
      const size_t bases = UrlBaseParsesForTest() - bases_before;
      const size_t parses = UrlParsesForTest() - parses_before;
      return Work{html.size(),
                  bases * (base_length + 2) + (parses - bases) * kRefLength};
    };
    const size_t base_length = 64 * 1024;
    const size_t count = 200;
    const Work once = work(base_length, count);
    const Work more = work(base_length, 2 * count);
    const Work longer = work(2 * base_length, count);
    for (const Work& w : {once, more, longer}) {
      EXPECT_LE(w.parsed, 16 * w.input) << w.parsed << " for " << w.input;
    }
    std::printf("long-base work scheme=%s: %zu/%zu, %zu/%zu, %zu/%zu\n", scheme,
                once.parsed, once.input, more.parsed, more.input, longer.parsed,
                longer.input);
    EXPECT_LT(more.parsed, 3 * once.parsed) << once.parsed;
    EXPECT_LT(longer.parsed, 3 * once.parsed) << once.parsed;
  }
}

namespace {

// A host written longer than the URL parser reads may still be one a
// browser fetches: IDNA drops soft hyphens, so this host is example.com.
std::string SoftHyphenHostUrl(std::string_view path) {
  std::string url = "https://ex";
  for (int i = 0; i < 200; ++i) url += "%C2%AD";
  return absl::StrCat(url, "ample.com", path);
}

}  // namespace

// An integrity reference so written is not read as fetching nothing: the
// scan fails rather than leave it unpinned. A reference without integrity
// so written does not fail the scan (it is left as written).
TEST(HtmlScannerTest, IntegrityReferenceWithAnOverlongHostFailsTheScan) {
  HtmlScanner scanner;
  const std::string src = SoftHyphenHostUrl("/app.js");
  const HtmlScanResult pinned = scanner.Scan(
      "/p.html",
      absl::StrCat("<html><head><script src=\"/a.js\" integrity=\"x\">"
                   "</script><script src=\"",
                   src, "\" integrity=\"y\"></script></head></html>"),
      "https", "example.com");
  EXPECT_FALSE(pinned.success);
  const HtmlScanResult plain =
      scanner.Scan("/p.html",
                   absl::StrCat("<html><head><script src=\"", src,
                                "\"></script></head></html>"),
                   "https", "example.com");
  EXPECT_TRUE(plain.success) << plain.error_message;
}

// A <base href> so written is not dropped for the page URL (a browser adopts
// it): the scan fails, for the adopted base and for one whose place in the
// document is not known.
TEST(HtmlScannerTest, BaseHrefWithAnOverlongHostFailsTheScan) {
  HtmlScanner scanner;
  const std::string base = SoftHyphenHostUrl("/");
  const HtmlScanResult adopted = scanner.Scan(
      "/p.html",
      absl::StrCat("<html><head><base href=\"", base,
                   "\"><script src=\"a.js\"></script></head></html>"),
      "https", "example.com");
  EXPECT_FALSE(adopted.success);
  // A <base> past the point the parse passed through: a candidate base.
  const HtmlScanResult candidate =
      scanner.Scan("/p.html",
                   absl::StrCat("<html><head><script src=\"a.js\"></script>"
                                "<noscript><!--</noscript>--><base href=\"",
                                base, "\"></head></html>"),
                   "https", "example.com");
  EXPECT_EQ(std::vector<std::string>{base}, candidate.candidate_base_hrefs);
  EXPECT_FALSE(candidate.success);
  // Control: the same page with the host written plainly scans.
  const HtmlScanResult plain =
      scanner.Scan("/p.html",
                   "<html><head><base href=\"https://example.com/\"><script "
                   "src=\"a.js\"></script></head></html>",
                   "https", "example.com");
  EXPECT_TRUE(plain.success) << plain.error_message;
}

// A reference may be pinned in up to three forms under each base (the
// resolved URL, and with the query as written on it and on its decoded
// path). The scan counts them: a page whose pins would pass the cap fails,
// so a page that is optimized is never only partly pinned.
TEST(HtmlScannerTest, PinFormsCountTowardsTheCap) {
  // A reference with a non-ASCII path and a query with '\'': the scan keeps
  // it twice (as the parser decodes it and as the browser encodes it), and
  // each resolves to three pin forms.
  const auto page = [](size_t references) {
    std::string html = "<head>";
    for (size_t i = 0; i < references; ++i) {
      absl::StrAppend(&html, "<script integrity=\"x\" src=\"/m\xC3\xBC", i,
                      ".js?v='1'\"></script>");
    }
    return html + "</head>";
  };
  HtmlScanner scanner;
  const size_t at_cap =
      kMaxIntegrityPinsPerPage / (2 * kIntegrityPinFormsPerBase);  // 166
  for (size_t references : {at_cap, at_cap + 1, size_t{200}}) {
    const HtmlScanResult scan =
        scanner.Scan("/a/p.html", page(references), "https", "example.com");
    const std::vector<std::string> pins =
        ResolvedIntegrityPinnedUrls("/a/p.html", scan, "example.com", "https");
    if (scan.success) {
      // Every reference pinned: its last one too.
      EXPECT_EQ(2 * references * kIntegrityPinFormsPerBase, pins.size())
          << references;
      EXPECT_NE(
          std::find(pins.begin(), pins.end(),
                    absl::StrCat("/m\xC3\xBC", references - 1, ".js?v='1'")),
          pins.end())
          << references;
    }
    EXPECT_EQ(references <= at_cap, scan.success) << references;
  }
}

// An integrity reference is also pinned with its query as written: a front
// end keys the query as the client sent it, and a client may send a byte the
// URL Standard encodes ('\'') as it is.
TEST(HtmlScannerTest, IntegrityReferenceIsPinnedWithItsQueryAsWritten) {
  const std::string page = "http://example.com/a/p.html";
  EXPECT_EQ((std::vector<std::string>{"http://example.com/a.js?x=%27y%27",
                                      "http://example.com/a.js?x='y'"}),
            PinsOf(page,
                   "<script integrity=\"x\" src=\"/a.js?x='y'\">"
                   "</script>"));
  // Control: a query the URL Standard leaves as it is is pinned once.
  EXPECT_EQ((std::vector<std::string>{"http://example.com/a.js?x=1#f"}),
            PinsOf(page,
                   "<script integrity=\"x\" src=\"/a.js?x=1#f\">"
                   "</script>"));
}

// A page URL is the decoded request path: a '\' in it is a byte of a
// segment, so a relative reference resolves under it, not under a split
// directory.
TEST(HtmlScannerTest, BackslashInThePagePathIsAByte) {
  HtmlScanner scanner;
  const DocumentBase base =
      DocumentBaseOf("/a\\b/p.html", scanner.Scan("/a\\b/p.html", "<p>"),
                     "example.com", "https");
  EXPECT_EQ("/a%5Cb/s.css", ResolveAgainstBase(base, "s.css"));
}

// A <base href> with a non-ASCII character reference is adopted in the
// browser's form: under <base href="/m&uuml;/"> a.js is /m%C3%BC/a.js.
TEST(HtmlScannerTest, BaseHrefIsAdoptedInTheBrowsersForm) {
  const std::string page = "http://example.com/a/p.html";
  HtmlScanner scanner;
  HtmlScanResult scan =
      scanner.Scan(page,
                   "<head><base href=\"/m&uuml;/\">"
                   "<script integrity=\"x\" src=\"a.js\"></script></head>");
  ASSERT_TRUE(scan.success);
  EXPECT_TRUE(scan.has_base_href);
  EXPECT_TRUE(scan.base_known());
  EXPECT_EQ("/m%C3%BC/", scan.base_href);
  EXPECT_EQ((std::vector<std::string>{"http://example.com/m%C3%BC/a.js"}),
            ResolvedIntegrityPinnedUrls(page, scan));
  // Control.
  ExpectPageBase("<head><base href=\"/m/\"></head>", "/m/");
}

// "lang" and "rang" are the angle brackets U+27E8 and U+27E9 in browsers
// (HTML5), not the HTML4 U+2329 and U+232A.
TEST(HtmlScannerTest, LangAndRangAreTheHtml5AngleBrackets) {
  EXPECT_EQ("/%E2%9F%A8x%E2%9F%A9",
            PercentEncodedUrlAttribute("/&lang;x&rang;"));
  // Control: another multi-byte reference.
  EXPECT_EQ("/%E2%86%92", PercentEncodedUrlAttribute("/&rarr;"));
}

// The local table of multi-byte references matches the parser's: each name
// is one the parser cannot decode (it is multi-byte there), and the table
// is sorted byte-wise for its binary search.
TEST(HtmlScannerTest, MultiByteReferenceTableMatchesTheParser) {
  const std::vector<std::string_view> names = MultiByteReferenceNames();
  ASSERT_FALSE(names.empty());
  EXPECT_TRUE(std::is_sorted(names.begin(), names.end()));
  EXPECT_EQ(std::adjacent_find(names.begin(), names.end()), names.end());
  for (std::string_view name : names) {
    const std::string reference = absl::StrCat("&", name, ";");
    std::string buf;
    bool decoding_error = false;
    (void)net_instaweb::HtmlKeywords::Unescape(reference, &buf,
                                               &decoding_error);
    EXPECT_TRUE(decoding_error) << name;
    bool exact = false;
    EXPECT_EQ(std::string::npos,
              PercentEncodedUrlAttribute(reference, &exact).find('&'))
        << name;
    EXPECT_TRUE(exact) << name;
  }
  // Control: a single-byte name decodes in the parser.
  std::string buf;
  bool decoding_error = true;
  (void)net_instaweb::HtmlKeywords::Unescape("&uuml;", &buf, &decoding_error);
  EXPECT_FALSE(decoding_error);
}

// A stylesheet href the parser cannot decode is recorded as the browser
// reads it: href="/css/größe.css" is /css/gr%C3%B6%C3%9Fe.css. One whose
// URL is not known for certain (an HTML5-only reference such as
// "&NotEqualTilde;") is flagged; an empty href stays empty.
TEST(HtmlScannerTest, UndecodableStylesheetHrefIsTheBrowsersForm) {
  HtmlScanner scanner;
  HtmlScanResult scan =
      scanner.Scan("http://example.com/",
                   "<html><head>"
                   "<link rel=\"stylesheet\" href=\"/css/gr\xC3\xB6\xC3\x9F"
                   "e.css\">"
                   "<link rel=\"stylesheet\" href=\"/a&NotEqualTilde;b.css\">"
                   "<link rel=\"stylesheet\" href=\"\">"
                   "<link rel=\"stylesheet\" href=\"/plain.css\">"
                   "</head></html>");
  ASSERT_TRUE(scan.success);
  ASSERT_EQ(4u, scan.stylesheets.size());
  EXPECT_EQ("/css/gr%C3%B6%C3%9Fe.css", scan.stylesheets[0].href);
  EXPECT_FALSE(scan.stylesheets[0].href_unknown);
  EXPECT_EQ("/a&NotEqualTilde;b.css", scan.stylesheets[1].href);
  EXPECT_TRUE(scan.stylesheets[1].href_unknown);
  EXPECT_EQ("", scan.stylesheets[2].href);
  EXPECT_FALSE(scan.stylesheets[2].href_unknown);
  EXPECT_EQ("/plain.css", scan.stylesheets[3].href);
  EXPECT_FALSE(scan.stylesheets[3].href_unknown);
}

// --- Font preload inputs: the page's text code points and the author's
// font preloads.

TEST(CodePointSetTest, AddsContainsAndIntersects) {
  CodePointSet set;
  EXPECT_TRUE(set.empty());
  EXPECT_FALSE(set.MayIntersect(0, 0x10FFFF));
  set.Add('a');
  set.Add(0x4E2D);   // CJK
  set.Add(0x1F600);  // astral
  set.Add('a');
  EXPECT_EQ(set.size(), 3u);
  EXPECT_TRUE(set.Contains('a'));
  EXPECT_FALSE(set.Contains('b'));
  EXPECT_TRUE(set.MayIntersect(0x0, 0xFF));
  EXPECT_FALSE(set.MayIntersect(0x100, 0x4E2C));
  EXPECT_TRUE(set.MayIntersect(0x4E00, 0x9FFF));
  EXPECT_TRUE(set.MayIntersect(0x1F000, 0x1FFFF));
  EXPECT_FALSE(set.MayIntersect(0x20000, 0x10FFFF));
  set.MarkUncertain();
  EXPECT_TRUE(set.MayIntersect(0x20000, 0x10FFFF));
}

TEST(CodePointSetTest, TooManyAstralCodePointsMakeItUncertain) {
  CodePointSet set;
  for (uint32_t cp = 0x10000; cp < 0x10000 + CodePointSet::kMaxAstral; ++cp) {
    set.Add(cp);
  }
  EXPECT_FALSE(set.uncertain());
  set.Add(0x20000);
  EXPECT_TRUE(set.uncertain());
}

TEST(CodePointSetTest, TextIsDecodedAsBrowsersReadIt) {
  net_instaweb::HtmlKeywords::Init();
  CodePointSet set;
  AddTextCodePoints("A&amp;&#x4E2D;&#20013;&eacute;\xC3\xBC \t\n", &set);
  EXPECT_TRUE(set.Contains('A'));
  EXPECT_TRUE(set.Contains('&'));
  EXPECT_TRUE(set.Contains(0x4E2D));
  EXPECT_TRUE(set.Contains(0xE9));
  EXPECT_TRUE(set.Contains(0xFC));
  EXPECT_FALSE(set.Contains(' '));
  EXPECT_FALSE(set.Contains('\n'));
  EXPECT_FALSE(set.uncertain());
  EXPECT_EQ(set.size(), 5u);
}

TEST(CodePointSetTest, UnreadableTextMakesItUncertain) {
  net_instaweb::HtmlKeywords::Init();
  {
    CodePointSet set;
    AddTextCodePoints("caf\xE9", &set);  // Latin-1, not UTF-8
    EXPECT_TRUE(set.uncertain());
  }
  {
    CodePointSet set;
    AddTextCodePoints("&nosuchreference;", &set);
    EXPECT_TRUE(set.uncertain());
  }
  {
    CodePointSet set;
    AddTextCodePoints("a & b &c", &set);  // not references
    EXPECT_FALSE(set.uncertain());
    EXPECT_TRUE(set.Contains('&'));
  }
}

TEST(HtmlScannerTest, BodyCodePointsLeaveOutTextThatIsNotRendered) {
  HtmlScanner scanner;
  scanner.set_collect_font_preload_inputs(true);
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head><title>\xE4\xB8\xAD</title><style>p{}</style></head>"
      "<body><p>ab</p><script>var x='\xC3\xA9';</script>"
      "<noscript>\xC3\xBC</noscript><template>\xC3\xB1</template>"
      "<p>&#x416;</p></body></html>");
  ASSERT_TRUE(result.success);
  const CodePointSet& set = result.body_code_points;
  EXPECT_FALSE(set.uncertain());
  EXPECT_TRUE(set.Contains('a'));
  EXPECT_TRUE(set.Contains('b'));
  EXPECT_TRUE(set.Contains(0x416));
  EXPECT_FALSE(set.Contains(0x4E2D));  // <title>
  EXPECT_FALSE(set.Contains('p'));     // <style>
  EXPECT_FALSE(set.Contains(0xE9));    // <script>
  EXPECT_FALSE(set.Contains(0xFC));    // <noscript>
  EXPECT_FALSE(set.Contains(0xF1));    // <template>
}

TEST(HtmlScannerTest, AuthorFontPreloadsAreCollected) {
  HtmlScanner scanner;
  scanner.set_collect_font_preload_inputs(true);
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head>"
      "<link rel=\"PreLoad\" as=\"FONT\" href=\"/f/a.woff2\" crossorigin>"
      "<link rel=\"preload\" as=\"style\" href=\"/s.css\">"
      "<link rel=\"preload\" as=\"font\" href=\"/f/ours.woff2\" "
      "data-pagespeed-hint>"
      "<link rel=\"preload stylesheet\" as=\"font\" href=\"b&amp;c.woff2\">"
      "<link rel=\"preload\" as=\"font\">"
      "<noscript><link rel=\"preload\" as=\"font\" href=\"/n.woff2\">"
      "</noscript>"
      "</head><body></body></html>");
  ASSERT_TRUE(result.success);
  ASSERT_EQ(result.font_preload_hrefs.size(), 2u);
  EXPECT_EQ(result.font_preload_hrefs[0], "/f/a.woff2");
  EXPECT_EQ(result.font_preload_hrefs[1], "b&c.woff2");
  EXPECT_EQ(result.font_preload_count, 2u);
}

// Off by default: a scan that does not feed the font preload checks pays
// nothing for them.
TEST(HtmlScannerTest, FontPreloadInputsAreNotCollectedByDefault) {
  HtmlScanner scanner;
  HtmlScanResult result = scanner.Scan(
      "http://example.com/",
      "<html><head><link rel=preload as=font href=/f.woff2 crossorigin>"
      "</head><body><p>Hello</p></body></html>");
  ASSERT_TRUE(result.success);
  EXPECT_FALSE(result.font_preload_inputs_collected);
  EXPECT_TRUE(result.body_code_points.empty());
  EXPECT_FALSE(result.body_code_points.uncertain());
  EXPECT_TRUE(result.font_preload_hrefs.empty());
  EXPECT_EQ(result.font_preload_count, 0u);
}

TEST(HtmlScannerTest, AuthorFontPreloadsAreCappedButCounted) {
  std::string html = "<html><head>";
  for (size_t i = 0; i < HtmlScanResult::kMaxFontPreloadHrefs + 3; ++i) {
    absl::StrAppend(&html, "<link rel=preload as=font href=/f", i, ".woff2>");
  }
  absl::StrAppend(&html, "</head><body></body></html>");
  HtmlScanner scanner;
  scanner.set_collect_font_preload_inputs(true);
  HtmlScanResult result = scanner.Scan("http://example.com/", html);
  ASSERT_TRUE(result.success);
  EXPECT_EQ(result.font_preload_hrefs.size(),
            HtmlScanResult::kMaxFontPreloadHrefs);
  EXPECT_EQ(result.font_preload_count,
            HtmlScanResult::kMaxFontPreloadHrefs + 3);
}

}  // namespace
}  // namespace pagespeed
