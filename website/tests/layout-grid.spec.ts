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
  {
    family: 'marketing',
    title: 'frame',
    urls: [
      '/',
      '/pricing/',
      '/download/',
      '/features/',
      '/support/',
      '/platform/',
      '/packs/',
      '/demo/',
    ],
  },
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
  {
    family: 'reading',
    title: 'frame',
    urls: [
      '/blog/avif-vs-webp-2026/',
      '/blog/economics-of-image-optimization/',
      '/security/',
      '/ai-agent-traffic/',
      '/mod-pagespeed-still-maintained/',
      '/analyze/',
      '/ai-crawler-cost/',
      '/ai-crawler-cost/anubis-signed-agents/',
      '/ai-readability/',
      '/ai-readability/hosted-builders/',
      '/blog/',
      '/about/',
      '/terms/',
      '/privacy/',
      '/license/',
      '/psol/',
      '/contact/',
      '/calculator/',
      '/core-web-vitals/',
      '/core-web-vitals/lcp/',
      '/alternatives/',
      '/alternatives/imgix/',
      '/how-it-works/',
      '/pagespeed-optimization/',
      '/hosting-partners/',
      '/download/apt-yum/',
      '/platform/consent/',
      '/nginx/',
      '/apache/',
      '/iis/',
    ],
  },
];
// Every reading column on a reading page has the same 760px text width, so
// all of them share one right edge: the frame origin plus the measure.
const READING_URLS = FAMILIES.find((f) => f.family === 'reading')!.urls;

// Minimum content-column width per page and viewport: the "On this page"
// column must not squeeze the docs content below a comfortable reading width.
const CONTENT_WIDTH: { url: string; width: number; min: number }[] = [
  { url: '/docs/getting-started/', width: 1440, min: 600 },
];

// Running text (the elements the docs measure rule in global.css caps,
// outside tables) is at most this wide: in the docs content column, and in
// the reading column of articles, blog posts and tool pages.
const MEASURE = 760;
const TEXT = ':is(p, li, dd, dt, blockquote, figcaption, .rn-lede)';
const MEASURE_URLS: { url: string; root: string }[] = [
  { url: '/docs/', root: '#doc-content' },
  { url: '/docs/license/', root: '#doc-content' },
  { url: '/docs/release-notes-2-3/', root: '#doc-content' },
  { url: '/docs/filters/rewrite_images/', root: '#doc-content' },
  { url: '/blog/avif-vs-webp-2026/', root: 'main .reading-column' },
  { url: '/security/', root: 'main .reading-column' },
  { url: '/ai-agent-traffic/', root: 'main .reading-column' },
  { url: '/ai-crawler-cost/', root: 'main .reading-column' },
  { url: '/analyze/', root: 'main :is(.reading-column, .max-w-\\[47\\.5rem\\])' },
  { url: '/about/', root: 'main .reading-column' },
  { url: '/terms/', root: 'main .reading-column' },
  { url: '/core-web-vitals/', root: 'main :is(.reading-column, article > section)' },
  { url: '/core-web-vitals/lcp/', root: 'main .reading-column' },
  { url: '/alternatives/imgix/', root: 'main .reading-column' },
  { url: '/ai-readability/hosted-builders/', root: 'main .reading-column' },
  { url: '/nginx/', root: 'main .reading-column' },
  { url: '/apache/', root: 'main .reading-column' },
  { url: '/iis/', root: 'main .reading-column' },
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
  test.describe(`reading measure at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });
    for (const { url, root } of MEASURE_URLS) {
      test(`${url} running text is at most ${MEASURE}px wide`, async ({ page }) => {
        await page.goto(url);
        const wide = await page.evaluate(
          ({ max, sel }) => {
            return Array.from(document.querySelectorAll(sel))
              .filter((p) => !p.closest('table'))
              .map((p) => ({ w: p.getBoundingClientRect().width, t: (p.textContent ?? '').trim() }))
              .filter((p) => p.w > max + 1)
              .map((p) => `${Math.round(p.w)}px: ${p.t.slice(0, 60)}`);
          },
          { max: MEASURE, sel: `${root} ${TEXT}` },
        );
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

for (const width of WIDTHS) {
  test.describe(`reading column right edge at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });
    for (const url of READING_URLS) {
      test(`${url} reading columns end at the frame origin + ${MEASURE}px`, async ({ page }) => {
        await page.goto(url);
        const rights = await page.evaluate(() =>
          Array.from(document.querySelectorAll('main .reading-column'))
            .filter((e) => e.getBoundingClientRect().width > 0)
            .map((e) => {
              const r = e.getBoundingClientRect();
              return Math.round(r.right - parseFloat(getComputedStyle(e).paddingRight));
            }),
        );
        expect(rights.length, 'reading columns on the page').toBeGreaterThan(0);
        const want = frameOrigin(width) + MEASURE;
        for (const r of rights) {
          expect(Math.abs(r - want), `text right edge ${r}, want ${want}`).toBeLessThanOrEqual(1);
        }
      });
    }
  });
}

// Breadcrumb: every page but home shows the shared trail, at the same place:
// its row starts right under the header and the trail on the page
// container's left edge. Home shows none.
const BREADCRUMB_URLS = [
  ...new Set([
    ...FAMILIES.flatMap((f) => f.urls).filter((u) => u !== '/'),
    '/how-it-works/',
    '/how-it-works/async-rewriting/',
    '/examples/collapse_whitespace/',
    '/cyclone-benchmark/',
  ]),
];
const NO_BREADCRUMB_URLS = ['/'];

