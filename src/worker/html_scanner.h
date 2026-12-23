// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - HTML Scanner for Worker
//
// Read-only HTML element collector. Scans HTML to collect elements,
// stylesheet links, and inline CSS without modifying the HTML.
// This is used for Critical CSS extraction.

#ifndef PAGESPEED_SRC_WORKER_HTML_SCANNER_H_
#define PAGESPEED_SRC_WORKER_HTML_SCANNER_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lib/base/string_util.h"
#include "lib/base/url_util.h"

namespace net_instaweb {
class HtmlElement;
}  // namespace net_instaweb

namespace pagespeed {

// Information about a collected HTML element
struct CollectedElement {
  std::string tag_name;
  std::string id;
  std::vector<std::string> classes;
  int depth = 0;
  int element_index = 0;
  // The markup declares the element invisible (IsInvisibleElement below: the
  // `hidden` attribute, an inline display:none / visibility:hidden, 0/1 px
  // dimensions). Evidence-based; absent evidence means visible.
  bool hidden = false;
  // A replaced element that may be wider than a phone's viewport until author
  // CSS shrinks it (MayExceedPhoneViewport below). The extractor keeps such an
  // element's rules for the mobile and tablet blocks wherever it sits, because
  // without them it can widen the whole document.
  bool may_exceed_viewport = false;
};

// Information about an external stylesheet link
struct StylesheetLink {
  // The href as the browser reads it (StylesheetHrefOf).
  std::string href;
  // The href is not empty, but which URL the browser fetches is not known
  // (StylesheetHrefOf): the sheet is not read and counts as missing.
  bool href_unknown = false;
  std::string media;  // media attribute if present
  // True when the browser may reach first paint without waiting for this
  // sheet: it is applied by script (an author preload with an onload handler,
  // or `media=print` with an onload handler) or it stands inside <body>, after
  // content. Inlined critical CSS may then be the only styling of the fold.
  bool may_not_block_paint = false;
  // `media=print` with an onload handler that sets the media: the print-media
  // trick a page uses to load a screen sheet without blocking render (the
  // handler sets the media to `all` once the sheet loads), so its rules are
  // screen rules. A different handler does not make it a screen sheet.
  bool print_media_swapped_on_load = false;
};

// The media a <link>'s rules apply under, as the combined stylesheet the
// critical block is derived from scopes them (CombinedSheetMediaScope in
// lib/css/css_import_flattener.h): the media attribute, or none for the
// print-media trick, whose handler applies the sheet to every medium.
inline std::string_view CombinedSheetMediaOf(const StylesheetLink& link) {
  return link.print_media_swapped_on_load ? std::string_view() : link.media;
}

// A stylesheet source as the browser's cascade-layer order sees it, in
// document order. The sources are exactly the elements the combined-CSS
// assembly reads (one rule, one implementation in html_scanner.cc):
// each <style> collected into `inline_css`, and each <link> collected into
// `stylesheets`, at the position the browser applies it (a loadCSS preload at
// the preload's own position). So sources inside <noscript>, <template>,
// <noembed> or <noframes>, a <link> in <svg>/<math>, a <style> in <math>, a
// non-CSS `type` (text/tailwindcss, text/x-less) and a preload without an
// onload handler are not sources. Beyond that list, a link that a browser
// running scripts still applies but the gather does not read is recorded with
// no gathered sheet (stylesheet_index -1), so it leaves the order unproven: a
// loadCSS preload without a <noscript> twin, or a rel token list that names
// `stylesheet` in a spelling the gather does not match. The worker's own
// markup is read the way the serve path reads it (its previous critical
// <style> and its <noscript> copy of a deferred link are skipped, a deferred
// primary is its original sheet). Also recorded, in place: a <script> that
// may insert a stylesheet where it stands (may_insert_stylesheet). Feeds
// ComputeCascadeLayerOrder (cascade_layer_order.h) through
// Worker::BuildCombinedCss.
struct StylesheetSource {
  bool is_link = false;
  // For a link: its index in HtmlScanResult::stylesheets, the list the
  // combined-CSS gather reads; -1 when the gather does not read it.
  int stylesheet_index = -1;
  // For a link: a rel list with `alternate`, or a `disabled` attribute. Not a
  // plain active stylesheet, so what it contributes to the layer order is not
  // known.
  bool not_plain_stylesheet = false;
  // Has a `title`: part of a sheet set, of which a browser applies only the
  // preferred one.
  bool titled = false;
  // Not a stylesheet: a <script> that may insert one here (a parser-blocking
  // external classic script, or an inline script that writes, builds or
  // adopts a sheet or carries `@layer`). Every other field is unset.
  bool may_insert_stylesheet = false;
  std::string href;
  // The media attribute (for a deferred primary, the recorded author media).
  std::string media;
  // For a <style>: its body.
  std::string css;
  // The body went over the scanner's inline-CSS cap and is incomplete.
  bool truncated = false;
};

// True when a stylesheet's media attribute is exactly "print"
// (case-insensitive, whole-value).  Such a sheet is never render-blocking
// for screen, so it must not be preload-hinted.
inline bool StylesheetMediaIsPrint(std::string_view media) {
  return net_instaweb::StringCaseEqual(media, "print");
}

// Candidate Largest Contentful Paint image detected by heuristic: the first
// eligible <img> in a hero container, else the first eligible body <img>.
// Eligible means a non-data: src, not IsUnlikelyLcpImage, and not inside
// <noscript>, <template>, <noembed> or <noframes>, which a browser running
// scripts never creates (the same `inert` rule as `elements`).
// That scope is the lexer's markup parse of <noscript> (kSometimesLiteralTags
// in lib/html/html_lexer.cc), not the browser's RAWTEXT rule, which ends the
// element at the first `</noscript>` byte sequence; the two diverge on a
// nested <noscript>, a `</noscript>` inside a comment or script string within
// the noscript, and a <noscript> inside <svg>. Where they differ the scanner's
// scope is the longer one, so an image the browser does create is skipped
// and a later real image is the candidate, which is the less harmful side.
//
// One shape yields no candidate at all (`script_loaded_hero`):
// the first hero container holds a lazy-load placeholder, an <img> without a
// usable src that a loader fills in (`<img data-src=hero.jpg class=lazy>`),
// followed by its <noscript> copy, and no eligible image of its own. Nothing in
// the markup says which bytes the loader fetches, so there is nothing right to
// hint, and hinting the next image instead (probably below the fold) is worse
// than no hint. Such a placeholder outside a hero container, or without the
// <noscript> copy, changes nothing: the next eligible image is the candidate.
//
// What counts as the placeholder:
//   1. no usable src (absent, empty, or `data:`) plus a lazy data attribute
//      (HasLazySourceAttribute) or a lazy-loader class;
//   2. a lazy data attribute plus a src whose file name is a common stand-in
//      (IsLazyStandInSrc: blank, placeholder, pixel, spacer, 1x1, transparent,
//      loading, lazy), such as `<img src=/blank.gif data-src=/hero.jpg>`;
//   3. inside a hero container only: a lazy data attribute plus any other src,
//      once its <noscript> copy turns out to carry a DIFFERENT src. The copy is
//      the author saying what the real image is, so the <img> is a stand-in
//      (a low-quality preview, say) whatever its own src. The copy comes after
//      the <img>, so until it is seen such an <img> is the candidate as before,
//      and it stays the candidate when no copy follows, or the copy has the
//      same src. "Same" is the resolved reference (host, path and query;
//      scheme and fragment dropped), so `http://example.com/hero.jpg` is
//      `/hero.jpg` while `/hero.jpg?v=2` is not known to be. A lazy-loader
//      class alone does not make a real src a stand-in (`<img src=/hero.jpg
//      class=lazy>` is the hero, and so is `<img src=/blank.gif class=lazy>`
//      whatever its copy says).
// In every leg the copy has to be a plausible one: a <noscript> image the
// markup declares invisible (IsUnlikelyLcpImage: 0/1 px, hidden) is a tracking
// pixel's no-JS fallback, not the author's copy of the hero, and confirms
// nothing. Legs 1 and 2 are IsLazyLoadPlaceholder in html_scanner.cc; the
// transform filter's own "no usable source" test shares leg 2 (never promoted
// by the fetchpriority fallback). The transform filter does not read srcset
// for leg 1 the way the scanner does: `<img src="data:..." srcset=/hero.jpg
// data-src=/x>` is a placeholder for the scanner (no usable src) and a
// loading image for the filter (it has a srcset).
//
// Inside the placeholder's hero container, an eligible image whose declared
// size is small (IsSmallDeclaredImage: width x height under
// kSmallImageAreaPx2, a 48x48 icon in the call-to-action) neither cancels the
// pattern nor becomes the candidate: with the <noscript> copy seen, the page
// gets no candidate. Without the copy the pattern is not confirmed, and the
// icon is what today's first-eligible-image rule picks, exactly as before; a
// page without a placeholder is not touched by this at all. An image without
// a declared size, or at or above the threshold, cancels the pattern as
// before (unknown is not small). The tolerance applies while a placeholder is
// pending: an icon that PRECEDES the placeholder in the container is the
// first eligible image and the candidate, as before.
struct LcpCandidate {
  std::string src;
  std::string srcset;  // if present
  std::string sizes;   // sizes attribute if present
  int element_index = -1;
  // True when the <img> is a direct child of <picture>.  A <source> sibling
  // may win source selection, so preloading the img's src risks a double
  // download — preload emitters must skip such candidates.  fetchpriority on
  // the <img> element itself stays correct whichever source wins.
  bool in_picture = false;
  // True when the page's hero is loaded by script (see above). src is empty
  // then, and the no-candidate fallbacks must stay quiet too: no preload, no
  // Early Hint, and no fetchpriority="high" on a later image.
  bool script_loaded_hero = false;
};

// True for elements whose markup declares them invisible: tiny explicit
// dimensions (0/1 px — tracking beacons and 0x0 tracking iframes), the
// hidden attribute, or an inline style that removes the element from
// rendering (display:none / visibility:hidden).  Evidence-based (attributes
// only), deliberately no URL patterns; absent evidence means visible, so an
// element with no size info and no hiding markers is NOT invisible.
bool IsInvisibleElement(const net_instaweb::HtmlElement& element);

// Whether browsers ignore this HTML <base> when they compute the document base
// URL: one inside a <template> (a declarative shadow root included) is not
// part of the document, one inside a <noscript>, <noembed> or <noframes>
// is text to a browser that runs scripts, and one inside a <plaintext> is text
// to every browser. A <base> in SVG or MathML content has no keyword and is
// not the HTML <base> element at all. This walks the ancestors only: browsers
// read everything after a <plaintext> start tag as text, but the parser lets
// an end tag close a <plaintext>, so a <base> after a closed one is not
// caught here. HtmlScanner tracks that case itself.
bool BrowsersIgnoreBase(const net_instaweb::HtmlElement& base);

// The narrowest phone viewport, in CSS px. A width the markup states up to
// this fits every phone.
inline constexpr int kNarrowestPhoneViewportPx = 320;

// True for a rendered replaced element whose width, before author CSS
// applies, may exceed kNarrowestPhoneViewportPx: an <img>, <iframe>,
// <canvas>, <video>, <embed>, <object>, an <audio controls>, or an outermost
// inline <svg>, whose markup states no width that is known to fit. A missing
// width falls back to the element's own size (an image's pixels, a video's
// frames) or the UA's 300 x 150, and a stated `width="560"` (the YouTube
// embed snippet) is wider than a phone. A width fits when it is at most 320
// px (px, unitless, em/rem at 16 px) or relative (%, vw and its variants); an
// inline `max-width` that fits also counts. An empty or unreadable width
// does not. The inline style is read before the attribute, as the cascade
// does. Elements inside <noscript>, <template>, <noembed>, <noframes>, an
// <svg> or <math> are not rendered as such and never count.
bool MayExceedPhoneViewport(const net_instaweb::HtmlElement& element);

// True for images that cannot plausibly be the LCP element.  Today this is
// exactly the invisibility evidence above: a false "unlikely" merely skips
// an optimization hint, while promoting a beacon wastes the browser's
// high-priority fetch slot.
bool IsUnlikelyLcpImage(const net_instaweb::HtmlElement& element);

// True for a script type a browser runs as classic JavaScript: empty, or one of
// the JavaScript MIME types (parameters ignored).
bool IsJavaScriptMimeType(std::string_view type);

// True when the element carries a `data-*` attribute naming the source a lazy
// loader will fill in: any `data-*src*` (data-src, data-srcset, data-lazy-src,
// data-bg-src, ...), data-original or data-lazy. Attribute names only; the
// value is not read.
bool HasLazySourceAttribute(const net_instaweb::HtmlElement& element);

// True when `src` names a common stand-in image: its file name,
// without directory, query, fragment and extension, lower-cased and split on
// `-`, `_` and `.`, consists only of the tokens blank, placeholder, pixel,
// spacer, 1x1, transparent, loading, lazy (a trailing number allowed:
// `spacer2`), or a number or `<n>x<m>` size (`/blank.gif`,
// `/img/placeholder-300x200.png`, `/lazy_pixel.svg`). A name that only
// contains such a word (`/lazy-river.jpg`) does not match. The caller pairs
// this with HasLazySourceAttribute: a stand-in without a lazy data attribute
// is just an image named blank.
bool IsLazyStandInSrc(std::string_view src);

// An eligible image whose declared size is below this many CSS px^2 is small
// in the sense of IsSmallDeclaredImage: a 48x48 or 64x64 icon, a 96x96 badge,
// never a picture meant to be looked at, which is rarely under 100 px on both
// axes. At the narrowest phone viewport (kNarrowestPhoneViewportPx) such an
// image fills under a tenth of a 320x320 square, far from the largest paint.
// Strict: 100x100 (an avatar, a product thumbnail) is not small.
inline constexpr int kSmallImageAreaPx2 = 10000;

// True when the markup declares both a width and a height in px (inline
// `width:`/`height:` declarations first, as the cascade does, else the
// attributes; a plain integer, with or without `px`) and their product is
// under kSmallImageAreaPx2. A missing, relative or unreadable dimension means
// the size is unknown, and unknown is not small.
bool IsSmallDeclaredImage(const net_instaweb::HtmlElement& element);

// A third-party origin worth a preconnect hint.
struct PreconnectOrigin {
  std::string origin;
  // True when the resource that motivated this origin is fetched in CORS mode
  // (crossorigin attribute, ES module script, or a font preload).  Browsers
  // key connection reuse on the request mode, so a preconnect must warm the
  // SAME pool the resource will use: crossorigin for CORS-mode fetches, bare
  // for plain stylesheets/scripts/images.
  bool crossorigin = false;
};

// A bounded set of Unicode code points: every Basic Multilingual Plane code
// point in a bit set (allocated on first use), and up to kMaxAstral above it.
// Past that, or when a caller cannot read some text exactly, the set is
// `uncertain`: it may hold more than it says, so a "does the page use any
// of these?" question answers yes.
class CodePointSet {
 public:
  static constexpr size_t kMaxAstral = 256;

