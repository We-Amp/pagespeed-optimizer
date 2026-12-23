// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Layout grid oracle. The header and the content of a page share one frame, so
// the logo and the title start at the same x. There are three frames (--frame
// in global.css): the home page, the pages, and the docs, whose frame is wider
// because the docs tree sits to the left of the article from xl up.
//
// Navigating between pages of one family must never move the title sideways,
// and the header must never move at all. FAMILIES is the table to extend: add a
// page family with the frame it sits in. "On this page" sits to the right of
// the content and ends on the header's right edge, and running text must keep
// a reading measure.

import { test, expect, type Page } from '@playwright/test';

const WIDTHS = [820, 1024, 1280, 1440, 1920];
const HEIGHT = 900;

// The frames: content width, and the space kept at the sides.
type Frame = 'home' | 'page' | 'docs';
const clamp = (lo: number, v: number, hi: number) => Math.min(hi, Math.max(lo, v));
const SIDE: Record<Frame, (w: number) => number> = {
  page: (w) => (w >= 1024 ? 32 : w >= 640 ? 24 : 16),
  docs: (w) => clamp(20, w * 0.055, 80),
  // Below 640px the ink bar stands at the left edge, so the left side is wider.
  home: (w) => (w < 640 ? 28 : clamp(28, w * 0.0833, 120)),
};
const CONTENT: Record<Frame, number> = { home: 1200, page: 1200, docs: 1280 };
const frameOrigin = (w: number, frame: Frame = 'page') => {
  const side = SIDE[frame](w);
  return Math.max(0, (w - CONTENT[frame] - 2 * side) / 2) + side;
};
// The tree column to the left of a docs article, with the gap after it.
const DOCS_TREE = (w: number) => (w >= 1440 ? 300 : w >= 1280 ? 280 : 0);
const titleOrigin = (w: number, frame: Frame) =>
  frameOrigin(w, frame) + (frame === 'docs' ? DOCS_TREE(w) : 0);
const frameOf = (url: string): Frame =>
  url === '/' ? 'home' : url.startsWith('/docs/') ? 'docs' : 'page';
// The page grid (.page-grid in global.css): a 720px body and, from xl
// (1280px), a rail 64px to its right.
const BODY = 720;
const RAIL_GAP = 64;
const RAIL_FROM = 1280;

const FAMILIES: { family: string; urls: string[] }[] = [
  { family: 'home', urls: ['/'] },
  {
    family: 'marketing',
    urls: ['/pricing/', '/download/', '/features/', '/support/', '/platform/', '/packs/', '/demo/'],
  },
  {
    family: 'docs',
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
    family: 'guides',
    urls: ['/how-it-works/async-rewriting/', '/how-it-works/css-parsing/'],
  },
  {
    family: 'reading',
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
// Every reading column on a reading page has the same 720px text width, so
// all of them share one right edge: the frame origin plus the measure.
const READING_URLS = FAMILIES.find((f) => f.family === 'reading')!.urls;

// Pages in the page grid: the body is the 720px reading measure at every
// width that has room for it, and from xl the rail starts 64px after it and
// ends on the header's right edge. Below xl there is no rail.
const RAIL_URLS = ['/how-it-works/css-parsing/', '/blog/economics-of-image-optimization/'];
// Docs articles sit between the tree and "On this page" (200px wide, only on
// pages with enough headings).
const DOCS_URLS = [
  '/docs/',
  '/docs/getting-started/',
  '/docs/image-filters/',
  '/docs/filters/',
  '/docs/filters/rewrite_images/',
];

// Running text (the elements the docs measure rule in global.css caps,
// outside tables) is at most this wide: in the docs content column, and in
// the reading column of articles, blog posts and tool pages.
const MEASURE = 720;
const TEXT = ':is(p, li, dd, dt, blockquote, figcaption, .rn-lede)';
const MEASURE_URLS: { url: string; root: string }[] = [
  { url: '/docs/', root: '#doc-content' },
  { url: '/docs/license/', root: '#doc-content' },
  { url: '/docs/release-notes-2-3/', root: '#doc-content' },
  { url: '/docs/filters/rewrite_images/', root: '#doc-content' },
  { url: '/blog/avif-vs-webp-2026/', root: 'main :is(.reading-column, .page-body)' },
  { url: '/security/', root: 'main .reading-column' },
  { url: '/ai-agent-traffic/', root: 'main .reading-column' },
  { url: '/ai-crawler-cost/', root: 'main .reading-column' },
  { url: '/analyze/', root: 'main :is(.reading-column, .max-w-\\[45rem\\])' },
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
    const body = box('main .page-body');
    const rail = box('main .page-rail');
    return {
      logo: logo ? Math.round(logo.left) : null,
      h1: h1 ? Math.round(h1.left) : null,
      headerRight: header ? Math.round(header.right) : null,
      contentRight: content ? Math.round(content.right) : null,
      tocRight: toc ? Math.round(toc.right) : null,
      bodyLeft: body ? Math.round(body.left) : null,
      bodyRight: body ? Math.round(body.right) : null,
      railLeft: rail ? Math.round(rail.left) : null,
      railRight: rail ? Math.round(rail.right) : null,
    };
  });
}