for (const width of [390, 1024, 1440]) {
  test.describe(`breadcrumb at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });
    for (const url of BREADCRUMB_URLS) {
      test(`${url} shows the trail under the header, on the frame edge`, async ({ page }) => {
        await page.goto(url);
        const m = await page.evaluate(() => {
          const nav = document.querySelector('main nav[aria-label="Breadcrumb"]');
          const row = document.querySelector('main .site-breadcrumb');
          const header = document.querySelector('body > header')!.getBoundingClientRect();
          if (!nav || !row) return null;
          const first = nav.querySelector('a, span')!.getBoundingClientRect();
          return {
            gap: Math.round(row.getBoundingClientRect().top - header.bottom),
            x: Math.round(first.left),
            count: document.querySelectorAll('nav[aria-label="Breadcrumb"]').length,
          };
        });
        expect(m, 'breadcrumb').not.toBeNull();
        expect(m!.count, 'one breadcrumb').toBe(1);
        expect(m!.gap, 'distance below the header').toBe(0);
        expect(Math.abs(m!.x - frameOrigin(width)), `x ${m!.x}`).toBeLessThanOrEqual(1);
      });
    }
    for (const url of NO_BREADCRUMB_URLS) {
      test(`${url} has no visible breadcrumb`, async ({ page }) => {
        await page.goto(url);
        await expect(page.locator('main nav[aria-label="Breadcrumb"]')).toHaveCount(0);
      });
    }
  });
}

// Title sizes: three steps, one per family (desktop widths).
const H1_SIZES: { size: number; urls: string[] }[] = [
  { size: 56, urls: ['/'] },
  {
    size: 48,
    urls: [
      '/pricing/',
      '/download/',
      '/features/',
      '/pagespeed-optimization/',
      '/alternatives/imgix/',
      '/core-web-vitals/',
      '/analyze/',
      '/ai-crawler-cost/',
      '/ai-readability/',
      '/calculator/',
      '/about/',
      '/contact/',
      '/nginx/',
      '/apache/',
      '/iis/',
    ],
  },
  {
    size: 40,
    urls: [
      '/docs/',
      '/docs/getting-started/',
      '/docs/filters/',
      '/docs/filters/rewrite_images/',
      '/blog/',
      '/blog/avif-vs-webp-2026/',
      '/how-it-works/',
      '/how-it-works/async-rewriting/',
      '/examples/collapse_whitespace/',
      '/terms/',
      '/license/',
      '/security/',
      '/mod-pagespeed-still-maintained/',
      '/ai-agent-traffic/',
      '/ai-crawler-cost/anubis-signed-agents/',
      '/ai-readability/hosted-builders/',
      '/cyclone-benchmark/',
    ],
  },
];

for (const width of [1440, 1920]) {
  test.describe(`title size at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });
    for (const { size, urls } of H1_SIZES) {
      for (const url of urls) {
        test(`${url} title is ${size}px`, async ({ page }) => {
          await page.goto(url);
          const fs = await page
            .locator('main h1')
            .first()
            .evaluate((h) => parseFloat(getComputedStyle(h).fontSize));
          expect(fs).toBe(size);
        });
      }
    }
  });
}

// The page head (global.css, "The page head"): the header starts at the same
// height on every page (pages without the telemetry strip show an empty bar
// of its height), and under it every page but home has the breadcrumb row,
// the eyebrow row and then the H1. So the H1 starts at one y per viewport
// width on every page of every family, and clicking between any two pages
// moves nothing above the title. Only y is checked here; the title's x per
// family is the ORIGINS check above.
const HEAD_WIDTHS = [390, 820, 1024, 1440, 1920];
const HEADER_TOP = 32;
const H1_TOP: Record<number, number> = { 390: 228, 820: 228, 1024: 228, 1440: 228, 1920: 228 };
const HEAD_URLS: { family: string; urls: string[] }[] = [
  ...FAMILIES.map(({ family, urls }) => ({ family, urls: urls.filter((u) => u !== '/') })),
  {
    family: 'docs (more)',
    urls: ['/docs/configuration/', '/docs/filters/defer_javascript/', '/docs/release-notes/'],
  },
  {
    family: 'blog, guides and tools',
    urls: [
      '/blog/ai-crawler-cost-from-your-access-log/',
      '/how-it-works/',
      '/how-it-works/async-rewriting/',
      '/cyclone-benchmark/',
      '/pagespeed-markers/',
      '/hosting-partners/',
      '/ai-crawler-cost/apache-verified-crawlers/',
    ],
  },
];

for (const width of HEAD_WIDTHS) {
  test.describe(`page head at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });
    for (const { family, urls } of HEAD_URLS) {
      for (const url of urls) {
        test(`${family}: ${url} header at ${HEADER_TOP}, title at ${H1_TOP[width]}`, async ({
          page,
        }) => {
          await page.goto(url);
          const m = await page.evaluate(() => {
            const top = (sel: string) => {
              const el = document.querySelector(sel);
              return el ? Math.round(el.getBoundingClientRect().top + window.scrollY) : null;
            };
            return { header: top('body > header'), h1: top('main h1') };
          });
          expect(m.header, 'header top').toBe(HEADER_TOP);
          expect(m.h1, 'title top').toBe(H1_TOP[width]);
        });
      }
    }
  });
}

// The pages without the telemetry strip keep the header at the same height.
for (const url of ['/ai-crawler-cost/', '/error/404/']) {
  test(`${url} header starts at ${HEADER_TOP}px`, async ({ page }) => {
    await page.goto(url);
    const top = await page
      .locator('body > header')
      .evaluate((h) => Math.round(h.getBoundingClientRect().top + window.scrollY));
    expect(top).toBe(HEADER_TOP);
  });
}
