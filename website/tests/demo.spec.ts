// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect } from '@playwright/test';
import metrics from '../src/data/demo-metrics.json' with { type: 'json' };
import { layoutWidth, sidewaysOverflow } from './helpers/layout-width';

test.describe('Demo page', () => {
  test.beforeEach(async ({ page }) => {
    await page.goto('/demo/');
  });

  test('renders 4 demo site tabs', async ({ page }) => {
    await expect(page.locator('#tab-ecommerce')).toBeVisible();
    await expect(page.locator('#tab-blog')).toBeVisible();
    await expect(page.locator('#tab-news')).toBeVisible();
    await expect(page.locator('#tab-portfolio')).toBeVisible();
  });

  test('first tab is selected by default', async ({ page }) => {
    await expect(page.locator('#tab-ecommerce')).toHaveAttribute('aria-selected', 'true');
    await expect(page.locator('#tab-blog')).toHaveAttribute('aria-selected', 'false');
  });

  test('clicking tab shows corresponding panel', async ({ page }) => {
    await page.locator('#tab-blog').click();

    await expect(page.locator('#preview-blog')).toBeVisible();
    await expect(page.locator('#preview-ecommerce')).toBeHidden();

    await expect(page.locator('#tab-blog')).toHaveAttribute('aria-selected', 'true');
    await expect(page.locator('#tab-ecommerce')).toHaveAttribute('aria-selected', 'false');
  });

  test('tabs use ARIA tablist/tab/tabpanel roles', async ({ page }) => {
    await expect(page.locator('#demo-tabs')).toHaveAttribute('role', 'tablist');
    const tabs = page.locator('[role="tab"]');
    expect(await tabs.count()).toBe(4);

    const panels = page.locator('[role="tabpanel"]');
    expect(await panels.count()).toBe(4);
  });

  test('demo iframe loads for selected tab', async ({ page }) => {
    const iframe = page.locator('#preview-ecommerce iframe');
    await expect(iframe).toBeAttached();
    const src = await iframe.getAttribute('src');
    expect(src).toBe('/demos/ecommerce/index.html');
  });

  test('arrow keys, Home and End move through the tabs', async ({ page }) => {
    await page.locator('#tab-ecommerce').focus();
    for (const [key, id] of [
      ['ArrowRight', 'blog'],
      ['End', 'portfolio'],
      ['ArrowRight', 'ecommerce'],
      ['ArrowLeft', 'portfolio'],
      ['Home', 'ecommerce'],
    ]) {
      await page.keyboard.press(key);
      await expect(page.locator(`#tab-${id}`)).toBeFocused();
      await expect(page.locator(`#tab-${id}`)).toHaveAttribute('aria-selected', 'true');
      await expect(page.locator(`#preview-${id}`)).toBeVisible();
      await expect(page.locator('[role="tabpanel"]:visible')).toHaveCount(1);
    }
  });

  // The figures, the bars and the tables, against the measured data.
  test('every site shows its measured sizes, and bars to scale', async ({ page }) => {
    for (const site of metrics.sites) {
      const r = site.resources;
      const before = r.html.before + r.css.before + r.js.before + r.images.totalJpeg;
      const after = r.html.before + r.css.minified + r.js.minified + r.images.totalAvif;
      const kb = (n: number) => `${(n / 1024).toFixed(1)} KB`;
      const smaller = Math.round((1 - after / before) * 100);

      await expect(page.locator(`#tab-${site.id}`)).toContainText(`${smaller}% smaller`);
      await page.locator(`#tab-${site.id}`).click();
      const panel = page.locator(`#preview-${site.id}`);
      await expect(panel.locator('.pd-num')).toHaveText([kb(before), kb(after)]);
      const [sent, served] = await panel
        .locator('.dm-bar')
        .evaluateAll((bars) => bars.map((b) => b.getBoundingClientRect().width));
      expect(served / sent).toBeCloseTo(after / before, 2);
      await expect(
        page.locator('#optimization-analysis + table tr').filter({ hasText: site.name }),
      ).toContainText(kb(after));
    }
  });

  test('projected numbers are marked, dated and explained', async ({ page }) => {
    const projected = page.locator('#preview-ecommerce .dm-projected');
    await expect(projected).toContainText('Projected, not measured');
    await expect(projected).toContainText('May 2026');
    await expect(projected).toContainText('1.8 s → 0.8 s');
    await expect(projected).toContainText('56 → 90');
    await expect(projected.getByRole('link', { name: 'how' })).toHaveAttribute(
      'href',
      '#methodology',
    );
    // Nowhere else on the page.
    await expect(page.locator('main').getByText('0.8 s', { exact: false })).toHaveCount(1);
  });

  test('the page of a site can be opened on its own', async ({ page }) => {
    await page.locator('#tab-news').click();
    await expect(
      page.locator('#preview-news').getByRole('link', { name: 'Open in new tab' }),
    ).toHaveAttribute('href', '/demos/news/index.html');
    await expect(page.locator('#preview-news iframe')).toHaveAttribute(
      'src',
      '/demos/news/index.html',
    );
  });

  test('the stylesheet is shown as sent and as served', async ({ page }) => {
    await expect(page.locator('#preview-ecommerce .dm-code pre')).toHaveCount(2);
  });

  test('methodology section is visible', async ({ page }) => {
    await expect(page.locator('#methodology')).toBeVisible();
  });

  test('the closing band links to /download/', async ({ page }) => {
    await expect(page.locator('[data-demo-cta] a:has-text("Download")')).toHaveAttribute(
      'href',
      '/download/',
    );
  });
});

test.describe('Demo page fits', () => {
  for (const width of [320, 390, 820, 1440]) {
    test(`every site at ${width}px`, async ({ page }) => {
      await page.setViewportSize({ width, height: 900 });
      await page.goto('/demo/');
      await page.evaluate(() => document.fonts.ready);
      for (const { id } of metrics.sites) {
        await page.locator(`#tab-${id}`).click();
        expect(await sidewaysOverflow(page), id).toBeLessThanOrEqual(0);
        // The page clips its bands, so look at the tables and figures too.
        const over = await page
          .locator(
            `#preview-${id} :is(.pd-num, .dm-table, .dm-bar), #optimization-analysis + table`,
          )
          .evaluateAll(
            (els, w) => els.filter((e) => e.getBoundingClientRect().right > w).length,
            await layoutWidth(page),
          );
        expect(over, id).toBe(0);
      }
    });
  }
});

test.describe('Demo page without JavaScript', () => {
  test.use({ javaScriptEnabled: false });

  test('shows all four sites, one after the other', async ({ page }) => {
    await page.goto('/demo/');
    await expect(page.locator('#demo-tabs')).toBeHidden();
    for (const { id } of metrics.sites) await expect(page.locator(`#preview-${id}`)).toBeVisible();
  });
});
