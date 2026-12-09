// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Layout grid oracle. Every page sits in the same 72rem page container as the
// header, so the header logo starts at the same x on every page, and a page
// title starts at one of a few fixed origins per viewport width:
//
//   frame  the container's content edge, the logo's left edge;
//   docs   frame + the docs sidebar (224px) + its gap (40px), from lg up.
//
// Navigating between pages of one family must never move the title, and the
// header must never move at all. FAMILIES is the table to extend: add a page
// family with the origin its title must start on (null: the logo is checked,
// the title not yet). Docs pages must also end on the header's right edge,
// and their running text must keep a reading measure.

import { test, expect, type Page } from '@playwright/test';

const WIDTHS = [820, 1024, 1280, 1440, 1920];
const HEIGHT = 900;

// The page container: Tailwind max-w-6xl (72rem) with px-4 / sm:px-6 / lg:px-8.
const CONTAINER = 1152;
const gutter = (w: number) => (w >= 1024 ? 32 : w >= 640 ? 24 : 16);
const frameOrigin = (w: number) => Math.max(0, (w - CONTAINER) / 2) + gutter(w);
// The docs grid (.docs-grid in global.css): sidebar 224px + gap 40px from lg.
const docsOrigin = (w: number) => frameOrigin(w) + (w >= 1024 ? 224 + 40 : 0);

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
  { url: '/docs/getting-started/', width: 1440, min: 600 },
];

// Running text (the elements the docs measure rule in global.css caps,
// outside tables) on these docs pages is at most this wide.
const MEASURE = 760;
const MEASURE_URLS = [
  '/docs/',
  '/docs/license/',
  '/docs/release-notes-2-3/',
  '/docs/filters/rewrite_images/',
];
const MEASURE_WIDTHS = [1440, 1920];

async function measure(page: Page) {
  return page.evaluate(() => {
    const box = (sel: string) => {
      const el = Array.from(document.querySelectorAll(sel)).find(
        (e) => e.getBoundingClientRect().width > 0,
      );
      return el ? el.getBoundingClientRect() : null;
    };
    const logo = box('body > header nav a[href="/"]');
    const h1 = box('main h1');
    const header = box('body > header nav > div');
    const content = box('#doc-content');
    const toc = box('nav[aria-label="On this page"]');
    return {
      logo: logo ? Math.round(logo.left) : null,
      h1: h1 ? Math.round(h1.left) : null,
      headerRight: header ? Math.round(header.right) : null,
      contentRight: content ? Math.round(content.right) : null,
      tocRight: toc ? Math.round(toc.right) : null,
    };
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
          if (family === 'docs') {
            expect(m.headerRight, 'header right edge').not.toBeNull();
            expect(m.contentRight!, `content right ${m.contentRight}`).toBeLessThanOrEqual(
              m.headerRight! + 1,
            );
            if (m.tocRight !== null) {
              expect(m.tocRight, `"On this page" right ${m.tocRight}`).toBeLessThanOrEqual(
                m.headerRight! + 1,
              );
            }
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

for (const width of MEASURE_WIDTHS) {
  test.describe(`docs reading measure at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });
    for (const url of MEASURE_URLS) {
      test(`${url} running text is at most ${MEASURE}px wide`, async ({ page }) => {
        await page.goto(url);
        const wide = await page.evaluate((max) => {
          return Array.from(
            document.querySelectorAll(
              '#doc-content :is(p, li, dd, dt, blockquote, figcaption, .rn-lede)',
            ),
          )
            .filter((p) => !p.closest('table'))
            .map((p) => ({ w: p.getBoundingClientRect().width, t: (p.textContent ?? '').trim() }))
            .filter((p) => p.w > max + 1)
            .map((p) => `${Math.round(p.w)}px: ${p.t.slice(0, 60)}`);
        }, MEASURE);
        expect(wide, 'paragraphs wider than the measure').toEqual([]);
      });
    }
  });
}

// The sidebar group buttons are one line each: a label that wraps makes its
// button taller than the others.
for (const width of [1024, 1440]) {
  test.describe(`docs sidebar at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });
    test('every group button has the same height', async ({ page }) => {
      await page.goto('/docs/getting-started/');
      const heights = await page
        .locator('#docs-rail .docs-nav-toggle')
        .evaluateAll((els) => els.map((e) => Math.round(e.getBoundingClientRect().height)));
      expect(heights.length).toBeGreaterThan(1);
      expect(new Set(heights).size, `heights ${heights.join(', ')}`).toBe(1);
    });
  });
}
