// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// PageSpeed 2.0 - Font preload candidates, measured in the analysis render
//
// A JavaScript function expression the page-analysis collector calls once per
// viewport. It names the web fonts that visible text above the fold is set in,
// ranked by how much of the viewport that text covers, so the worker can
// preload them (enable_font_preload).
//
// The analysis render fails every font request, so no face ever loads. What
// Chrome still exposes, and what this relies on, is that `document.fonts`
// lists the CSS-connected faces and marks each face the layout asked for as
// "error" (or "loaded", had it been served), and leaves the rest "unloaded".
// tools/font-preload-walk/walk.test.mjs checks that in real Chrome.
//
// The walk:
//   1. Faces: document.fonts entries with status "error" or "loaded".
//   2. Text: every non-blank text node under <body> whose Range has a
//      non-empty rect intersecting the viewport and whose parent element is
//      visibility:visible. Each run matches the faces of its primary family
//      (the first computed font-family entry) with the computed style keyword
//      and the weight CSS font matching selects for the computed weight (the
//      range containing it, else the nearest in the direction CSS Fonts
//      prescribes, so bold text set in a regular-only family counts against
//      the regular face, as Chrome uses it), whose unicode-range contains one
//      of the run's code points. A face used only below the fold is "error"
//      too; this test is what drops it.
//   3. Join: the last @font-face rule, in document order, with the face's
//      descriptors (family, weight, style, stretch, unicode-range, CSS defaults
//      filled in), read from the sheets the analysis inlined
//      (<style data-pagespeed-inlined>), recursing into @media, @supports and
//      @layer blocks whose condition holds. Sheets loaded any other way are
//      opaque to the analysis document and contribute nothing.
//   4. Source: the rule's first src entry must be a woff2 url() that is
//      absolute (http/https) or root-relative, so it names the same address
//      whichever base it is resolved against. (A sheet-relative source is
//      rebased for the document when the stylesheets are combined, so it
//      reaches here in one of those forms.) It is resolved against the
//      document base (the honoured <base href>), without its fragment.
//   5. Rank: by visible text area, then by the earliest top; one entry per
//      URL; at most kMaxFontCandidates.
//
// Returns {candidates: [{url, unicode_range}], text_nodes, truncated}. The page
// controls every byte of it: PageAnalyzer bounds it, the worker re-validates
// each candidate before it emits anything.

#ifndef PAGESPEED_SRC_BROWSER_FONT_CANDIDATE_WALK_H_
#define PAGESPEED_SRC_BROWSER_FONT_CANDIDATE_WALK_H_

#include <string_view>

namespace pagespeed {

// The function expression; the collector calls it as `(<script>)()`.
inline constexpr std::string_view kFontCandidateWalkScript = R"JS(function() {
  var MAX_TEXT_NODES = 5000;
  var MAX_CHARS_PER_NODE = 512;
  var MAX_FACES = 256;
  var MAX_RULES = 4096;
  var MAX_DEPTH = 8;
  var MAX_CANDIDATES = 4;
  var out = {candidates: [], text_nodes: 0, truncated: false};
  var vw = window.innerWidth, vh = window.innerHeight;

