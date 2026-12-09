// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Layout helpers for an /examples/<slug>/ page (src/pages/examples/[slug].astro):
// how tall and how wide the live before/after frames are, and how one row of
// the source diff is printed.

/** Rows longer than this wrap instead of widening the whole diff. */
export const LONG_ROW = 240;
/** Rows longer than this are cut, with a note of how much was left out. */
export const CUT_ROW = 1000;
/** How much of a cut row is kept. */
export const CUT_KEEP = 600;

/**
 * Demo pages that lay out wider than the frame, with the width they need:
 * most show a large photo at its natural size (about 1,030px); the optimized
 * rewrite_javascript page prints a long rewritten URL. They are drawn scaled
 * down so the whole page fits. Used only until the gallery data records each
 * page's width (`widthBefore` / `widthAfter`).
 */
const WIDE_PAGES = new Map<string, number>([
  ['responsive_images', 1040],
  ['resize_mobile_images', 1040],
  ['inline_preview_images', 1040],
  ['sprite_images', 1040],
  ['dedup_inlined_images', 1040],
  ['extend_cache', 1040],
  ['optimize_for_bandwidth', 1040],
  ['hint_preload_subresources', 1040],
  ['trim_urls', 1040],
  ['rewrite_javascript', 670],
]);
/** The narrowest page width that is worth scaling down for. */
const SCALE_FROM = 560;

export interface FrameBox {
  /** The taller of the two pages' heights in CSS pixels, or null when unknown. */
  height: number | null;
  /** The layout width the pages need, when wider than a frame; else null. */
  width: number | null;
}

function num(v: unknown): number | null {
  return typeof v === 'number' && Number.isFinite(v) && v > 0 ? Math.round(v) : null;
}

/**
 * The larger of a before/after pair from the entry's flat fields
 * (`heightBefore`/`heightAfter`, `widthBefore`/`widthAfter`).
 */
function pair(measured: any, field: 'height' | 'width'): number | null {
  const values = [num(measured?.[`${field}Before`]), num(measured?.[`${field}After`])].filter(
    (v): v is number => v !== null,
  );
  return values.length > 0 ? Math.max(...values) : null;
}

/** The frame size for one example, from its gallery data entry. */
export function frameBox(slug: string, measured: any): FrameBox {
  const height = pair(measured, 'height');
  const recorded = pair(measured, 'width');
  const width =
    recorded !== null ? (recorded > SCALE_FROM ? recorded : null) : (WIDE_PAGES.get(slug) ?? null);
  return { height, width };
}

/**
 * One diff row as printed: the +/- marker, a space and the line, or the bare
 * text of an '@' hunk row. A row past CUT_ROW characters keeps its first
 * CUT_KEEP and says how many it left out; `long` rows wrap.
 */
export function diffRowText(line: { t: string; s: string }): { text: string; long: boolean } {
  let s = line.s;
  if (s.length > CUT_ROW) {
    const rest = s.length - CUT_KEEP;
    s = `${s.slice(0, CUT_KEEP)} … (${rest.toLocaleString('en-US')} more characters)`;
  }
  return { text: line.t === '@' ? s : `${line.t} ${s}`, long: s.length > LONG_ROW };
}