  void Add(uint32_t code_point);
  void MarkUncertain() { uncertain_ = true; }
  [[nodiscard]] bool uncertain() const { return uncertain_; }
  [[nodiscard]] bool empty() const { return count_ == 0; }
  [[nodiscard]] size_t size() const { return count_; }
  [[nodiscard]] bool Contains(uint32_t code_point) const;
  // Whether the set may hold a code point in [lo, hi]: true when it holds
  // one, and always when it is uncertain.
  [[nodiscard]] bool MayIntersect(uint32_t lo, uint32_t hi) const;

 private:
  std::vector<uint64_t> bmp_;  // 1024 words once anything below U+10000 is in
  std::vector<uint32_t> astral_;
  size_t count_ = 0;
  bool uncertain_ = false;
};

// Adds the code points of a text node's raw (escaped) contents to `set`, as
// browsers read them: character references decoded (the same tables as
// PercentEncodedUrlAttribute; a named one neither table knows makes the set
// uncertain), the bytes read as UTF-8 (bytes that are not makes it
// uncertain), ASCII whitespace and controls left out.
void AddTextCodePoints(std::string_view escaped, CodePointSet* set);

// Result of scanning HTML
struct HtmlScanResult {
  bool success = false;
  std::string error_message;

  // Collected elements in document order: the elements a browser running
  // scripts renders. Not a <noscript>, <template>, <noembed> or <noframes>
  // element, nor anything inside one (see inert_elements).
  // Those still advance element_index, which keeps every index what it was
  // before they were left out. The cost: CriticalCssExtractor's "first N
  // elements in <body>" estimate counts them, so a large <noscript> early in
  // the body pushes real elements out of that estimate (the measured fold is
  // unaffected).
  std::vector<CollectedElement> elements;

