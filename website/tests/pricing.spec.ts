// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect } from '@playwright/test';

// /pricing/: the software is free, where to get help, and the address for paid
// support. No price, no plan, no checkout.
test.describe('Pricing page', () => {
  test('answers 200 and says the software is free', async ({ page }) => {
    const res = await page.goto('/pricing/');
    expect(res?.status()).toBe(200);
    await expect(page.locator('main h1')).toHaveText(
      'mod_pagespeed is free, on any number of servers',
    );
    await expect(page.locator('main')).toContainText('open source under the Apache License 2.0');
  });

  test('states no amount, plan or response target, and links no checkout', async ({ page }) => {
    await page.goto('/pricing/');
    const text = await page.locator('main').innerText();
    expect(text).not.toMatch(/[€$£]\s?\d|\bEUR\b|excl\. VAT/);
    expect(text).not.toMatch(/\btiers?\b|Standard support|Priority|Enterprise/i);
    expect(text).not.toMatch(/business (?:day|hour)|response target/i);
    await expect(page.locator('a[href*="onfastspring"]')).toHaveCount(0);
    await expect(page.locator('a[href^="/buy/"]')).toHaveCount(0);
    await expect(page.locator('main form')).toHaveCount(0);
  });

  test('names the groups, the issue tracker and the address for paid support', async ({ page }) => {
    await page.goto('/pricing/');
    const help = page.locator('[data-help-channels]');
    for (const href of [
      'https://groups.google.com/g/mod-pagespeed-discuss',
      'https://groups.google.com/g/ngx-pagespeed-discuss',
      'https://github.com/We-Amp/mod_pagespeed/issues',
      '/security/',
      'mailto:info@modpagespeed.com',
    ]) {
      await expect(help.locator(`a[href="${href}"]`), href).toBeVisible();
    }
    await expect(help.locator('#paid-support')).toContainText(
      'For paid support, write to info@modpagespeed.com',
    );
    await expect(page.locator('#audit a[href="mailto:info@modpagespeed.com"]')).toBeVisible();
    await expect(page.locator('main a[href="/hosting-partners/"]')).toBeVisible();
    await expect(page.locator('main a[href="https://we-amp.com/consulting/"]')).toBeVisible();
  });

  test('FAQPage JSON-LD mirrors the visible FAQ; the only offer is the free software', async ({
    page,
  }) => {
    await page.goto('/pricing/');
    const blocks = await page.locator('script[type="application/ld+json"]').allTextContents();
    const graph = blocks.flatMap((b) => {
      const d = JSON.parse(b);
      return d['@graph'] ?? [d];
    });
    const faq = graph.find((n: { '@type': string }) => n['@type'] === 'FAQPage');
    const visible = await page.locator('#faq details > summary').allInnerTexts();
    expect(visible.length).toBeGreaterThan(0);
    expect(faq.mainEntity.map((q: { name: string }) => q.name)).toEqual(
      visible.map((v) => v.trim()),
    );
    const offers = graph.filter((n: { '@type': string }) => n['@type'] === 'Offer');
    expect(offers).toHaveLength(1);
    expect(offers[0]).toMatchObject({
      price: 0,
      priceCurrency: 'EUR',
      itemOffered: { '@id': 'https://modpagespeed.com/#software' },
    });
    expect(JSON.stringify(graph)).not.toMatch(/OfferCatalog|"SoftwareApplication"/);
  });
});
