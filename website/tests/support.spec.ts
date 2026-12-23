// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect } from '@playwright/test';

// /support/ says where to get help (groups, GitHub issues, security reports, paid
// support by email), what is signed today and how to verify it.
test.describe('Support page', () => {
  test.beforeEach(async ({ page }) => {
    const res = await page.goto('/support/');
    expect(res?.status()).toBe(200);
  });

  test('title, description and H1', async ({ page }) => {
    const title = await page.title();
    expect(title.length).toBeLessThanOrEqual(60);
    expect(title).toContain('mod_pagespeed');
    expect(title).not.toMatch(/mod_pagespeed 2\.1(?!\.)/);
    const description = await page.locator('meta[name="description"]').getAttribute('content');
    expect(description!.length).toBeLessThanOrEqual(155);
    await expect(page.getByRole('heading', { level: 1 })).toHaveCount(1);
  });

  test('renders every section', async ({ page }) => {
    for (const id of [
      'help',
      'paid-support',
      'hardened-builds',
      'verify',
      'existing-customers',
      'faq',
    ]) {
      await expect(page.locator(`#${id}`), `#${id}`).toBeVisible();
    }
  });

  test('names the groups, the issue tracker, the security policy and the address', async ({
    page,
  }) => {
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
    // No promise that a question in the groups is answered.
    await expect(help).toContainText('an answer is not guaranteed');
    await expect(help.locator('#paid-support')).toContainText(
      'For paid support, write to info@modpagespeed.com',
    );
  });

  test('signed artifacts say only what ships today', async ({ page }) => {
    const section = page.locator('#hardened-builds');
    await expect(section).toContainText('GPG-signed');
    await expect(section).toContainText('SHA256SUMS');
    await expect(section).toContainText('SPDX');
    await expect(section).toContainText('cosign');
    await expect(section).toContainText('SBOM and VEX');
    await expect(section).toContainText(
      'Every release from 2.6.0 on carries its SPDX SBOM and VEX',
    );
    await expect(page.locator('main')).not.toContainText('can ask us to send the copy');
    await expect(section).not.toContainText('custom build targets');
    // Security fixes reach everyone at once; no private repository is offered.
    await expect(section).toContainText('reach everyone at the same time');
    await expect(section).not.toContainText('private package repository');
    await expect(section).not.toContainText('before the public release');
    await expect(section).not.toContainText('ahead of the public release');
    await expect(section).not.toContainText('hardened build pipeline');
    // The packages carry no per-build signed SBOM or provenance claim.
    await expect(section).not.toContainText('signed SBOM');
    await expect(section).not.toContainText('with every build');
    const recipe = await page.locator('#verify pre code').innerText();
    expect(recipe.trim().split('\n')).toHaveLength(8);
    expect(recipe).toContain('gpg --show-keys --with-fingerprint');
    expect(recipe).toContain('signed-by=');
    // Each key checked by its full fingerprint, for its own purpose.
    expect(recipe).toContain('DF00 E296 BE91 41CE A541  1346 F50D 6054 F107 12A0');
    expect(recipe).toContain('411D EFDB 5713 51D2 B25A  EFCC 9C02 B5BD CCE7 5313');
    // The release signature is checked against a keyring holding only the release key.
    expect(recipe).toContain('gpgv --keyring ./release.gpg SHA256SUMS.asc SHA256SUMS');
    expect(recipe).not.toContain('gpg --verify');
    expect(recipe).toContain('sha256sum --check');
    // The 1.x key (being revoked) is never linked as a current key.
    await expect(page.locator('a[href*="weamp-pkg-public.asc"]')).toHaveCount(0);
  });

  test('no price, tier, response target or checkout link', async ({ page }) => {
    const text = await page.locator('main').innerText();
    expect(text).not.toMatch(/[€$£]\s?\d|\bEUR\b|excl\. VAT/);
    expect(text).not.toMatch(/\btiers?\b|Standard support|Priority|Enterprise/i);
    expect(text).not.toMatch(/business (?:day|hour)|response target/i);
    await expect(page.locator('a[href*="onfastspring"]')).toHaveCount(0);
    await expect(page.locator(`a[href*="${['sales', 'we-amp.com'].join('@')}"]`)).toHaveCount(0);
  });

  test('existing customers are routed to the transfer topic', async ({ page }) => {
    await expect(
      page.locator('#existing-customers a[href="/contact/?topic=iispeed-transfer"]'),
    ).toBeVisible();
  });

  test('FAQ has three questions and the FAQPage JSON-LD mirrors them', async ({ page }) => {
    const visible = (await page.locator('#faq details > summary').allInnerTexts()).map((t) =>
      t.trim(),
    );
    expect(visible).toHaveLength(3);
    const blocks = await page.locator('script[type="application/ld+json"]').allTextContents();
    const faq = blocks.map((b) => JSON.parse(b)).find((d) => d['@type'] === 'FAQPage');
    expect(faq).toBeTruthy();
    expect(faq.mainEntity.map((q: { name: string }) => q.name)).toEqual(visible);
    for (const q of faq.mainEntity) {
      expect(q.acceptedAnswer.text).not.toMatch(/<[^>]+>/);
    }
  });

  test('the paid-support address carries cta_commercial', async ({ page }) => {
    const cta = page.locator('#paid-support a[href="mailto:info@modpagespeed.com"]');
    await expect(cta).toHaveAttribute('data-umami-event', 'cta_commercial');
    await expect(cta).toHaveAttribute('data-umami-event-offer', 'support');
    await expect(cta).toHaveAttribute('data-umami-event-surface', 'support');
  });
});