  // The elements left out of `elements` for the rule above, each with the
  // position in `elements` it would have had. Kept only so that
  // TemplateDetector::HashStructure hashes the same tag tree it hashed when
  // they were collected: a changed template hash would send every template
  // with a <noscript> back to analysis at once.
  struct InertElement {
    size_t position = 0;
    int depth = 0;
    std::string tag_name;
  };
  std::vector<InertElement> inert_elements;

  // External stylesheet links (<link rel="stylesheet">), in document order.
  // Only sheets that apply to a client running scripts: a link inside
  // <noscript>, <template>, <noembed>, <noframes>, <svg> or <math> is not
  // collected, with one exception: the loadCSS pattern, where a
  // `<link rel=preload as=style onload=...>` outside those subtrees applies a
  // sheet by script and a <noscript> link declares the same sheet (matched by
  // resolved URL). That sheet is collected once, at the preload's position,
  // unless a link that applies already declares it.
  std::vector<StylesheetLink> stylesheets;

  // Combined inline CSS from the <style> tags that apply to a client running
  // scripts: not those inside <noscript>, <template>, <noembed>, <noframes> or
  // <math>. A <style> inside inline <svg> applies to the whole document and is
  // collected.
  std::string inline_css;

  // Every stylesheet source, in document order (see StylesheetSource).
  std::vector<StylesheetSource> stylesheet_sources;

