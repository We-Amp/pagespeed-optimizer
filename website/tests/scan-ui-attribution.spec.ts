// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect } from '@playwright/test';
import { mockScan, startScan } from './helpers/scan-mock';
import { stubUmami, trackedEvents } from './helpers/umami';

// The attribution block under a result, the bookmarklet, the noindex tag on
// every result state and the properties of the ai-scan event. The scanner and
// PageSpeed Insights are mocked.

const robots = (page: import('@playwright/test').Page) =>
  page.locator('meta[name="robots"]').getAttribute('content');

test.describe('scan result: attribution, bookmarklet, noindex', () => {
  test('the result carries the project, repository and sponsor links', async ({ page }) => {
    await mockScan(page, 'full');
    await startScan(page);
    const block = page.locator('[data-scan-attribution]');
    await expect(block).toBeVisible();
    await expect(block.getByRole('heading')).toHaveText('From the mod_pagespeed project');
    await expect(block.getByRole('link', { name: 'mod_pagespeed' })).toHaveAttribute('href', '/');
    await expect(block.getByRole('link', { name: 'the source code on GitHub' })).toHaveAttribute(
      'href',
      'https://github.com/We-Amp/mod_pagespeed',
    );
    await expect(
      block.getByRole('link', { name: 'sponsor the project on GitHub' }),
    ).toHaveAttribute('href', 'https://github.com/sponsors/We-Amp');
  });

  test('"Check another site" empties the field and focuses it', async ({ page }) => {
    await mockScan(page, 'full');
    await startScan(page);
    await page.locator('[data-scan-again]').click();
    await expect(page.locator('#scan-url')).toHaveValue('');
    await expect(page.locator('#scan-url')).toBeFocused();
  });

  test('the landing page is indexable; a result is not', async ({ page }) => {
    await stubUmami(page);
    await page.goto('/ai-readability/');
    expect(await page.locator('meta[name="robots"]').count()).toBe(0);
    await mockScan(page, 'full');
    await page.fill('#scan-url', 'studio.example.org');
    await page.click('#scan-submit');
    await expect(page.locator('meta[name="robots"]')).toHaveCount(1);
    expect(await robots(page)).toBe('noindex,follow');
  });

  test('a ?url= link is noindex from the first paint', async ({ page }) => {
    await mockScan(page, 'full');
    await stubUmami(page);
    await page.goto('/ai-readability/?url=studio.example.org');
    expect(await robots(page)).toBe('noindex,follow');
  });

  test('the ai-scan event names the mode, the page, the route and the tool', async ({ page }) => {
    await mockScan(page, 'full');
    await startScan(page);
    const scan = (await trackedEvents(page)).find((e) => e.name === 'ai-scan');
    expect(scan).toBeTruthy();
    expect(scan!.data).toMatchObject({
      mode: 'page',
      source_path: '/ai-readability/',
      tool: 'checker',
    });
    expect(typeof scan!.data.route).toBe('string');
  });

  test('the bookmarklet opens the checker with the current address', async ({ page }) => {
    await stubUmami(page);
    await page.goto('/ai-readability/');
    const link = page.locator('[data-bookmarklet]');
    const href = (await link.getAttribute('href')) ?? '';
    expect(href.startsWith('javascript:')).toBe(true);
    expect(href).toContain('/ai-readability/?src=bm&url=');
    expect(href).toContain('encodeURIComponent(location.href)');
    // Clicked here it does not run; it says to drag it instead.
    await link.click();
    await expect(page.locator('[data-bookmarklet-hint]')).toBeVisible();
    await expect(page).toHaveURL(/\/ai-readability\/$/);
  });

  test('a run from the bookmarklet is counted once and src leaves the address', async ({
    page,
  }) => {
    await mockScan(page, 'full');
    await stubUmami(page);
    await page.goto('/ai-readability/?src=bm&url=https%3A%2F%2Fstudio.example.org%2F');
    await expect(page.locator('[data-scan-tile="airead"]')).not.toHaveAttribute(
      'data-state',
      'checking',
      { timeout: 15000 },
    );
    const events = await trackedEvents(page);
    expect(events.filter((e) => e.name === 'airead-bookmarklet')).toEqual([
      { name: 'airead-bookmarklet', data: { tool: 'checker' } },
    ]);
    expect(page.url()).not.toContain('src=bm');
    expect(page.url()).toContain('url=');
  });
});