  function trimQuotes(s) {
    s = String(s || '').trim();
    if (s.length >= 2 && (s[0] === '"' || s[0] === "'") &&
        s[s.length - 1] === s[0]) {
      s = s.slice(1, -1);
    }
    return s;
  }
  function familyKey(s) { return trimQuotes(s).toLowerCase(); }
  function primaryFamily(list) {
    list = String(list || '');
    var quote = '';
    for (var i = 0; i < list.length; i++) {
      var c = list[i];
      if (quote) {
        if (c === quote) quote = '';
      } else if (c === '"' || c === "'") {
        quote = c;
      } else if (c === ',') {
        return familyKey(list.slice(0, i));
      }
    }
    return familyKey(list);
  }
  function weightValue(s) {
    s = String(s).trim().toLowerCase();
    if (s === '' || s === 'normal') return 400;
    if (s === 'bold') return 700;
    var n = parseFloat(s);
    return isNaN(n) ? null : n;
  }
  function weightRange(s) {
    var parts = String(s || '').trim().split(/\s+/);
    var lo = weightValue(parts[0]);
    var hi = parts.length > 1 ? weightValue(parts[1]) : lo;
    if (lo === null || hi === null || parts.length > 2) return null;
    return lo <= hi ? [lo, hi] : [hi, lo];
  }
  function styleKey(s) {
    s = String(s || '').trim().toLowerCase();
    if (s === '') return 'normal';
    if (s.indexOf('oblique') === 0) return 'oblique';
    return s;
  }
  function stretchKey(s) {
    s = String(s || '').trim().toLowerCase();
    return (s === '' || s === 'normal') ? '100%' : s;
  }
  function parseRanges(s) {
    s = String(s || '').trim();
    if (s === '') return [[0, 0x10FFFF]];
    var res = [];
    var parts = s.split(',');
    for (var i = 0; i < parts.length; i++) {
      var p = parts[i].trim().toUpperCase();
      if (p.indexOf('U+') !== 0) return null;
      p = p.slice(2);
      var lo, hi, dash = p.indexOf('-');
      if (dash >= 0) {
        lo = parseInt(p.slice(0, dash), 16);
        hi = parseInt(p.slice(dash + 1), 16);
      } else if (p.indexOf('?') >= 0) {
        lo = parseInt(p.replace(/\?/g, '0'), 16);
        hi = parseInt(p.replace(/\?/g, 'F'), 16);
      } else {
        lo = hi = parseInt(p, 16);
      }
      if (isNaN(lo) || isNaN(hi) || lo > hi) return null;
      res.push([lo, hi]);
    }
    res.sort(function(a, b) { return a[0] - b[0] || a[1] - b[1]; });
    return res;
  }
  function rangesKey(r) {
    var k = [];
    for (var i = 0; i < r.length; i++) {
      k.push(r[i][0].toString(16) + '-' + r[i][1].toString(16));
    }
    return k.join(',');
  }
  function descriptorKey(family, weight, style, stretch, ranges) {
    return [family, weight[0] + ' ' + weight[1], style, stretch,
            rangesKey(ranges)].join('|');
  }

  // 1. Faces the layout asked for.
  var faces = [];
  var byFamily = Object.create(null);
  try {
    document.fonts.forEach(function(f) {
      if (faces.length >= MAX_FACES) { out.truncated = true; return; }
      if (f.status !== 'error' && f.status !== 'loaded') return;
      var ranges = parseRanges(f.unicodeRange);
      var weight = weightRange(f.weight);
      if (!ranges || !weight) return;
      var face = {
        family: familyKey(f.family), weight: weight, style: styleKey(f.style),
        ranges: ranges, unicodeRange: String(f.unicodeRange || ''),
        area: 0, top: Infinity
      };
      face.key = descriptorKey(face.family, weight, face.style,
                               stretchKey(f.stretch), ranges);
      faces.push(face);
      (byFamily[face.family] = byFamily[face.family] || []).push(face);
    });
  } catch (e) {
    return out;
  }
  if (faces.length === 0) return out;

  // The weight range CSS font matching selects among `list`'s faces of
  // `style` for weight `w` (CSS Fonts 4, font-weight step).
  function chooseWeight(list, style, w) {
    var best = null, bestScore = null;
    for (var i = 0; i < list.length; i++) {
      var f = list[i];
      if (f.style !== style) continue;
      var lo = f.weight[0], hi = f.weight[1], score;
      if (w >= lo && w <= hi) {
        score = [0, 0];
      } else if (w >= 400 && w <= 500) {
        if (lo > w && lo <= 500) score = [1, lo - w];
        else if (hi < w) score = [2, w - hi];
        else score = [3, lo - w];
      } else if (w < 400) {
        score = hi < w ? [1, w - hi] : [2, lo - w];
      } else {
        score = lo > w ? [1, lo - w] : [2, w - hi];
      }
      if (bestScore === null || score[0] < bestScore[0] ||
          (score[0] === bestScore[0] && score[1] < bestScore[1])) {
        best = f.weight;
        bestScore = score;
      }
    }
    return best;
  }

