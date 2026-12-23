// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Going from page to page must not move the header. Its height and the place
// of the logo, the first menu item, the last one, Install and Menu are the same
// on every kind of page, at every width, and the page's content starts at the
// logo's left edge. Scrollbars take up space here (Playwright hides them, and a
// Mac draws them over the page), so a page without one is compared with a page
// that has one.

import { test, expect, type Page } from '@playwright/test';

test.use({
  launchOptions: {
    ignoreDefaultArgs: ['--hide-scrollbars'],
    args: ['--disable-features=OverlayScrollbar,FluentOverlayScrollbar'],
  },
});

const URLS = [
  '/',
  '/features/',
  '/docs/',
  '/docs/getting-started/',
  '/blog/',
  '/contact/',
  '/no-such-page/',
];
const WIDTHS = [390, 820, 1100, 1440];
const TOLERANCE = 0.5;

type Box = Record<string, number | null>;

async function measure(page: Page, url: string): Promise<{ header: Box; content: number | null }> {
  await page.goto(url);
  await page.evaluate(() => document.fonts.ready);
  return page.evaluate(() => {
    const header = document.querySelector('body > header')!;
    const items = [...header.querySelectorAll<HTMLElement>('a, button')].filter(
      (el) => el.offsetParent && el.getBoundingClientRect().width > 0,
    );
    const x = (el?: Element | null) => (el ? el.getBoundingClientRect().left : null);
    const named = (text: string) => items.find((el) => el.textContent!.trim().startsWith(text));
    // The docs open with their navigation column where there is room for it.
    const side = document.querySelector<HTMLElement>('main .docs-side');
    const start = side?.offsetParent ? side : document.querySelector('main h1');
    return {
      header: {
        height: header.getBoundingClientRect().height,
        logo: x(header.querySelector('a[href="/"] svg')),
        docs: x(named('Docs')),
        github: x(named('GitHub')),
        install: x(named('Install')),
        menu: x(named('Menu')),
      },
      content: x(start),
    };
  });
}

function expectSame(got: Box, want: Box, url: string) {
  for (const [name, value] of Object.entries(want)) {
    const actual = got[name];
    if (value === null) {
      expect.soft(actual, `${url} ${name} is hidden, as on ${URLS[0]}`).toBeNull();
    } else {
      expect.soft(actual, `${url} shows ${name}`).not.toBeNull();
      expect
        .soft(Math.abs(actual! - value), `${url} ${name}: ${actual}, want ${value}`)
        .toBeLessThanOrEqual(TOLERANCE);
    }
  }
}

for (const width of WIDTHS) {
  test(`the header stays in place from page to page at ${width}px`, async ({ page }) => {
    await page.setViewportSize({ width, height: 900 });
    const first = await measure(page, URLS[0]);
    const shown = width < 1024 ? ['install', 'menu'] : ['docs', 'github', 'install'];
    for (const name of shown) expect(first.header[name], `${name} is shown`).not.toBeNull();
    for (const url of URLS) {
      const m = url === URLS[0] ? first : await measure(page, url);
      expectSame(m.header, first.header, url);
      // The not-found page is centred.
      if (url === '/no-such-page/') continue;
      expect
        .soft(
          Math.abs(m.content! - m.header.logo!),
          `${url} content starts at ${m.content}, logo at ${m.header.logo}`,
        )
        .toBeLessThanOrEqual(TOLERANCE);
    }
  });
}

test('a page without a scrollbar keeps the header where it is', async ({ page }) => {
  await page.setViewportSize({ width: 1440, height: 4000 });
  const scrolls = () =>
    page.evaluate(() => document.documentElement.scrollHeight > window.innerHeight);
  const long = await measure(page, '/features/');
  expect(await scrolls(), '/features/ scrolls').toBe(true);
  const bar = await page.evaluate(() => innerWidth - document.documentElement.clientWidth);
  expect(bar, 'width of the scrollbar').toBeGreaterThan(0);
  const short = await measure(page, '/contact/');
  expect(await scrolls(), '/contact/ fits the window').toBe(false);
  expectSame(short.header, long.header, '/contact/');
});
