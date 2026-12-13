// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The id SectionHeading gives a heading from its text when the page names none.

import { describe, expect, it } from 'vitest';
import { headingSlug } from '../src/lib/heading-slug.mjs';

describe('headingSlug', () => {
  it('lower-cases words joined by hyphens, punctuation dropped', () => {
    expect(headingSlug('Fix it at the server')).toBe('fix-it-at-the-server');
    expect(headingSlug('Is IISpeed still supported?')).toBe('is-iispeed-still-supported');
    expect(headingSlug('  CSS &amp; JavaScript  ')).toBe('css-javascript');
  });

  it('reads the text of rendered HTML', () => {
    expect(headingSlug('How <code>rewrite_css</code> works')).toBe('how-rewrite-css-works');
  });
});
