// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// What a screen reader is given on the home page (Chromium's accessibility
// tree): the headline is one phrase, link names do not read arrow glyphs,
// links open in the same tab, and the page has a few named regions rather
// than one per section and per command.

import { test, expect } from '@playwright/test';
import { axQuery, gotoSettled } from './helpers/ax-tree';

const squash = (s: string) => s.replace(/\s+/g, ' ').trim();

test.describe('home page accessible names', () => {
  test('the headline is read as one phrase', async ({ page }) => {
    await gotoSettled(page, '/');
    const [h1] = await axQuery(page, 'main', 'heading');
    expect(squash(h1.name)).toBe('mod_pagespeed, the PageSpeed module for nginx and Apache');
  });

  test('no link in the page body reads an arrow glyph', async ({ page }) => {
    await page.setViewportSize({ width: 1440, height: 900 });
    await gotoSettled(page, '/');
    const names = (await axQuery(page, 'main', 'link')).map((l) => l.name);
    expect(names.length).toBeGreaterThan(10);
    expect(names.filter((n) => /[←-⇿⤀-⥿]/.test(n))).toEqual([]);
  });

  test('citation links open in the same tab', async ({ page }) => {
    await gotoSettled(page, '/');
    const blank = await page
      .locator('main a[target="_blank"]')
      .evaluateAll((els) => els.map((e) => e.getAttribute('href')));
    expect(blank).toEqual([]);
    expect(await page.locator('main a[href*="builtwith.com"]').count()).toBeGreaterThan(0);
  });

  test('a few named regions, not one per section', async ({ page }) => {
    await gotoSettled(page, '/');
    const regions = (await axQuery(page, 'main', 'region')).map((r) => squash(r.name));
    expect(regions).toEqual([
      'Lighthouse and PageSpeed audits, fixed on the server',
      'Install',
      'Readable for AI agents',
      'Our own sites run on it, and the admin console is public.',
      'Upgrading from 1.x or ngx_pagespeed',
    ]);
  });
});
