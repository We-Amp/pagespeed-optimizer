// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Per-page social cards outside the blog: each hand-listed page, and a sample
// of the docs, filter and how-it-works pages, advertises its own title card
// as og:image and twitter:image (never the shared default), the card is served
// as a 1200x630 PNG, and the card's title is still the page's H1.

import { test, expect } from '@playwright/test';
import { titleCards } from '../scripts/lib/title-card-list.mjs';

const all = titleCards();
const sampled = new Set([
  'docs/getting-started',
  'docs/release-notes',
  'filters/rewrite_css',
  'filters/defer_javascript',
  'how-it-works/css-parsing',
]);
const cards = all.filter(
  (c) => !c.name.includes('/') || c.name.startsWith('pages/') || sampled.has(c.name),
);

const norm = (s: string) => s.replace(/\s+/g, ' ').trim();

test.describe('Per-page title cards', () => {
  for (const card of cards) {
    test(`${card.path} advertises its own card`, async ({ page, request }) => {
      await page.goto(card.path);
      const og = await page.locator('meta[property="og:image"]').getAttribute('content');
      const tw = await page.locator('meta[name="twitter:image"]').getAttribute('content');
      expect(og).toBeTruthy();
      const url = new URL(og!);
      expect(url.pathname).toBe(`/og-cards/${card.name}.png`);
      expect(tw).toBe(og);
      expect(og).not.toMatch(/og-default\.png/);

      // JSON-LD `image` values, where the page declares one, use the same card.
      const ld = await page.locator('script[type="application/ld+json"]').allTextContents();
      for (const m of ld.join('\n').matchAll(/"image":"([^"]+)"/g)) {
        expect(m[1], 'JSON-LD image').not.toMatch(/og-default\.png/);
      }

      const res = await request.get(url.pathname + url.search);
      expect(res.status()).toBe(200);
      const body = await res.body();
      expect(body.subarray(1, 4).toString('ascii')).toBe('PNG');
      expect(body.readUInt32BE(16)).toBe(1200);
      expect(body.readUInt32BE(20)).toBe(630);

      // The card repeats the H1; a retitled page needs its card entry edited.
      const h1 = norm(await page.locator('main h1').first().innerText());
      expect(h1).toBe(norm(card.title));
    });
  }
});