  // LCP image candidate (empty src = no candidate found). Its element_index
  // is comparable with those in `elements`: an <img> inside <noscript> and
  // the like is never the candidate but advances the index like any other
  // inert element.
  LcpCandidate lcp_candidate;

  // Third-party origins found in the HTML (for preconnect hints).
  // Deduplicated, capped at 4, prioritized by resource type.  Each entry
  // records whether the motivating (first-seen) resource fetches in CORS
  // mode, so preconnect emitters warm the matching connection pool.
  std::vector<PreconnectOrigin> third_party_origins;

  // Raw URLs (href/src, unresolved) of subresources referenced with an
  // integrity attribute (SRI).  Optimized variants served at the same
  // URL would fail the browser's hash check, so these URLs must be
  // excluded from text-variant optimization.  Collected from <script src>
  // and any <link href> (stylesheet, preload, modulepreload).
  std::vector<std::string> integrity_pinned_urls;
  // An import map was not read, so files it names with a hash are not known.
  bool import_map_too_long{false};

  // Raw src attributes (unresolved) of <script src> elements, in document
  // order.  Feeds the analysis resource map (analysis_resource_map.cc).
  std::vector<std::string> script_srcs;

  // True when an author <noscript> holds something a render with script
  // execution disabled shows and a browser running scripts does not:
  // a <style>, a <meta http-equiv=refresh> (the JS-off render
  // navigates away), a stylesheet <link> whose sheet does not apply anyway
  // (declared by a link that applies, or the loadCSS twin of a script-loaded
  // preload), a visible element, or text. Not an element the markup declares
  // invisible (a 1x1 tracking pixel, the GTM snippet's hidden iframe; see
  // IsInvisibleElement), nor script, another meta or a non-stylesheet link. Not the
  // worker's own fallback copy, and not a <noscript> in <svg>, <math>,
  // <template>, <noembed> or <noframes>. Salts the validation binding
  // (ValidationBindingFor), so such a page is validated again once.
  bool noscript_affects_render = false;