for (const width of WIDTHS) {
  test.describe(`layout grid at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });

    for (const { family, urls } of FAMILIES) {
      for (const url of urls) {
        test(`${family}: ${url}`, async ({ page }) => {
          await page.goto(url);
          const m = await measure(page);
          expect(m.logo, 'header logo x').not.toBeNull();
          expect(
            Math.abs(m.logo! - frameOrigin(width, frameOf(url))),
            `header logo x ${m.logo}`,
          ).toBeLessThanOrEqual(1);
          const want = titleOrigin(width, frameOf(url));
          expect(m.h1, 'title x').not.toBeNull();
          expect(Math.abs(m.h1! - want), `title x ${m.h1}, want ${want}`).toBeLessThanOrEqual(1);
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

for (const width of WIDTHS) {
  test.describe(`page grid at ${width}px`, () => {
    test.use({ viewport: { width, height: HEIGHT } });
    for (const url of RAIL_URLS) {
      test(`${url} body on the frame edge, rail to its right`, async ({ page }) => {
        await page.goto(url);
        const m = await measure(page);
        const left = frameOrigin(width);
        expect(m.bodyLeft, 'body left').toBe(left);
        expect(m.bodyRight! - m.bodyLeft!, 'body width').toBe(Math.min(BODY, width - 2 * left));
        if (width >= RAIL_FROM) {
          expect(m.railLeft, 'rail left').toBe(m.bodyRight! + RAIL_GAP);
          expect(m.railRight, 'rail right').toBe(m.headerRight);
        } else {
          expect(m.railLeft, 'no rail below xl').toBeNull();
        }
      });
    }
    for (const url of DOCS_URLS) {
      test(`${url} article beside the tree, "On this page" to its right`, async ({ page }) => {
        await page.goto(url);
        const m = await measure(page);
        expect(
          Math.abs(m.bodyLeft! - titleOrigin(width, 'docs')),
          `body left ${m.bodyLeft}`,
        ).toBeLessThanOrEqual(1);
        expect(m.bodyRight! - m.bodyLeft!, 'body width').toBeLessThanOrEqual(BODY);
        expect(m.bodyRight! - m.bodyLeft!, 'body width').toBeGreaterThanOrEqual(620);
        if (m.railLeft !== null) {
          expect(m.railRight! - m.railLeft, 'rail width').toBe(200);
          expect(m.railRight, 'rail right').toBe(m.headerRight);
          expect(m.railLeft - m.bodyRight!, 'rail gap').toBeGreaterThanOrEqual(40);
        }
      });
    }
  });
}

// The docs tree stands to the left of the article. On load it scrolls itself (never the
// page) so the current entry and its group label are inside its visible box: a docs page with the longest list, a
// filter page (its category is the current entry) and pages in the last
// group (a per-line release-notes page marks "Release notes").
for (const [width, height] of [
  [1280, 720],
  [1440, 900],
  [1920, 1080],
] as const) {
  test.describe(`docs rail at ${width}x${height}`, () => {
    test.use({ viewport: { width, height } });
    for (const url of [
      '/docs/image-filters/',
      '/docs/filters/defer_javascript/',
      '/docs/release-notes/',
      '/docs/release-notes-2-5/',
    ]) {
      test(`${url}: the tree shows the current entry and its group`, async ({ page }) => {
        await page.goto(url);
        await page.waitForLoadState('load');
        const m = await page.evaluate(() => {
          const toc = document.querySelector('#docs-rail-box > .docs-rail-toc');
          const tree = document.getElementById('docs-rail')!;
          const entry = tree.querySelector('a[aria-current]')!;
          const here = entry.getBoundingClientRect();
          const label = entry
            .closest('.docs-nav-group')!
            .querySelector('.docs-nav-toggle')!
            .getBoundingClientRect();
          const box = tree.getBoundingClientRect();
          return {
            tocAbove: toc ? toc.getBoundingClientRect().bottom <= box.top : true,
            top: here.top,
            bottom: here.bottom,
            labelTop: label.top,
            labelBottom: label.bottom,
            boxTop: box.top,
            boxBottom: Math.min(box.bottom, window.innerHeight),
            pageY: window.scrollY,
          };
        });
        expect(m.tocAbove, '"On this page" above the tree').toBe(true);
        expect(m.pageY, 'the page did not scroll').toBe(0);
        expect(m.top, 'current entry top').toBeGreaterThanOrEqual(m.boxTop - 1);
        expect(m.bottom, 'current entry bottom').toBeLessThanOrEqual(m.boxBottom + 1);
        expect(m.labelTop, 'group label top').toBeGreaterThanOrEqual(m.boxTop - 1);
        expect(m.labelBottom, 'group label bottom').toBeLessThanOrEqual(m.boxBottom + 1);
      });
    }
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

// The rail group buttons are one line each (the rail is shown from xl): a
// label that wraps makes its button taller than the others.
for (const width of [1280, 1440]) {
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
          Array.from(document.querySelectorAll('main :is(.reading-column, .page-body)'))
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
// container's left edge (in the docs: over the article). Home shows none.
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
        expect(Math.abs(m!.x - titleOrigin(width, frameOf(url))), `x ${m!.x}`).toBeLessThanOrEqual(
          1,
        );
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

// Title sizes: three steps, one per family (desktop widths). The home headline
// scales with the window up to 104px.
const H1_SIZES: { size: number; urls: string[] }[] = [
  { size: 104, urls: ['/'] },
  {
    size: 60,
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
    size: 52,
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
          expect(Math.round(fs)).toBe(size);
        });
      }
    }
  });
}

// The page head (global.css, "The page head"): the header starts at the top of
// every page, and under it every page but home has the breadcrumb row, the
// eyebrow row and then the H1. So the H1 starts at one y per viewport width on
// every page outside the docs, and clicking between any two pages moves nothing
// above the title. In the docs the breadcrumb is closer to the title, and only
// the pages with an eyebrow have its row. Only y is checked here; the title's x
// is checked above.
const HEAD_WIDTHS = [390, 820, 1024, 1440, 1920];
const HEADER_TOP = 0;
const H1_TOP: Record<number, number> = { 390: 175, 820: 175, 1024: 171, 1440: 171, 1920: 171 };
const DOCS_H1_TOP: Record<number, number> = { 390: 123, 820: 123, 1024: 119, 1440: 119, 1920: 119 };
const EYEBROW_ROW = 36;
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
        test(`${family}: ${url} header and title height`, async ({ page }) => {
          await page.goto(url);
          const m = await page.evaluate(() => {
            const top = (sel: string) => {
              const el = document.querySelector(sel);
              return el ? Math.round(el.getBoundingClientRect().top + window.scrollY) : null;
            };
            return {
              header: top('body > header'),
              h1: top('main h1'),
              eyebrow: [...document.querySelectorAll('main .eyebrow')].some(
                (e) =>
                  e.compareDocumentPosition(document.querySelector('main h1')!) &
                  Node.DOCUMENT_POSITION_FOLLOWING,
              ),
            };
          });
          expect(m.header, 'header top').toBe(HEADER_TOP);
          const want =
            frameOf(url) === 'docs'
              ? DOCS_H1_TOP[width] + (m.eyebrow ? EYEBROW_ROW : 0)
              : H1_TOP[width];
          expect(m.h1, 'title top').toBe(want);
        });
      }
    }
  });
}
