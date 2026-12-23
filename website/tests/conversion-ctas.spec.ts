// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The calls to action follow the reader: help on the docs pages read by people
// who already run the software, and a topic-aware closing panel on blog posts.

import { test, expect } from '@playwright/test';

test.describe('docs closing panel', () => {
  test('configuration and migration pages lead with where to get help', async ({ page }) => {
    for (const path of ['/docs/configuration/', '/docs/migrate-from-ngx-pagespeed/']) {
      await page.goto(path);
      const panel = page.locator('[data-docs-closing]');
      await expect(panel, path).toHaveAttribute('data-docs-closing', 'support');
      await expect(panel, path).toContainText('Ask in the Google Groups');
      await expect(panel, path).not.toContainText(/€|Standard support|first response/i);
      const help = panel.getByRole('link', { name: 'Get help' });
      await expect(help).toHaveAttribute('href', '/support/');
      await expect(help).toHaveAttribute('data-umami-event', 'cta_commercial');
      await expect(help).toHaveAttribute('data-umami-event-surface', 'docs');
      await expect(panel.getByRole('link', { name: 'Download & run' })).toHaveAttribute(
        'href',
        '/download/',
      );
    }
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
      await expect(panel.getByRole('link', { name: 'Get help' })).toHaveAttribute(
        'href',
        '/support/',
      );
    }
  });
});

test('the Google PageSpeed module page no longer sells a configuration review', async ({
  page,
}) => {
  await page.goto('/alternatives/google-pagespeed-module/');
  await expect(page.locator('[data-config-review]')).toHaveCount(0);
  await expect(page.locator('main a[href="/support/"]').first()).toHaveText(/Get help/);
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

  test('other posts point at the install page and the support page', async ({ page }) => {
    await page.goto('/blog/why-i-rebuilt-mod-pagespeed/');
    const main = page.locator('main');
    await expect(main).not.toContainText('Docker Compose in 5 minutes');
    await expect(main.getByRole('link', { name: 'Download & run' }).last()).toHaveAttribute(
      'href',
      '/download/',
    );
    const help = main.getByRole('link', { name: 'Get help' }).last();
    await expect(help).toHaveAttribute('href', '/support/');
    await expect(help).toHaveAttribute('data-umami-event', 'cta_commercial');
    await expect(help).toHaveAttribute('data-umami-event-surface', 'blog');
  });
});