  // The code points of the text a browser running scripts renders in the
  // page: every text node outside <head>, <script>, <style>, <noscript>,
  // <template>, <noembed> and <noframes>, references decoded
  // (AddTextCodePoints). Bounded; uncertain past its bounds, past
  // kMaxBodyTextBytes of text, and when the parse passed through.
  static constexpr size_t kMaxBodyTextBytes = size_t{4} * 1024 * 1024;
  CodePointSet body_code_points;
  // Whether this scan collected body_code_points, font_preload_hrefs and
  // font_preload_count (HtmlScanner::set_collect_font_preload_inputs).
  // Without them there is nothing to check a font preload against.
  bool font_preload_inputs_collected = false;

  // The author's font preloads: the href (as the browser reads it,
  // PercentEncodedUrlAttribute, unresolved) of each <link> whose rel tokens
  // include "preload" (ASCII case-insensitive) with as="font", outside
  // <noscript>, <template>, <noembed>, <noframes>, <svg> and <math>, and not
  // one the worker injected (data-pagespeed-hint). In document order, at most
  // kMaxFontPreloadHrefs; font_preload_count counts them all.
  static constexpr size_t kMaxFontPreloadHrefs = 16;
  std::vector<std::string> font_preload_hrefs;
  size_t font_preload_count = 0;

  // The character encoding the page itself names: its UTF-8 byte order mark,
  // and the canonical name in its first <meta charset> or <meta http-equiv=
  // content-type> ("" without one).  The Content-Type header stands between
  // the two and is not known here.
  bool utf8_byte_order_mark = false;
  std::string meta_charset;

  // True when the document carries an author <base href> — the analysis
  // pipeline must not inject a second base element.
  bool has_base_href = false;

