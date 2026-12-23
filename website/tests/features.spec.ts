// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect } from '@playwright/test';
import { layoutWidth, sidewaysOverflow } from './helpers/layout-width';

// Anchors that other pages, sites and bookmarks use.
const ANCHORS = [
  'image-optimization',
  'css-optimization',
  'js-optimization',
  'javascript-optimization',
  'html-optimization',
  'variant-caching',
  'variant-aware-caching',
  'zero-copy',
  'zero-copy-serving',
  'ai-readability',
  'serve-clean-fully-rendered-content-to-ai-crawlers-that-never-run-your-javascript',
  'architecture-overview',
  'monitoring-operations',
  'aspnet',
  'aspnet-core',
  'aspnet-core-middleware',
  'what-it-does-not-replace',
  'frequently-asked-questions',
  'try-it-on-your-own-infrastructure',
];

test.describe('Features page', () => {
  test('keeps its anchors', async ({ page }) => {
    await page.goto('/features/');
    for (const id of ANCHORS) await expect(page.locator(`[id="${id}"]`), id).toHaveCount(1);
  });

  test('the contents list and the .NET link lead to their sections', async ({ page }) => {
    await page.goto('/features/');
    const links = page.locator('main nav[aria-label="On this page"] a');
    await expect(links).toHaveCount(6);
    for (const href of await links.evaluateAll((as) => as.map((a) => a.getAttribute('href')!)))
      await expect(page.locator(href)).toBeVisible();
    await page.getByRole('link', { name: /Using \.NET/ }).click();
    await expect(page).toHaveURL(/#aspnet-core$/);
    await expect(page.locator('#aspnet-core-middleware')).toBeInViewport();
  });

  test('the visible answers are the ones in the structured data', async ({ page }) => {
    await page.goto('/features/');
    const answers = await page.locator('script[type="application/ld+json"]').evaluateAll((els) =>
      els
        .map((e) => JSON.parse(e.textContent!))
        .filter((d) => d['@type'] === 'FAQPage')
        .flatMap((d) => d.mainEntity.map((q: any) => q.acceptedAnswer.text as string)),
    );
    expect(answers.length).toBe(6);
    const shown = await page.locator('.pd-faq details > p').allTextContents();
    expect(shown.map((t) => t.trim())).toEqual(answers);
  });

  for (const width of [320, 390, 820, 1440]) {
    test(`fits at ${width}px`, async ({ page }) => {
      await page.setViewportSize({ width, height: 900 });
      await page.goto('/features/');
      await page.evaluate(() => document.fonts.ready);
      expect(await sidewaysOverflow(page)).toBeLessThanOrEqual(0);
      const over = await page
        .locator('main :is(p, dt, dd, li, table, h2, h3, .pd-num, .pd-chip)')
        .evaluateAll(
          (els, w) =>
            els.filter((e) => e.getBoundingClientRect().right > w).map((e) => e.textContent),
          await layoutWidth(page),
        );
      expect(over).toEqual([]);
    });
  }
});
