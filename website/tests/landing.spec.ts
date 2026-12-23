// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect, type Page } from '@playwright/test';
import { PSI_HOME_AUDITS, psiAuditName } from '../src/data/psi-mps-mapping';
import { layoutWidth, sidewaysOverflow } from './helpers/layout-width';

const HEADLINE = 'mod_pagespeed, the PageSpeed module for nginx and Apache';

// The heading's height, and the right edge of its widest line.
const headline = (page: Page) =>
  page.evaluate(() => {
    const h1 = document.querySelector<HTMLElement>('main h1')!;
    const words = [...h1.querySelectorAll('.w')].map((w) => w.getBoundingClientRect().right);
    return {
      height: h1.offsetHeight,
      hero: h1.closest('section')!.offsetHeight,
      right: Math.max(...words),
      weights: [...h1.querySelectorAll('.w')].map((w) => Number(getComputedStyle(w).fontWeight)),
    };
  });

test.describe('Landing page', () => {
  test.beforeEach(async ({ page }) => {
    await page.goto('/');
  });

  test('the headline names the product and the servers', async ({ page }) => {
    await expect(page.locator('main h1')).toHaveText(HEADLINE);
  });

  test('the hero buttons lead to install, upgrade and the page test', async ({ page }) => {
    const hero = page.locator('main section').first();
    const link = (name: string) => hero.getByRole('link', { name, exact: true });
    await expect(link('Install')).toHaveAttribute('href', '/download/');
    await expect(link('Upgrade from 1.x')).toHaveAttribute('href', '/docs/upgrade/');
    await expect(link('Test a page')).toHaveAttribute('href', '/analyze/');
    await expect(link('install recipes')).toHaveAttribute('href', '/recipes/README.md');
  });

  test('lists the named audits, each linked to the audit map', async ({ page }) => {
    const items = page.locator('section[aria-labelledby="lighthouse-audits"] li a');
    await expect(items).toHaveText(PSI_HOME_AUDITS.map((m) => psiAuditName(m)));
    for (const a of await items.all()) {
      await expect(a).toHaveAttribute('href', /^\/pagespeed-insights\/#/);
    }
  });

  test('the page test sends the address to the analyzer', async ({ page }) => {
    const form = page.locator('main form');
    await expect(form).toHaveAttribute('action', '/analyze/');
    const input = page.getByLabel('Page address');
    await expect(input).toHaveAttribute('name', 'url');
    await expect(input).toHaveAttribute('type', 'url');
  });

  test('all page links have valid hrefs', async ({ page }) => {
    const hrefs = await page
      .locator('main a[href^="/"]')
      .evaluateAll((els) => els.map((el) => el.getAttribute('href')));
    expect(hrefs.length).toBeGreaterThan(20);
    for (const href of hrefs) expect(href).toMatch(/^\/[a-z]/);
  });

  test('page has correct title', async ({ page }) => {
    await expect(page).toHaveTitle(/PageSpeed module for nginx and Apache: mod_pagespeed$/i);
  });

  test('page has correct meta description', async ({ page }) => {
    const desc = page.locator('meta[name="description"]');
    await expect(desc).toHaveAttribute('content', /maintained again/i);
  });

  test('the console section shows a dated picture and links to the console', async ({ page }) => {
    const section = page.locator('section[data-live-console]');
    await expect(section.locator('h2')).toContainText('the admin console is public');
    await expect(section.locator('img')).toHaveAttribute('alt', /admin console/);
    // The caption carries the date and says where the savings come from.
    await expect(section).toContainText('22 December 2026');
    await expect(section).toContainText('come from our demo host');
    await expect(section.getByRole('link', { name: 'Open the console' })).toHaveAttribute(
      'href',
      'https://we-amp.com/pagespeed_global_admin/',
    );
  });

  test('help is two groups and one address', async ({ page }) => {
    const main = page.locator('main');
    for (const group of ['mod-pagespeed-discuss', 'ngx-pagespeed-discuss']) {
      await expect(main.getByRole('link', { name: group })).toHaveAttribute(
        'href',
        `https://groups.google.com/g/${group}`,
      );
    }
    await expect(main.locator('a[href="mailto:info@modpagespeed.com"]')).toHaveCount(1);
  });
});

test.describe('the "As sent / As served" switch', () => {
  for (const width of [768, 1024, 1440]) {
    test(`moves nothing and fits at ${width}px`, async ({ page }) => {
      await page.setViewportSize({ width, height: 900 });
      await page.emulateMedia({ reducedMotion: 'reduce' });
      await page.goto('/');
      await page.evaluate(() => document.fonts.ready);
      const served = await headline(page);
      expect(served.weights[0]).toBe(900);
      expect(served.weights.at(-1)).toBe(287);

      await page.getByRole('radio', { name: 'As sent' }).check({ force: true });
      await expect(page.locator('main h1 .w8')).toHaveCSS('font-weight', '900');
      const sent = await headline(page);
      expect(new Set(sent.weights)).toEqual(new Set([900]));
      expect(sent.height).toBe(served.height);
      expect(sent.hero).toBe(served.hero);
      expect(sent.right).toBeLessThanOrEqual(await layoutWidth(page));
      expect(await sidewaysOverflow(page)).toBeLessThanOrEqual(0);
    });
  }

  // The words are measured, not the line box, which is as wide as the page. The
  // text above the switch counts too: it is beside one line and under another.
  for (const width of [1024, 1100, 1180, 1279, 1280, 1366, 1440, 1600, 1920]) {
    test(`keeps clear of the headline at ${width}px`, async ({ page }) => {
      await page.setViewportSize({ width, height: 900 });
      await page.emulateMedia({ reducedMotion: 'reduce' });
      await page.goto('/');
      await page.evaluate(() => document.fonts.ready);
      for (const [name, weight] of [
        ['As sent', '900'],
        ['As served', '287'],
      ]) {
        await page.getByRole('radio', { name }).check({ force: true });
        await expect(page.locator('main h1 .w8')).toHaveCSS('font-weight', weight);
        const gaps = await page.evaluate(() => {
          const box = document.querySelector('.hm-switch')!.getBoundingClientRect();
          return [...document.querySelectorAll('.hm-line')].map((line) => {
            const text = line.lastElementChild!.getBoundingClientRect();
            const { top, bottom } = line.getBoundingClientRect();
            return Math.max(box.left - text.right, box.top - bottom, top - box.bottom);
          });
        });
        expect(Math.min(...gaps), `${name}: ${gaps}`).toBeGreaterThanOrEqual(12);
      }
    });
  }

  test('works from the keyboard', async ({ page }) => {
    await page.goto('/');
    await page.getByRole('radio', { name: 'As served' }).focus();
    await page.keyboard.press('ArrowLeft');
    await expect(page.getByRole('radio', { name: 'As sent' })).toBeChecked();
    await expect(page.locator('main h1 .w8')).toHaveCSS('font-weight', '900');
    await page.keyboard.press('ArrowRight');
    await expect(page.locator('main h1 .w8')).toHaveCSS('font-weight', '287');
  });

  test('does not animate under reduced motion', async ({ page }) => {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    await page.goto('/');
    const duration = await page
      .locator('main h1 .w8')
      .evaluate((el) => parseFloat(getComputedStyle(el).transitionDuration));
    expect(duration).toBeLessThan(0.001);
  });
});

test.describe('without JavaScript', () => {
  test.use({ javaScriptEnabled: false });

  test('opens as served, and both pickers work', async ({ page }) => {
    await page.goto('/');
    await expect(page.getByRole('radio', { name: 'As served' })).toBeChecked();
    await expect(page.locator('main h1 .w8')).toHaveCSS('font-weight', '287');

    const install = page.locator('section[aria-labelledby="install"]');
    const lists = install.locator('ol');
    await expect(lists).toHaveCount(4);
    await expect(lists.filter({ visible: true })).toHaveCount(1);
    await expect(lists.filter({ visible: true })).toContainText(
      'sudo apt-get install nginx-module-pagespeed',
    );
    await install.getByRole('radio', { name: 'Apache' }).click();
    await install.getByRole('radio', { name: 'AlmaLinux and RHEL' }).click();
    await expect(lists.filter({ visible: true })).toHaveCount(1);
    await expect(lists.filter({ visible: true })).toContainText('sudo dnf install mod-pagespeed');
  });
});
