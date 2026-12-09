// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Layout grid oracle. Every page sits in the same 72rem page container as the
// header, so the header logo starts at the same x on every page, and a page
// title starts at one of a few fixed origins per viewport width:
//
//   frame  the container's content edge, the logo's left edge;
//   docs   frame + the docs sidebar (240px) + its gap (48px), from lg up.
//
// Navigating between pages of one family must never move the title, and the
// header must never move at all. FAMILIES is the table to extend: add a page
// family with the origin its title must start on (null: the logo is checked,
// the title not yet).

import { test, expect, type Page } from '@playwright/test';

const WIDTHS = [820, 1440, 1920];
const HEIGHT = 900;

// The page container: Tailwind max-w-6xl (72rem) with px-4 / sm:px-6 / lg:px-8.
const CONTAINER = 1152;
const gutter = (w: number) => (w >= 1024 ? 32 : w >= 640 ? 24 : 16);
const frameOrigin = (w: number) => Math.max(0, (w - CONTAINER) / 2) + gutter(w);
// The docs grid (.docs-grid in global.css): sidebar 240px + gap 48px from lg.
const docsOrigin = (w: number) => frameOrigin(w) + (w >= 1024 ? 240 + 48 : 0);

type Origin = 'frame' | 'docs' | null;
const ORIGINS: Record<Exclude<Origin, null>, (w: number) => number> = {
  frame: frameOrigin,
  docs: docsOrigin,
};

const FAMILIES: { family: string; title: Origin; urls: string[] }[] = [
  { family: 'marketing', title: 'frame', urls: ['/', '/pricing/', '/download/'] },
  {
    family: 'docs',
    title: 'docs',
    urls: [
      '/docs/',
      '/docs/getting-started/',
      '/docs/license/',
      '/docs/release-notes-2-3/',
      '/docs/filters/',
      '/docs/filters/rewrite_images/',
    ],
  },
  // Reading pages are not on the shared title origin yet; header only.
  { family: 'blog', title: null, urls: ['/blog/avif-vs-webp-2026/'] },
];

// Minimum content-column width per page and viewport: the "On this page"
// column must not squeeze the docs content below a comfortable reading width.
const CONTENT_WIDTH: { url: string; width: number; min: number }[] = [
  { url: '/docs/getting-started/', width: 1440, min: 640 },
];

async function measure(page: Page) {
  return page.evaluate(() => {
    const left = (sel: string) => {
      const el = document.querySelector(sel);
      return el ? Math.round(el.getBoundingClientRect().left) : null;
    };
    return { logo: left('body > header nav a[href="/"]'), h1: left('main h1') };
  });
}

for (const width of WIDTHS) {
  test.describe(`layout grid at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });

    for (const { family, title, urls } of FAMILIES) {
      for (const url of urls) {
        test(`${family}: ${url}`, async ({ page }) => {
          await page.goto(url);
          const m = await measure(page);
          expect(m.logo, 'header logo x').not.toBeNull();
          expect(
            Math.abs(m.logo! - frameOrigin(width)),
            `header logo x ${m.logo}`,
          ).toBeLessThanOrEqual(1);
          if (title) {
            const want = ORIGINS[title](width);
            expect(m.h1, 'title x').not.toBeNull();
            expect(Math.abs(m.h1! - want), `title x ${m.h1}, want ${want}`).toBeLessThanOrEqual(1);
          }
        });
      }
    }
  });
}

for (const { url, width, min } of CONTENT_WIDTH) {
  test.describe(`docs content width at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });
    test(`${url} content column is at least ${min}px`, async ({ page }) => {
      await page.goto(url);
      const w = await page.evaluate(
        () => document.querySelector('#doc-content')?.getBoundingClientRect().width ?? 0,
      );
      expect(w, `content width ${w}`).toBeGreaterThanOrEqual(min);
    });
  });
}
