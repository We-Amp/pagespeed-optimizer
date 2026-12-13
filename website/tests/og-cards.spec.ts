// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Per-page social cards outside the blog: each hand-listed page, and a sample
// of the docs, filter, example and how-it-works pages, advertises its own title card
// as og:image and twitter:image (never the shared default) with ?v=<hash of
// the card> and the card title as alt text, the card is served as a 1200x630
// PNG, and the card's title is still the page's H1. Pages on the default card
// and blog posts carry alt text too.

import { test, expect } from '@playwright/test';
import { titleCards, cardVersion, DEFAULT_CARD } from '../src/lib/title-card-list.mjs';

const all = titleCards();
const sampled = new Set([
  'docs/getting-started',
  'docs/release-notes',
  'filters/rewrite_css',
  'filters/defer_javascript',
  'examples/rewrite_css',
  'examples/rewrite_style_attributes_with_url',
  'how-it-works/css-parsing',
]);
// Blog post cards are flat too; a sample of them stands in for the rest.
const sampledPosts = new Set(['why-i-rebuilt-mod-pagespeed', 'avif-vs-webp-2026']);
const cards = all.filter((c) =>
  c.path.startsWith('/blog/')
    ? sampledPosts.has(c.name)
    : !c.name.includes('/') || c.name.startsWith('pages/') || sampled.has(c.name),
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
      expect(url.searchParams.get('v'), 'version query').toBe(cardVersion(card));
      expect(tw).toBe(og);
      const alt = await page.locator('meta[property="og:image:alt"]').getAttribute('content');
      expect(alt).toBe(card.title);
      await expect(page.locator('meta[name="twitter:image:alt"]')).toHaveAttribute(
        'content',
        card.title,
      );
      expect(og).not.toMatch(/og-default\.png/);

      // JSON-LD `image` values, where the page declares one, use the same card.
      const ld = await page.locator('script[type="application/ld+json"]').allTextContents();
      for (const m of ld.join('\n').matchAll(/"image":"([^"]+)"/g)) {
        expect(m[1], 'JSON-LD image').not.toMatch(/og-default\.png/);
        if (m[1].includes('/og-cards/')) expect(m[1], 'JSON-LD image').toBe(og);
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

test.describe('Social image alt text', () => {
  test('a page on the default card names its title', async ({ page }) => {
    await page.goto('/pricing/');
    await expect(page.locator('meta[property="og:image"]')).toHaveAttribute(
      'content',
      /\/og-default\.png/,
    );
    await expect(page.locator('meta[property="og:image:alt"]')).toHaveAttribute(
      'content',
      DEFAULT_CARD.title,
    );
    await expect(page.locator('meta[name="twitter:image:alt"]')).toHaveAttribute(
      'content',
      DEFAULT_CARD.title,
    );
  });

  test('a blog post card is described by the post title', async ({ page }) => {
    await page.goto('/blog/why-i-rebuilt-mod-pagespeed/');
    const h1 = norm(await page.locator('main h1').first().innerText());
    const alt = await page.locator('meta[property="og:image:alt"]').getAttribute('content');
    expect(norm(alt ?? '')).toBe(h1);
    await expect(page.locator('meta[name="twitter:image:alt"]')).toHaveAttribute('content', alt!);
  });
});
