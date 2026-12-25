// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// A table that scrolls sideways on a phone can be scrolled with the keyboard
// and has a name (src/scripts/scrollable-tables.ts, loaded by BaseLayout).
// One page of each kind: docs and blog tables scroll themselves, template
// pages have a wrapper.

import { test, expect, type Page } from '@playwright/test';

const PAGES = [
  '/docs/http-api/',
  '/docs/cache-control/',
  '/blog/aspnet-core-middleware/',
  '/ai-crawler-cost/apache-verified-crawlers/',
  '/cyclone-benchmark/',
];

/** Every box with a table in it that scrolls sideways. */
const boxes = (page: Page) =>
  page.evaluate(() => {
    const found = new Set<Element>();
    for (const table of document.querySelectorAll('table')) {
      for (let el: Element | null = table; el && el !== document.body; el = el.parentElement) {
        if (!/^(auto|scroll)$/.test(getComputedStyle(el).overflowX)) continue;
        if (el.scrollWidth > el.clientWidth + 1) found.add(el);
        break;
      }
    }
    return [...found].map((el, i) => {
      el.setAttribute('data-test-box', String(i));
      return {
        tab: el.getAttribute('tabindex'),
        name:
          el.getAttribute('aria-label') ||
          el.getAttribute('aria-labelledby') ||
          el.querySelector(':scope > caption')?.textContent ||
          '',
      };
    });
  });

for (const path of PAGES) {
  test(`wide tables scroll with the keyboard: ${path}`, async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 812 });
    await page.goto(path, { waitUntil: 'load' });
    await expect
      .poll(async () => (await boxes(page)).filter((b) => b.tab !== '0' || !b.name.trim()))
      .toEqual([]);
    expect((await boxes(page)).length, 'the page has a wide table').toBeGreaterThan(0);

    const first = page.locator('[data-test-box="0"]');
    await first.focus();
    await page.keyboard.press('ArrowRight');
    await expect.poll(() => first.evaluate((el) => el.scrollLeft)).toBeGreaterThan(0);
  });
}

test('a table that fits is no Tab stop', async ({ page }) => {
  await page.setViewportSize({ width: 375, height: 812 });
  await page.goto('/docs/cache-control/', { waitUntil: 'load' });
  const stops = page.locator('main table[tabindex]');
  await expect(stops).not.toHaveCount(0);
  await page.setViewportSize({ width: 1600, height: 900 });
  await expect(stops).toHaveCount(0);
});

test('tables under one heading have different names', async ({ page }) => {
  await page.setViewportSize({ width: 375, height: 812 });
  for (const path of ['/docs/uninstall/', '/docs/pagespeed-doctor/', '/docs/agent-optimize/']) {
    await page.goto(path, { waitUntil: 'load' });
    await expect.poll(async () => (await boxes(page)).filter((b) => !b.name).length).toBe(0);
    const names = (await boxes(page)).map((b) => b.name);
    expect(new Set(names).size, `${path}: ${names.join(' | ')}`).toBe(names.length);
  }
});
