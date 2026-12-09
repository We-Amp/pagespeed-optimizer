// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// An example page's live frames and source diff, as rendered. Each diff row
// prints as one line (the markup around a row's text adds no blank line or
// indent); on a phone one frame shows at a time behind an Original/Optimized
// switch; the line under the frames follows how the filter's effect shows;
// and a frame that has not loaded after the timeout stays, with a "still
// loading" note instead of a claim that the demo host failed.

import { test, expect } from '@playwright/test';

// The demo host is an external origin: hold its requests so the frames never
// load during a test.
test.beforeEach(async ({ page }) => {
  await page.route('**/demo-httpd-1.1.modpagespeed.com/**', () => {});
});
test.afterEach(async ({ page }) => {
  await page.unrouteAll({ behavior: 'ignoreErrors' });
});

for (const slug of ['rewrite_images', 'outline_javascript', 'combine_css']) {
  for (const width of [390, 1440]) {
    test(`/examples/${slug}/ at ${width}: every diff row is one line`, async ({ page }) => {
      await page.setViewportSize({ width, height: 900 });
      await page.goto(`/examples/${slug}/`, { waitUntil: 'domcontentloaded' });
      const rows = await page
        .locator('[aria-labelledby="source-diff-title"] code > div')
        .evaluateAll((els) =>
          els.map((el) => ({
            h: el.getBoundingClientRect().height,
            lh: parseFloat(getComputedStyle(el).lineHeight),
            long: el.classList.contains('diff-row-long'),
            text: el.textContent ?? '',
            // The row holds its text span alone: no whitespace text around it.
            only: el.childNodes.length === 1 && el.firstElementChild?.tagName === 'SPAN',
          })),
        );
      expect(rows.length).toBeGreaterThan(3);
      for (const row of rows) {
        expect(row.only, row.text).toBe(true);
        expect(row.text, row.text).toMatch(/^([-+ ] |…)/);
        if (!row.long) expect(row.h, row.text).toBeLessThanOrEqual(row.lh * 1.6);
      }
    });
  }
}

test('a very long diff row wraps instead of widening the diff', async ({ page }) => {
  await page.setViewportSize({ width: 1440, height: 900 });
  await page.goto('/examples/add_instrumentation/', { waitUntil: 'domcontentloaded' });
  const pre = page.locator('pre[aria-labelledby="source-diff-title"]');
  const { scroll, client } = await pre.evaluate((el) => ({
    scroll: el.scrollWidth,
    client: el.clientWidth,
  }));
  expect(scroll).toBeLessThanOrEqual(client * 1.5);
  await expect(pre.locator('.diff-row-long').first()).toContainText('more characters)');
});

test('the diff sits in a code-block frame with a legend', async ({ page }) => {
  await page.goto('/examples/combine_css/', { waitUntil: 'domcontentloaded' });
  const head = page.locator('figure.code-block.example-diff .code-head');
  await expect(head.locator('.code-lang')).toHaveText('HTML diff');
  await expect(head.locator('[data-diff-legend]')).toContainText('- removed');
  await expect(head.locator('[data-diff-legend]')).toContainText('+ added');
});

test('on a phone one frame shows at a time and the switch changes it', async ({ page }) => {
  await page.setViewportSize({ width: 390, height: 844 });
  await page.goto('/examples/combine_css/', { waitUntil: 'domcontentloaded' });
  const original = page.locator('[data-frame-card="original"]');
  const optimized = page.locator('[data-frame-card="optimized"]');
  const showOriginal = page.getByRole('button', { name: 'Original', exact: true });
  const showOptimized = page.getByRole('button', { name: 'Optimized', exact: true });
  await expect(showOriginal).toHaveAttribute('aria-pressed', 'true');
  await expect(original).toBeVisible();
  await expect(optimized).toBeHidden();
  await showOptimized.click();
  await expect(showOptimized).toHaveAttribute('aria-pressed', 'true');
  await expect(showOriginal).toHaveAttribute('aria-pressed', 'false');
  await expect(optimized).toBeVisible();
  await expect(original).toBeHidden();
  // The buttons are 44px touch targets.
  const box = await showOptimized.boundingBox();
  expect(box!.height).toBeGreaterThanOrEqual(44);
});