  // The author <base href> value (raw attribute, possibly relative).  Per the
  // HTML spec only the FIRST base-with-href sets the document base URL, so
  // later ones are ignored.  A <base> browsers ignore (inside a <template>,
  // <noscript>, <noembed>, <noframes> or <plaintext>) counts for neither
  // field, nor does one base_order_unknown names.  A valueless href
  // (`<base href>`) is "", as `<base href="">` is: browsers resolve both to
  // the page URL.  Empty when has_base_href is false.
  std::string base_href;

  // True when the parser passed the rest of the document through as text
  // (past its size or nesting limit, or where browsers end a <noscript>,
  // <noembed> or <noframes> at an end tag the parser reads as something
  // else), or stopped at a token over its size limit. Nothing past that
  // point was scanned, so a text sweep of the
  // document adds the href/src of every <link> and <script> tag with an
  // integrity attribute it finds to integrity_pinned_urls.
  bool passed_through = false;

  // True when a table, select or frameset start tag leaves it not known
  // which <base> browsers use (net_instaweb::BaseOrderTracker): a <base href>
  // after an HTML <table> or <select> start tag outside a <template>, or
  // after a <frameset>, with no <base href> adopted before all of them; a
  // <frameset> after the adopted <base href> (here or in the text a
  // passed-through parse did not scan), which may drop it; or a <base href>
  // the parser reads as SVG or MathML after a table, select or frameset.
  // Such a <base> is not adopted (has_base_href stays as it was); its href
  // joins candidate_base_hrefs. Also the page's <base href> when the parser
  // cannot decode its value: its PercentEncodedUrlAttribute form joins
  // candidate_base_hrefs, and no later <base> is adopted.
  bool base_order_unknown = false;

  // True when a <base href> inside a <noscript> (and not inside a
  // <template>, <noembed> or <noframes>) came before any adopted <base
  // href>: a browser that runs no scripts reads it as an element and uses
  // it, one that runs scripts does not. It is not adopted (a later <base
  // href> still is); its href joins candidate_base_hrefs.
  bool noscript_base = false;

  // When the document base is not known (base_known() is false), the href of
  // each <base> that may set it: each one base_order_unknown or
  // noscript_base names, and, when passed_through, each <base> tag the sweep
  // finds. Empty otherwise. See PossibleDocumentBases.
  std::vector<std::string> candidate_base_hrefs;

  // How far the sweep's attribute reads advanced their cursor, summed over
  // the tags it read (0 when no sweep ran). This is what the sweep's budget
  // charges, not all of its work: the search for each '<' and the tag name
  // reads are not counted. The sweep stops once it passes a budget linear
  // in the input.
  size_t swept_bytes = 0;

  // Whether the document base is the one DocumentBaseOf computes, in a
  // browser that runs scripts. False when the parse passed through without
  // adopting a <base href> first, and when base_order_unknown.
  [[nodiscard]] bool base_known_with_scripts() const {
    return !base_order_unknown && (has_base_href || !passed_through);
  }

