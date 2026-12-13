// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The commercial calls to action follow the reader: support on the docs pages
// read by people who already run the software, the configuration review on the
// migration pages, the checkout facts under the tier cards, and a topic-aware
// closing panel on blog posts.

import { test, expect } from '@playwright/test';

test.describe('docs closing panel', () => {
  test('a configuration page leads with support pricing', async ({ page }) => {
    await page.goto('/docs/configuration/');
    const panel = page.locator('[data-docs-closing]');
    await expect(panel).toHaveAttribute('data-docs-closing', 'support');
    await expect(panel).toContainText(
      'Standard support is a ticket and email channel to the engineers who build mod_pagespeed.',
    );
    await expect(panel).toContainText('first response within 2 business days');
    const pricing = panel.getByRole('link', { name: 'Support pricing' });
    await expect(pricing).toHaveAttribute('href', '/pricing/');
    await expect(pricing).toHaveAttribute('data-umami-event', 'cta_commercial');
    await expect(pricing).toHaveAttribute('data-umami-event-surface', 'docs');
    await expect(panel.getByRole('link', { name: 'Download & run' })).toHaveAttribute(
      'href',
      '/download/',
    );
  });

  test('a migration page offers the configuration review', async ({ page }) => {
    await page.goto('/docs/migrate-from-ngx-pagespeed/');
    const panel = page.locator('[data-docs-closing]');
    await expect(panel).toHaveAttribute('data-docs-closing', 'migrate');
    await expect(panel.locator('[data-config-review]')).toContainText(
      'Moving a production configuration? Standard support includes one review of it.',
    );
    await expect(panel.locator('[data-config-review]')).toContainText('€490');
    await expect(panel.getByRole('link', { name: 'Support pricing' })).toHaveAttribute(
      'href',
      '/pricing/',
    );
  });

  test('the Envoy filter page asks the reader to get in touch', async ({ page }) => {
    await page.goto('/docs/install-envoy/');
    const panel = page.locator('[data-docs-closing]');
    await expect(panel).toHaveAttribute('data-docs-closing', 'envoy');
    await expect(panel).toContainText('PageSpeed for Envoy is experimental and built from source.');
    await expect(panel).toContainText('Contact us before you run it anywhere that matters.');
    await expect(panel.getByRole('link', { name: 'Contact us' })).toHaveAttribute(
      'href',
      '/contact/?topic=envoy',
    );
    await expect(panel.getByRole('link', { name: 'Envoy performance consulting' })).toHaveAttribute(
      'href',
      'https://we-amp.com/consulting/#envoy',
    );
    await expect(panel.getByRole('link', { name: 'Download & run' })).toHaveCount(0);
  });

  test('install pages and the security policy keep the install panel', async ({ page }) => {
    for (const path of ['/docs/getting-started/', '/docs/security/']) {
      await page.goto(path);
      const panel = page.locator('[data-docs-closing]');
      await expect(panel).toHaveAttribute('data-docs-closing', 'install');
      await expect(panel.getByRole('link', { name: 'Download & run' })).toHaveAttribute(
        'href',
        '/download/',
      );
      await expect(panel.getByRole('link', { name: 'What support covers' })).toHaveAttribute(
        'href',
        '/support/',
      );
    }
  });
});

test('the Google PageSpeed module page offers the configuration review', async ({ page }) => {
  await page.goto('/alternatives/google-pagespeed-module/');
  const pitch = page.locator('[data-config-review]');
  await expect(pitch).toHaveCount(1);
  await expect(pitch.getByRole('link', { name: 'Support pricing' })).toHaveAttribute(
    'data-umami-event-surface',
    'alternatives',
  );
});

test('the tier cards state how checkout and ordering work', async ({ page }) => {
  for (const path of ['/pricing/', '/support/']) {
    await page.goto(path);
    const line = page.locator('#tiers [data-checkout-line]');
    await expect(line).toContainText('FastSpring, our reseller and merchant of record');
    await expect(line).toContainText('charges the VAT that applies and issues the invoice');
    await expect(line).not.toContainText('master agreement');
    // The software-for-everyone statement comes first, the checkout mechanics second.
    await expect(page.locator('#tiers [data-same-software] + [data-checkout-line]')).toHaveCount(1);
  }
});

test.describe('blog closing panel', () => {
  test('an Envoy post points at the Envoy filter', async ({ page }) => {
    await page.goto('/blog/envoy-cpu-series/');
    const guide = page.getByRole('link', { name: 'Envoy filter guide' });
    await expect(guide).toHaveAttribute('href', '/docs/install-envoy/');
    await expect(page.locator('main')).toContainText(
      'Contact us before you run it anywhere that matters.',
    );
    await expect(
      page.getByRole('link', { name: 'Envoy performance consulting', exact: true }),
    ).toHaveAttribute('data-umami-event-offer', 'consulting');
  });

  test('other posts point at the install page and support pricing', async ({ page }) => {
    await page.goto('/blog/why-i-rebuilt-mod-pagespeed/');
    const main = page.locator('main');
    await expect(main).not.toContainText('Docker Compose in 5 minutes');
    await expect(main.getByRole('link', { name: 'Download & run' }).last()).toHaveAttribute(
      'href',
      '/download/',
    );
    const pricing = main.getByRole('link', { name: 'Support pricing' }).last();
    await expect(pricing).toHaveAttribute('data-umami-event', 'cta_commercial');
    await expect(pricing).toHaveAttribute('data-umami-event-surface', 'blog');
  });
});