test('on a wide screen both frames show and the switch is hidden', async ({ page }) => {
  await page.setViewportSize({ width: 1440, height: 900 });
  await page.goto('/examples/combine_css/', { waitUntil: 'domcontentloaded' });
  await expect(page.locator('[data-frame-card="original"]')).toBeVisible();
  await expect(page.locator('[data-frame-card="optimized"]')).toBeVisible();
  await expect(page.locator('[data-frame-switch]')).toBeHidden();
});

test('the frame links are 44px touch targets', async ({ page }) => {
  await page.setViewportSize({ width: 390, height: 844 });
  await page.goto('/examples/combine_css/', { waitUntil: 'domcontentloaded' });
  const box = await page.locator('#frame-original-open').boundingBox();
  expect(box!.height).toBeGreaterThanOrEqual(44);
});

for (const [slug, kind, text] of [
  ['combine_css', 'requests', 'fewer HTTP requests'],
  ['rewrite_images', 'bytes', 'loads fewer bytes'],
  ['move_css_to_head', 'markup', 'not what it shows'],
  ['lazyload_images', 'browser', 'Your browser loads the optimized frame'],
  ['prioritize_critical_images', 'beacon', 'reports what it rendered'],
  ['hint_preload_subresources', 'header', 'HTTP response headers'],
] as const) {
  test(`/examples/${slug}/: the line under the frames fits a ${kind} effect`, async ({ page }) => {
    await page.goto(`/examples/${slug}/`, { waitUntil: 'domcontentloaded' });
    const caption = page.locator(`[data-frame-caption="${kind}"]`);
    await expect(caption).toContainText(text);
    await expect(caption).not.toContainText('render identically');
  });
}

for (const slug of ['outline_css', 'combine_javascript']) {
  test(`/examples/${slug}/: a trade-off page names the cost under the frames`, async ({ page }) => {
    await page.goto(`/examples/${slug}/`, { waitUntil: 'domcontentloaded' });
    const caption = page.locator('[data-frame-caption]');
    await expect(caption).toContainText('costs in another');
    await expect(caption).not.toContainText('fewer');
    await expect(caption).not.toContainText('is smaller');
  });
}

test('on a phone a filter name breaks only at an underscore', async ({ page }) => {
  await page.setViewportSize({ width: 390, height: 844 });
  await page.goto('/examples/responsive_images/', { waitUntil: 'domcontentloaded' });
  const chips = page.locator('code.filter-chip');
  expect(await chips.count()).toBeGreaterThan(1);
  for (const chip of await chips.all()) {
    // Every line box of the chip ends at an underscore or at the name's end.
    const pieces = await chip.evaluate((el) => {
      const range = document.createRange();
      const text = el.textContent ?? '';
      const lines: string[] = [];
      let top = -1;
      let current = '';
      const walker = document.createTreeWalker(el, NodeFilter.SHOW_TEXT);
      for (let n = walker.nextNode(); n; n = walker.nextNode()) {
        for (let i = 0; i < (n.textContent ?? '').length; i++) {
          range.setStart(n, i);
          range.setEnd(n, i + 1);
          const t = Math.round(range.getBoundingClientRect().top);
          if (top !== -1 && t > top + 2) {
            lines.push(current);
            current = '';
          }
          top = t;
          current += n.textContent![i];
        }
      }
      lines.push(current);
      return { text, lines };
    });
    for (const line of pieces.lines.slice(0, -1)) {
      expect(line.trim(), pieces.text).toMatch(/_$/);
    }
  }
});

test('the timeout announces the still-loading note through a live region', async ({ page }) => {
  await page.clock.install();
  await page.goto('/examples/combine_css/', { waitUntil: 'domcontentloaded' });
  const status = page.locator('[data-frame]').first().locator('[role="status"]');
  await expect(status).toHaveCount(1);
  await expect(status).toHaveText('');
  await page.clock.fastForward(13000);
  await expect(status).toHaveText('Still loading from the live demo host.');
});

test('a frame that has not loaded after the timeout stays, with a still-loading note', async ({
  page,
}) => {
  await page.clock.install();
  await page.goto('/examples/combine_css/', { waitUntil: 'domcontentloaded' });
  await page.clock.fastForward(13000);
  const frame = page.locator('[data-frame]').first();
  await expect(frame.locator('[data-fallback]')).toBeVisible();
  await expect(frame.locator('[data-fallback]')).toContainText('Still loading');
  await expect(frame.locator('[data-iframe]')).toBeVisible();
  // The page loading later clears the note.
  await frame.locator('[data-iframe]').dispatchEvent('load');
  await expect(frame.locator('[data-fallback]')).toBeHidden();
});
