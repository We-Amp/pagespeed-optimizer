// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect, type Page } from '@playwright/test';
import AxeBuilder from '@axe-core/playwright';
import { mockScan, startScan } from './helpers/scan-mock';

// /ai-readability/ and its tool pages answer one question: the AI readability
// result comes first, Speed and Risk & SEO are secondary rows, accessibility is
// an ungraded row, and the other focused checks are offered with the address.
// /analyze/ keeps three equal tiles.

const tops = (page: Page, selectors: string[]) =>
  page.evaluate(
    (qs) => qs.map((q) => document.querySelector(q)!.getBoundingClientRect().top),
    selectors,
  );

test.describe('the checker answers one question', () => {
  test('the AI readability result comes first; Speed and Risk & SEO are rows under it', async ({
    page,
  }) => {
    await mockScan(page, 'full');
    await startScan(page, true, '/ai-readability/');
    const order = await tops(page, [
      '[data-scan-tile="airead"]',
      '[data-scan-steps]',
      '[data-scan-also-check]',
      '[data-scan-tile="speed"]',
      '[data-scan-tile="risk"]',
    ]);
    expect([...order].sort((a, b) => a - b)).toEqual(order);
    await expect(page.locator('.scan-secondary-label')).toHaveText('Also on this page');
    // The headline speaks about AI readability only.
    await expect(page.locator('[data-scan-health]')).not.toContainText('areas');
    // Accessibility and Speed are not next steps here.
    await expect(page.locator('[data-scan-step="speed"]')).toHaveCount(0);
    await expect(page.locator('[data-scan-step="accessibility"]')).toHaveCount(0);
  });

  test('panels open on their own, so a secondary row never closes the answer', async ({ page }) => {
    await mockScan(page, 'full');
    await startScan(page, true, '/ai-readability/');
    await page.click('[data-scan-tile="airead"]');
    await page.click('[data-scan-tile="speed"]');
    await expect(page.locator('[data-scan-panel="airead"]')).toBeVisible();
    await expect(page.locator('[data-scan-panel="speed"]')).toBeVisible();
  });

  test('accessibility is an ungraded row', async ({ page }) => {
    await mockScan(page, 'full');
    await startScan(page, true, '/ai-readability/');
    await page.click('[data-scan-tile="airead"]');
    const row = page.locator('[data-scan-ungraded] [data-scan-a11y]');
    await expect(row).toContainText('Not graded');
    await expect(row).toContainText('Accessibility: 7 issues found by automated checks');
  });

  test('"Also check" links carry the checked address to the other tools', async ({ page }) => {
    await mockScan(page, 'full');
    await startScan(page, true, '/ai-readability/');
    const links = page.locator('[data-scan-also-check] a');
    await expect(links).toHaveText(['robots.txt', 'llms.txt', 'JSON-LD', 'Markdown']);
    const href = await links.first().getAttribute('href');
    expect(href).toBe('/ai-readability/robots-txt/?url=https%3A%2F%2Fstudio.example.org%2F');
  });

  test('a scan that fails says so in the headline and offers no other checks', async ({ page }) => {
    await page.route('**/ai-readability/api/scan**', (r) =>
      r.fulfill({ status: 502, contentType: 'text/html', body: 'bad gateway' }),
    );
    await page.route('**/psi/v5/runPagespeed**', (r) => r.fulfill({ status: 429, body: '{}' }));
    await page.goto('/ai-readability/?url=https://example.com');
    await expect(page.locator('[data-scan-health]')).toHaveText(
      'We could not check this page for AI readability.',
    );
    await expect(page.locator('[data-scan-also-check]')).toBeHidden();
  });

  test('a result without a grade shows no letter and no score', async ({ page }) => {
    await mockScan(page, 'ungraded');
    await startScan(page, true, '/ai-readability/');
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-value]')).toHaveText(
      'No grade',
    );
  });

  test('the data notice is one line with the full text one tap away', async ({ page }) => {
    await page.goto('/ai-readability/');
    const notice = page.locator('[data-scan-notice]');
    await expect(notice.locator('summary')).toHaveText('What we fetch and what we keep');
    await expect(notice).not.toHaveAttribute('open', '');
    await expect(notice.getByText('GPTBot')).toBeHidden();
    await notice.locator('summary').click();
    await expect(notice.getByText('GPTBot')).toBeVisible();
    await expect(notice.getByRole('link', { name: 'Privacy policy' })).toBeVisible();
    // /analyze/ keeps its notice as it was.
    await page.goto('/analyze/');
    await expect(page.locator('[data-scan-notice]')).toHaveCount(0);
  });

  test('/analyze/ keeps three equal tiles, Speed first', async ({ page }) => {
    await mockScan(page, 'full');
    await startScan(page);
    await expect(page.locator('.scan-secondary-label')).toHaveCount(0);
    const order = await tops(page, [
      '[data-scan-tile="speed"]',
      '[data-scan-tile="airead"]',
      '[data-scan-tile="risk"]',
    ]);
    expect(order[0]).toBe(order[1]);
    expect(order[1]).toBe(order[2]);
  });
});

test.describe('a tool page leads with its lens', () => {
  test('the lens comes first, then one row for the full result', async ({ page }) => {
    await mockScan(page, 'full');
    await page.goto('/ai-readability/robots-txt/?url=https://studio.example.org');
    await expect(page.locator('[data-scan-also-check]')).toBeVisible({ timeout: 15000 });
    await expect(page.locator('[data-scan-tile="airead"] .scan-tile-name')).toHaveText(
      'Full AI readability result',
    );
    await expect(page.locator('[data-scan-steps]')).toBeHidden();
    // The steps are not shown here, so the headline does not point at them.
    await expect(page.locator('[data-scan-health]')).toHaveText(
      '2 things to improve. The full result is below.',
    );
    const order = await tops(page, [
      '[data-scan-lens]',
      '[data-scan-tile="airead"]',
      '[data-scan-also-check]',
      '[data-scan-tile="speed"]',
    ]);
    expect([...order].sort((a, b) => a - b)).toEqual(order);
    // The page's own tool is not offered again.
    await expect(page.locator('[data-scan-also-check] a')).toHaveText([
      'llms.txt',
      'JSON-LD',
      'Markdown',
    ]);
  });
});

for (const fixture of ['full', 'ungraded'] as const) {
  test(`axe: the one-question result (${fixture}) with every panel open`, async ({ page }) => {
    await mockScan(page, fixture);
    await startScan(page, true, '/ai-readability/');
    for (const id of ['airead', 'speed', 'risk']) await page.click(`[data-scan-tile="${id}"]`);
    await page.evaluate(() =>
      Promise.all(document.getAnimations().map((a) => a.finished.catch(() => null))),
    );
    // A control that happens to be scrolled under the sticky header counts as covered.
    await page.evaluate(() => window.scrollTo({ top: 0, behavior: 'instant' }));
    const results = await new AxeBuilder({ page })
      .include('[data-scan-results]')
      .withTags(['wcag2a', 'wcag2aa', 'wcag21a', 'wcag21aa', 'wcag22aa'])
      .analyze();
    expect(results.violations.map((v) => `${v.id}: ${v.nodes[0]?.target.join(' ')}`)).toEqual([]);
  });
}
