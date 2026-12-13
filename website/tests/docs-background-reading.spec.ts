// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The "Background reading" block (src/data/docs-blog-links.ts) renders on a
// docs page that has entries, inside the content column, and is absent on a
// page without entries.

import { test, expect } from '@playwright/test';
import { DOCS_BLOG_LINKS } from '../src/data/docs-blog-links.mjs';

test('renders the background reading block on a page with entries', async ({ page }) => {
  const entries = DOCS_BLOG_LINKS['html-filters'];
  expect(entries.length).toBeGreaterThan(0);
  await page.goto('/docs/html-filters/');
  const block = page.locator('[data-docs-background-reading]');
  await expect(block).toHaveCount(1);
  await expect(block.getByRole('heading', { name: 'Background reading' })).toBeVisible();
  // The block's links to posts; the heading's own text links to the heading.
  const links = block.locator('li').getByRole('link');
  await expect(links).toHaveCount(entries.length);
  for (const [i, entry] of entries.entries()) {
    await expect(links.nth(i)).toHaveAttribute('href', `/blog/${entry.post}/`);
    await expect(block).toContainText(entry.why);
  }
  await expect(block.locator('time')).toHaveCount(entries.length);
  // In the article column, not beside it.
  await expect(page.locator('#doc-content [data-docs-background-reading]')).toHaveCount(1);
});

test('has no background reading block on a page without entries', async ({ page }) => {
  expect(DOCS_BLOG_LINKS['getting-started']).toBeUndefined();
  await page.goto('/docs/getting-started/');
  await expect(page.locator('h1')).toBeVisible();
  await expect(page.locator('[data-docs-background-reading]')).toHaveCount(0);
});

test('labels a post about an experimental feature', async ({ page }) => {
  const entries = DOCS_BLOG_LINKS['install-envoy'];
  const experimental = entries.filter((e) => e.experimental);
  expect(experimental.length).toBeGreaterThan(0);
  await page.goto('/docs/install-envoy/');
  const block = page.locator('[data-docs-background-reading]');
  await expect(block.locator('.badge-accent', { hasText: 'Experimental' })).toHaveCount(
    experimental.length,
  );
  const item = block.locator('li', {
    has: page.locator(`a[href="/blog/${experimental[0].post}/"]`),
  });
  await expect(item.getByText('Experimental', { exact: true })).toBeVisible();
});