  // Whether the document base is the one DocumentBaseOf computes in every
  // browser: base_known_with_scripts(), and no noscript_base.
  [[nodiscard]] bool base_known() const {
    return base_known_with_scripts() && !noscript_base;
  }
};

// What a reference in a scanned document resolves against:
// the document's base URL is the page URL, or the first <base href>
// resolved against it when the scan saw one. The one rule for every consumer
// of a scan: the scanner's sheet and image identities, the combined-stylesheet
// gather and the CSS inliner (both sides of the critical-CSS validation), the
// stylesheet hints and the SRI pins all resolve through DocumentBaseOf and
// ResolveAgainstBase, so they name the same sheet. Where the base is not
// known (HtmlScanResult::base_known), the gather, the inliner and the hints
// use only references every possible base resolves alike
// (ResolveUnderEveryBase), and the SRI pins cover every possible base.
struct DocumentBase {
  // The base URL (ResolveUrl's forms): absolute, protocol-relative, or a
  // path when the page URL is one and a <base href> names no host (a
  // root-relative <base href="/sub/">).
  std::string url;
  // The scheme of `url`, else of the page URL; empty when neither has one.
  std::string scheme;
  // The host a hostless reference fetches from, as the browser resolves it:
  // the base URL's own, else the page URL's (a root-relative <base href> has
  // none of its own). Lowercased. Empty only when neither has one.
  std::string host;
  // True when `host` is not the page's own (a cross-host or protocol-relative
  // <base href>); an explicit default port (":443" on https, ":80" on http)
  // does not make a host foreign. False when the page's own host is unknown.
  bool cross_host = false;
  // `url` under `scheme`, parsed once (DocumentBaseOf sets it), so that
  // resolving a reference costs the same however long the base is.
  UrlResolver resolver;
  // True when the <base href> this base is read from has a host written
  // longer than the URL parser reads (ResolveUrl's host_too_long): it is not
  // adopted here, but a browser may adopt it, so the scan fails on it.
  bool href_host_too_long = false;
};
// `page_host` and `page_scheme` are what the caller knows about the page when
// `page_url` carries no host or scheme of its own: the worker's notification
// URL is the cache-normalized path, so its host is the Host header nginx put
// in notification.hostname and its scheme notification.scheme.
DocumentBase DocumentBaseOf(std::string_view page_url,
                            const HtmlScanResult& scan,
                            std::string_view page_host = {},
                            std::string_view page_scheme = {});

// The most integrity pin keys one page may register: the pinned URLs times
// the bases each may resolve against (PossibleDocumentBases) times
// kIntegrityPinFormsPerBase. A scan that would need more fails instead (HtmlScanResult::success is false), as does
// one whose sweep finds more than kMaxCandidateBaseHrefs <base> hrefs or
// spends its work budget; the page is then not optimized.
inline constexpr size_t kMaxIntegrityPinsPerPage = 1000;
// The most keys ResolvedIntegrityPinnedUrls makes for one reference under one
// base: the resolved URL, and with the query as written on it and on its
// decoded path.
inline constexpr size_t kIntegrityPinFormsPerBase = 3;
inline constexpr size_t kMaxCandidateBaseHrefs = 16;

// Every base the document's references may resolve against: DocumentBaseOf
// first, then, when the base is not known (HtmlScanResult::base_known), the
// page URL itself when the scan adopted a <base href> (browsers may drop it)
// and one for each of scan.candidate_base_hrefs. For callers that must cover
// every resolution, such as the SRI pins (pinning more URLs than needed is
// safe).
std::vector<DocumentBase> PossibleDocumentBases(
    std::string_view page_url, const HtmlScanResult& scan,
    std::string_view page_host = {}, std::string_view page_scheme = {});

// How many bases PossibleDocumentBases returns for `scan`.
size_t PossibleDocumentBaseCount(const HtmlScanResult& scan);

// The integrity-pinned references of a scan, resolved (ResolveAgainstBase):
// in document order, each of scan.integrity_pinned_urls under every one of
// PossibleDocumentBases before the next reference (a URL two bases resolve
// alike once), at most kMaxIntegrityPinsPerPage in all. So past the cap a
// whole trailing reference is left out, never one base of an earlier one.
// Also for a scan that failed: what it collected before it stopped is still
// pinned.
std::vector<std::string> ResolvedIntegrityPinnedUrls(
    std::string_view page_url, const HtmlScanResult& scan,
    std::string_view page_host = {}, std::string_view page_scheme = {});

// `href` resolved against the document base, for fetching, as browsers
// resolve it (ResolveUrl on base.url, the WHATWG URL Standard): surrounding
// C0 controls and spaces and every tab, LF and CR removed, '\' read as '/'
// in an http(s) URL, dot segments removed, the host lowercased and bytes a
// URL may not hold percent-encoded. A reference with a scheme (an absolute
// URL, a data: or javascript: href) is that URL; a "://" later in a relative
// reference does not make it absolute. An empty, query-only or
// fragment-only reference resolves against base.url (its file name
// included). A protocol-relative reference gets the document's scheme (with
// or without a <base>: "//cdn.example.com/c.css" is the CDN's "/c.css"), and
// under a cross-host base a hostless result gets the base's scheme and
// host, so the fetch goes to the <base> host as the browser's does. Any
// other result on the page's own host stays hostless (the page's own
// root-relative path) when the page URL is, and the caller fetches it from
// the page's own host as it always has. Empty when the result is no valid
// URL ("https://exa mple.com/"): the browser fetches nothing.
std::string ResolveAgainstBase(const DocumentBase& base, std::string_view href);

// `href` resolved (ResolveAgainstBase) when every one of `bases` (from
// PossibleDocumentBases) resolves it to the same URL; nullopt when they
// differ: the base is not known and the reference depends on it, so which
// resource the browser fetches is not known either. With one base, always
// the resolved URL. A reference with a scheme never depends on the base; a
// protocol-relative one does when the bases differ in scheme, a root-relative
// one when they differ in host, and a relative one when they differ in
// directory. Nullopt also for a reference that is no URL (ResolveAgainstBase
// is empty): the browser fetches nothing for it.
std::optional<std::string> ResolveUnderEveryBase(
    const std::vector<DocumentBase>& bases, std::string_view href);

// `css`, the text of the sheet at `sheet_url` (resolved against bases.front()),
// rewritten for the document (css::ResolveUrlsForDocument): each reference
// without a scheme is written in its resolved form, root-relative when it is
// on the document's host and absolute otherwise, so every page of a site
// reads one sheet as the same bytes whatever its directory. Absolute, data:
// and fragment-only references are left as written, and a root-relative one
// only when the sheet is on the document's host. Nullopt when that cannot be
// done for certain: a reference cannot be written (ResolveUrlsForDocument's
// `unrebasable`), or the base is not known (more than one of `bases`, from
// PossibleDocumentBases) and the rewritten sheet differs under one of them.
std::optional<std::string> RebaseSheetForDocument(
    const std::vector<DocumentBase>& bases, std::string_view css,
    std::string_view sheet_url);

// The URL a browser reads from a URL attribute's raw (escaped) value:
// character references decoded as browsers decode them in an attribute
// (named ones through the parser's tables, a named one without its ';'
// followed by '=' kept as written; numeric 0x80-0x9F as Windows-1252, NUL,
// surrogates and values past U+10FFFF as U+FFFD) and written as UTF-8, the
// page's own bytes kept (read as UTF-8), and every byte above 0x7F
// percent-encoded, as the URL parser encodes a UTF-8 page's URLs
// ("/блог/" is "/%D0%B1%D0%BB%D0%BE%D0%B3/", "/m&uuml;.js" is
// "/m%C3%BC.js"). `exact`, when given, is set false when the value holds a
// terminated named reference neither table knows ("&NotEqualTilde;"),
// which browsers may decode: the result may then not be the URL they fetch.
std::string PercentEncodedUrlAttribute(std::string_view escaped,
                                       bool* exact = nullptr);

// The href of a stylesheet <link> as the browser reads it
// (PercentEncodedUrlAttribute of the raw value, which is the parser's
// decoding wherever the two agree: "/css/größe.css" is
// "/css/gr%C3%B6%C3%9Fe.css"). Empty for a missing, valueless or empty href.
// `unknown` is set when that may not be the URL the browser fetches.
std::string StylesheetHrefOf(const net_instaweb::HtmlElement& element,
                             bool* unknown);

// The names of the named references above U+00FF that
// PercentEncodedUrlAttribute decodes, in its table's (byte-wise) order.
std::vector<std::string_view> MultiByteReferenceNames();

// True when `href` names the document it stands in, not another resource: it
// is empty once read as the URL parser reads it, or it is query- or
// fragment-only (UrlReferenceIsDocumentOnly). A stylesheet link with such an href is never
// read as CSS: browsers fetch no sheet for an empty href, and for the others
// the response is the page's HTML.
bool IsDocumentOnlyReference(std::string_view href);

// HTML Scanner that collects element information without modification.
//
// This scanner uses HtmlParse with a custom filter to collect elements
// as they are encountered. Unlike HtmlRewriter, it does NOT use
// HtmlWriterFilter and does NOT produce modified HTML output.
//
// Usage:
//   HtmlScanner scanner;
//   HtmlScanResult result = scanner.Scan("http://example.com/", html);
//   if (result.success) {
//     // Use result.elements, result.stylesheets, result.inline_css
//   }
class HtmlScanner {
 public:
  HtmlScanner();
  ~HtmlScanner() = default;

  // Scan HTML content and collect element information.
  // url: The URL of the page (used for base URL resolution)
  // html: The HTML content to scan
  // page_scheme, page_host: the page's scheme and host when `url` has none
  //   (the worker's page URL is the request path). References then resolve
  //   under that scheme, and a reference to the page's own origin is not a
  //   third-party origin. Without a scheme a reference whose resource
  //   depends on it ("https:x") names none.
  // Returns the scan result with collected elements and CSS
  HtmlScanResult Scan(std::string_view url, std::string_view html,
                      std::string_view page_scheme = {},
                      std::string_view page_host = {});

  // Whether Scan collects the inputs of the font preload checks
  // (HtmlScanResult::body_code_points, font_preload_hrefs and
  // font_preload_count). Off by default: only the worker's serve-path scan
  // sets it, and only with enable_font_preload on.
  void set_collect_font_preload_inputs(bool collect) {
    collect_font_preload_inputs_ = collect;
  }

 private:
  bool collect_font_preload_inputs_ = false;
};

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_WORKER_HTML_SCANNER_H_
