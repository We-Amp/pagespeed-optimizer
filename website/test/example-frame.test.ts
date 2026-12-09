// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The live frames on /examples/<slug>/ fit the measured page when the gallery
// data records its height, and a page wider than the frame is drawn scaled.
// One diff row prints as one line; a very long one is cut with a note.

import { describe, it, expect } from 'vitest';
import { CUT_KEEP, CUT_ROW, LONG_ROW, diffRowText, frameBox } from '../src/lib/example-frame';

describe('frame box', () => {
  it('keeps the default box when nothing is recorded', () => {
    expect(frameBox('combine_css', {})).toEqual({ height: null, width: null });
    expect(frameBox('combine_css', undefined)).toEqual({ height: null, width: null });
  });

  it('fits the taller of the two recorded heights', () => {
    expect(frameBox('combine_css', { heightBefore: 220, heightAfter: 240 }).height).toBe(240);
    // Only the flat fields count.
    expect(frameBox('combine_css', { before: { height: 300 } }).height).toBeNull();
    expect(frameBox('combine_css', { heightBefore: 0, heightAfter: 'x' }).height).toBeNull();
  });

  it('scales a page wider than the frame', () => {
    expect(frameBox('combine_css', { widthBefore: 1031, widthAfter: 1031 }).width).toBe(1031);
    // A page that fits, or nearly, is not scaled.
    expect(frameBox('combine_css', { widthBefore: 530, widthAfter: 558 }).width).toBeNull();
    // Until widths are recorded, the known wide pages are scaled.
    expect(frameBox('responsive_images', {}).width).toBe(1040);
    expect(frameBox('rewrite_javascript', {}).width).toBe(670);
    // A recorded width wins over the fallback list.
    expect(frameBox('responsive_images', { widthBefore: 520 }).width).toBeNull();
  });
});

describe('diff rows', () => {
  it('prints the marker and the line, or a hunk row bare', () => {
    expect(diffRowText({ t: '+', s: '<b>' })).toEqual({ text: '+ <b>', long: false });
    expect(diffRowText({ t: '@', s: '@@ -1 +1 @@' }).text).toBe('@@ -1 +1 @@');
  });

  it('wraps a long row and cuts a very long one', () => {
    expect(diffRowText({ t: '-', s: 'x'.repeat(LONG_ROW + 1) }).long).toBe(true);
    const cut = diffRowText({ t: '+', s: 'y'.repeat(CUT_ROW + 500) });
    expect(cut.text.startsWith(`+ ${'y'.repeat(CUT_KEEP)} … (`)).toBe(true);
    expect(cut.text).toContain(
      `(${(CUT_ROW + 500 - CUT_KEEP).toLocaleString('en-US')} more characters)`,
    );
  });
});
