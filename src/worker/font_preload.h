// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - Font preload selection (enable_font_preload)
//
// The browser analysis names, per viewport, the web fonts that visible text
// above the fold is set in (ViewportProfile::font_preload_candidates, see
// src/browser/font_candidate_walk.h). The profile is shared by every page of
// a template and was written from page-controlled bytes, so before a
// candidate becomes a <link rel="preload" as="font"> the worker checks it
// against the page it is about to serve:
//
//   SelectFontPreloadCandidates (here, from the page's scan and stylesheet):
//     - same-origin with the page;
//     - the page's combined stylesheet is complete, and the candidate is one
//       of its woff2 @font-face sources (catches a stale profile after a CSS
//       change);
//     - the page's text holds a code point in the face's unicode-range (a
//       sibling page may use none of a subset's characters);
//     - not already preloaded by the author.
//   HtmlTransformFilter, at emission (FontPreloadAllowedByCsps here):
//     - the page's header and <meta> Content-Security-Policy allow the font
//       (font-src, else default-src; dropped when that is not certain);
//     - the preload URL checks and the sub-resource gate;
//     - at most kMaxFontPreloadsPerPage preloads, the author's own included,
//       taken in rank order after every other drop.
//
// The analysis already kept only URLs Chrome requested as fonts.

#ifndef PAGESPEED_SRC_WORKER_FONT_PRELOAD_H_
#define PAGESPEED_SRC_WORKER_FONT_PRELOAD_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "src/browser/optimization_profile.h"
#include "src/worker/html_scanner.h"

namespace pagespeed {

// Font preloads per page, the author's own included.
inline constexpr size_t kMaxFontPreloadsPerPage = 2;

// Why a candidate was not preloaded. Reported in the log, one line each.
enum class FontPreloadDrop : uint8_t {
  kCrossOrigin,      // not the page's own origin
  kCssIncomplete,    // the page's stylesheet is not completely known
  kNotInCurrentCss,  // not a woff2 @font-face source of the current CSS
  kBadUnicodeRange,  // the stored unicode-range does not parse
  kNoCharacters,     // the page has no text in the face's unicode-range
  kAuthorDuplicate,  // the author preloads it already
  kUrlForm,          // no href resolves as the CSS does on every host
  kCsp,              // a Content-Security-Policy may block it
  kGate,             // the preload URL checks or the sub-resource gate
  kCap,              // over kMaxFontPreloadsPerPage
};
std::string_view FontPreloadDropName(FontPreloadDrop reason);

struct FontPreloadDropped {
  std::string url;
  FontPreloadDrop reason;
};

// What SelectFontPreloadCandidates knows about the page.
struct FontPreloadPage {
  // "scheme://host[:port]", lowercase, as the analysis document's URLs carry
  // it: candidates must start with this followed by '/'.
  std::string origin;
  // The page's combined stylesheet is complete: every declared sheet was
  // gathered, and every sheet is on the page's own origin (a root-relative
  // font URL in a sheet elsewhere resolves against that sheet's host, not
  // the page's), and the scan read the whole document.
  bool css_complete = false;
  // The woff2 @font-face sources of the combined stylesheet
  // (ExtractFontUrls, uncapped). Absolute and root-relative sources are
  // listed, and so are sheet-relative ones, which the combined-CSS build
  // (Worker::BuildCombinedCss) has already rebased for the document.
  struct CssFontSource {
    // Resolved to an absolute URL on the page's origin, as the analysis
    // names its candidates.
    std::string absolute;
    // The href a preload for it carries: the same form the stylesheet uses,
    // so that it names what the stylesheet fetches on every host the stored
    // page is served under (host aliases share one stored copy, and the
    // origin here is the alias target). Absolute for an absolute source;
    // root-relative for a root-relative one, which resolves against the
    // visitor's host as the stylesheet's reference does. Empty when that is
    // not certain: a root-relative source while the document has a <base
    // href> or a sheet is linked by absolute or protocol-relative URL (its
    // root-relative references resolve against the sheet's host), or one
    // URL written both ways.
    std::string href;
  };
  std::vector<CssFontSource> css_fonts;
  // The text the page renders (HtmlScanResult::body_code_points); null skips
  // the check.
  const CodePointSet* body_code_points = nullptr;
  // The author's font preloads, resolved to absolute URLs (those whose URL
  // is not known are left out here, and still count toward the cap).
  std::vector<std::string> author_preloads;
};

struct FontPreloadSelection {
  // Still candidates, best first, as their preload hrefs
  // (FontPreloadPage::CssFontSource::href).
  std::vector<std::string> urls;
  std::vector<FontPreloadDropped> dropped;
};

// The most @font-face sources FontPreloadPageFor reads from one combined
// stylesheet; a sheet with more counts as not completely known.
inline constexpr size_t kMaxCssFontSources = 4096;

// FontPreloadPage for the page being served. `page_url`, `page_host` and
// `page_scheme` as for DocumentBaseOf (the worker's cache-normalized path,
// the Host and the scheme). `combined_css` is Worker::BuildCombinedCss's
// sheet and `combined_css_missing` its external_css_missing.
FontPreloadPage FontPreloadPageFor(const HtmlScanResult& scan,
                                   std::string_view page_url,
                                   std::string_view page_host,
                                   std::string_view page_scheme,
                                   std::string_view combined_css,
                                   bool combined_css_missing);

FontPreloadSelection SelectFontPreloadCandidates(
    const std::vector<FontPreloadCandidate>& ranked,
    const FontPreloadPage& page);

// One unicode-range interval, inclusive.
struct UnicodeRangeInterval {
  uint32_t lo = 0;
  uint32_t hi = 0;
};
// "U+0-FF, U+131, U+4??" as intervals; "" is every code point. Nullopt when
// it does not parse.
std::optional<std::vector<UnicodeRangeInterval>> ParseUnicodeRange(
    std::string_view range);

// Whether every policy in `csps` (each a CSP header value or <meta> content,
// itself possibly a comma-separated list) certainly allows a font fetch from
// the page's own origin `origin` ("scheme://host[:port]"): font-src, else
// default-src; a policy without either allows it. 'self', '*', a matching
// scheme-source and a matching host-source without a path allow it; a list
// whose only possible match is a source this does not read with certainty
// (a host-source with a path) counts as blocking, as do a `sandbox`
// directive without allow-same-origin and, for a policy that has such a list,
// an origin that does not parse.
bool FontPreloadAllowedByCsps(const std::vector<std::string>& csps,
                              std::string_view origin);

// The same for a <script src> without a nonce on the page's own origin:
// script-src-elem, else script-src, else default-src. 'strict-dynamic' and a
// `sandbox` directive without allow-scripts count as blocking.
bool SameOriginScriptAllowedByCsps(const std::vector<std::string>& csps,
                                   std::string_view origin);

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_WORKER_FONT_PRELOAD_H_