  // 2. Visible text above the fold.
  var root = document.body;
  if (!root) return out;
  var walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT);
  var range = document.createRange();
  var node;
  while ((node = walker.nextNode())) {
    var text = node.data;
    if (!/\S/.test(text)) continue;
    if (out.text_nodes >= MAX_TEXT_NODES) { out.truncated = true; break; }
    out.text_nodes++;
    var el = node.parentElement;
    if (!el) continue;
    var candidates = null;
    var cs = window.getComputedStyle(el);
    if (cs.visibility !== 'visible') continue;
    candidates = byFamily[primaryFamily(cs.fontFamily)];
    if (!candidates) continue;
    range.selectNodeContents(node);
    var rects = range.getClientRects();
    var area = 0, top = Infinity;
    for (var r = 0; r < rects.length; r++) {
      var b = rects[r];
      if (!(b.width > 0 && b.height > 0)) continue;
      var ix = Math.min(b.right, vw) - Math.max(b.left, 0);
      var iy = Math.min(b.bottom, vh) - Math.max(b.top, 0);
      if (ix > 0 && iy > 0) {
        area += ix * iy;
        if (b.top < top) top = b.top;
      }
    }
    if (!(area > 0)) continue;
    var weight = weightValue(cs.fontWeight);
    var style = styleKey(cs.fontStyle);
    var cps = [];
    var limit = Math.min(text.length, MAX_CHARS_PER_NODE);
    for (var i = 0; i < limit; i++) {
      var cp = text.codePointAt(i);
      if (cp > 0xFFFF) i++;
      cps.push(cp);
    }
    var chosen = weight === null ? null : chooseWeight(candidates, style, weight);
    if (!chosen) continue;
    for (var f = 0; f < candidates.length; f++) {
      var face = candidates[f];
      if (face.style !== style || face.weight[0] !== chosen[0] ||
          face.weight[1] !== chosen[1]) {
        continue;
      }
      var hit = false;
      for (var c = 0; c < cps.length && !hit; c++) {
        for (var g = 0; g < face.ranges.length; g++) {
          if (cps[c] >= face.ranges[g][0] && cps[c] <= face.ranges[g][1]) {
            hit = true;
            break;
          }
        }
      }
      if (!hit) continue;
      face.area += area;
      if (top < face.top) face.top = top;
    }
  }

  // 3. Join each used face to its @font-face rule.
  var used = Object.create(null);
  var anyUsed = false;
  for (var u = 0; u < faces.length; u++) {
    if (faces[u].area > 0) {
      used[faces[u].key] = null;
      anyUsed = true;
    }
  }
  if (!anyUsed) return out;
  var ruleCount = 0;
  function conditionHolds(rule) {
    try {
      if (typeof CSSMediaRule !== 'undefined' && rule instanceof CSSMediaRule) {
        var m = rule.media.mediaText;
        return m === '' || window.matchMedia(m).matches;
      }
      if (typeof CSSSupportsRule !== 'undefined' &&
          rule instanceof CSSSupportsRule) {
        return CSS.supports(rule.conditionText);
      }
      if (typeof CSSLayerBlockRule !== 'undefined' &&
          rule instanceof CSSLayerBlockRule) {
        return true;
      }
    } catch (e) {}
    return false;
  }
  function walkRules(list, depth) {
    if (depth > MAX_DEPTH) return;
    for (var i = 0; i < list.length; i++) {
      if (++ruleCount > MAX_RULES) { out.truncated = true; return; }
      var rule = list[i];
      if (typeof CSSFontFaceRule !== 'undefined' &&
          rule instanceof CSSFontFaceRule) {
        var st = rule.style;
        var ranges = parseRanges(st.getPropertyValue('unicode-range'));
        var weight = weightRange(st.getPropertyValue('font-weight') || 'normal');
        if (!ranges || !weight) continue;
        var stretch = st.getPropertyValue('font-stretch') ||
                      st.getPropertyValue('font-width');
        var key = descriptorKey(familyKey(st.getPropertyValue('font-family')),
                                weight,
                                styleKey(st.getPropertyValue('font-style')),
                                stretchKey(stretch), ranges);
        // The last matching rule in document order wins.
        if (key in used) used[key] = st.getPropertyValue('src');
      } else if (rule.cssRules && conditionHolds(rule)) {
        walkRules(rule.cssRules, depth + 1);
      }
    }
  }
  var sheets = document.styleSheets;
  for (var s = 0; s < sheets.length; s++) {
    var sheet = sheets[s];
    var owner = sheet.ownerNode;
    if (!owner || !owner.hasAttribute ||
        !owner.hasAttribute('data-pagespeed-inlined')) {
      continue;
    }
    if (sheet.disabled) continue;
    try {
      var media = sheet.media ? sheet.media.mediaText : '';
      if (media !== '' && !window.matchMedia(media).matches) continue;
      walkRules(sheet.cssRules, 0);
    } catch (e) {}
  }

  // 4. The first src entry: a woff2 url(), absolute or root-relative (a
  // sheet-relative source was rebased for the document before the analysis).
  function firstSource(src) {
    src = String(src || '').trim();
    if (src.slice(0, 4).toLowerCase() !== 'url(') return null;
    var i = 4;
    while (src[i] === ' ') i++;
    var url = '';
    var q = src[i];
    if (q === '"' || q === "'") {
      for (i++; i < src.length && src[i] !== q; i++) {
        if (src[i] === '\\') return null;
        url += src[i];
      }
      if (i >= src.length) return null;
      i++;
      while (src[i] === ' ') i++;
      if (src[i] !== ')') return null;
      i++;
    } else {
      var close = src.indexOf(')', i);
      if (close < 0) return null;
      url = src.slice(i, close).trim();
      if (/["'\\\s]/.test(url)) return null;
      i = close + 1;
    }
    var rest = src.slice(i);
    var comma = rest.indexOf(',');
    if (comma >= 0) rest = rest.slice(0, comma);
    var fmt = /format\(\s*(["']?)([^"')]*)\1\s*\)/i.exec(rest);
    var woff2 = fmt ? fmt[2].trim().toLowerCase() === 'woff2'
                    : /\.woff2$/i.test(url.split(/[?#]/)[0]);
    if (!woff2) return null;
    if (!/^https?:\/\//i.test(url) && !(url[0] === '/' && url[1] !== '/')) {
      return null;
    }
    try {
      var resolved = new URL(url, document.baseURI);
      if (resolved.protocol !== 'http:' && resolved.protocol !== 'https:') {
        return null;
      }
      resolved.hash = '';
      return resolved.href;
    } catch (e) {
      return null;
    }
  }

  // 5. Rank, one entry per URL.
  var byUrl = Object.create(null);
  var ranked = [];
  for (var v = 0; v < faces.length; v++) {
    var fc = faces[v];
    if (!(fc.area > 0)) continue;
    var href = firstSource(used[fc.key]);
    if (!href) continue;
    var entry = byUrl[href];
    if (!entry) {
      entry = byUrl[href] = {url: href, unicode_range: fc.unicodeRange,
                             area: 0, top: Infinity};
      ranked.push(entry);
    }
    entry.area += fc.area;
    if (fc.top < entry.top) entry.top = fc.top;
  }
  ranked.sort(function(a, b) {
    if (b.area !== a.area) return b.area - a.area;
    if (a.top !== b.top) return a.top - b.top;
    return a.url < b.url ? -1 : (a.url > b.url ? 1 : 0);
  });
  for (var k = 0; k < ranked.length && k < MAX_CANDIDATES; k++) {
    out.candidates.push({url: ranked[k].url,
                         unicode_range: ranked[k].unicode_range});
  }
  return out;
})JS";

}  // namespace pagespeed

#endif  // PAGESPEED_SRC_BROWSER_FONT_CANDIDATE_WALK_H_
