// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect } from '@playwright/test';

test.describe('Landing page', () => {
  test.beforeEach(async ({ page }) => {
    await page.goto('/');
  });

  test('renders hero section with headline', async ({ page }) => {
    const h1 = page.locator('main h1').first();
    await expect(h1).toContainText('Lighthouse 56 to 90 on our demo store.');
    await expect(h1).toContainText('On your own servers.');
  });

  test('hero CTA buttons link correctly', async ({ page }) => {
    // Primary CTA names the action the click delivers ("Download & run") instead
    // of promising a trial start that actually happens in the admin console post-install.
    const hero = page.locator('main section').first();
    const startTrial = hero.locator('a:has-text("Download")').first();
    await expect(startTrial).toHaveAttribute('href', '/download/');

    const seeDemo = hero.locator('a:has-text("See the demo")').first();
    await expect(seeDemo).toHaveAttribute('href', '/demo/');
  });

  test('feature cards are visible (6 cards)', async ({ page }) => {
    await expect(
      page.locator('h3:has-text("WebP, AVIF and resized variants, up to 37 per image")'),
    ).toBeVisible();
    await expect(page.locator('h3:has-text("Critical CSS inlined in the head")')).toBeVisible();
    await expect(
      page.locator('h3:has-text("Cache hits are a pointer, not a pipeline")'),
    ).toBeVisible();
    await expect(page.locator('h3:has-text("Self-hosted by design")')).toBeVisible();
    await expect(page.locator('h3:has-text("Deliberately conservative")')).toBeVisible();
    await expect(page.locator('h3:has-text("The right bytes for every client")')).toBeVisible();
  });

  test('how-it-works section renders 3 steps', async ({ page }) => {
    await expect(
      page.locator('h2:has-text("Install it, turn on filters, check the headers")'),
    ).toBeVisible();
    await expect(page.locator('h3:has-text("Install")')).toBeVisible();
    await expect(page.locator('h3:has-text("Tell it what to optimize")')).toBeVisible();
    await expect(page.locator('h3:has-text("Check the response headers")')).toBeVisible();
  });

  test('bottom CTA section is visible', async ({ page }) => {
    // Bottom CTA: "Download & run" plus the analyzer, and a link to support pricing.
    // The band's full-cyan background is retired (one cyan fill per viewport);
    // the CTA now lives in a card-featured panel labelled by #s-cta.
    const ctaSection = page.locator('section[aria-labelledby="s-cta"]');
    await expect(ctaSection.locator('h2')).toBeVisible();
    await expect(ctaSection.locator('a:has-text("Download")')).toHaveAttribute(
      'href',
      '/download/',
    );
    await expect(ctaSection.locator('a:has-text("Test a page")')).toHaveAttribute(
      'href',
      '/analyze/',
    );
    await expect(ctaSection.locator('a:has-text("Support pricing")')).toHaveAttribute(
      'href',
      '/pricing/',
    );
  });

  test('all CTA links have valid hrefs', async ({ page }) => {
    const ctaLinks = page.locator('main a[href^="/"]');
    const hrefs = await ctaLinks.evaluateAll((els) => els.map((el) => el.getAttribute('href')));
    for (const href of hrefs) {
      expect(href).toBeTruthy();
      expect(href).toMatch(/^\//);
    }
  });

  test('page has correct title', async ({ page }) => {
    await expect(page).toHaveTitle(/PageSpeed module for nginx and Apache: mod_pagespeed$/i);
  });

  test('page has correct meta description', async ({ page }) => {
    const desc = page.locator('meta[name="description"]');
    await expect(desc).toHaveAttribute('content', /maintained again/i);
  });

  test('running-on-our-own-sites section shows the live console', async ({ page }) => {
    const section = page.locator('section[data-live-console]');
    await expect(section.locator('h2')).toHaveText('Running on our own sites');
    // The console Overview is shown as readouts (no screenshot), titled as a
    // dated snapshot, with the "public on purpose" note in the caption.
    await expect(section.locator('img')).toHaveCount(0);
    const panel = section.locator('[data-ui="readout-panel"]');
    await expect(panel.locator('[data-ui="readout"]')).toHaveCount(3);
    await expect(panel).toContainText('1.53 MB');
    await expect(panel).toContainText('Snapshot · admin console · November 2026');
    await expect(panel).toContainText('18 of 24');
    await expect(panel.locator('figcaption')).toContainText('public on purpose');
    const link = section.locator('a[href="https://we-amp.com/pagespeed_global_admin/"]');
    await expect(link).toHaveText('Open the live console');
  });
});
