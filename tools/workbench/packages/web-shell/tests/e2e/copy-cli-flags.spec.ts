// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * "Copy CLI Flags" on the settings page. This file answers the API itself, so
 * the settings are known and the demo worker's are left alone.
 */
import { test, expect } from '@playwright/test';
import { WORKER_DEFAULTS } from '../../src/lib/worker-cli-flags';

test('copies flags for the worker and names settings without one', async ({ page }) => {
  let config: Record<string, unknown> = { ...WORKER_DEFAULTS };
  // The browser has no clipboard on the demo stack's plain http address.
  await page.addInitScript(() => {
    Object.defineProperty(navigator, 'clipboard', {
      value: {
        writeText: async (text: string) => {
          document.documentElement.dataset.copied = text;
        },
      },
    });
  });
  await page.routeWebSocket(/\/v1\/ws\//, () => {});
  await page.route(/\/v1\/(?!ws\/)/, (route) =>
    route.fulfill({
      json: route.request().url().endsWith('/v1/config') ? config : {},
    }),
  );
  const copy = page.getByRole('button', { name: 'Copy CLI Flags' });

  await page.goto('/console/config');
  await copy.click();
  await expect(page.getByText('No settings differ from defaults.')).toBeVisible();

  config = {
    ...config,
    jpeg_quality: 80,
    disable_lazy_load: true,
    cache_mode: 'aggressive',
  };
  await page.reload();
  await copy.click();
  await expect(page.getByText('CLI flags copied to clipboard.')).toContainText(
    'set in pagespeed.json instead: cache_mode.',
  );
  await expect(page.locator('html')).toHaveAttribute(
    'data-copied',
    '--jpeg-quality 80 \\\n  --no-lazy-load-images',
  );

  // The message is announced, and goes away when the settings change.
  const status = page.getByRole('status').filter({ hasText: 'CLI flags copied' });
  await expect(status).toHaveCount(1);
  await page.getByText('Advanced').first().click();
  await page.getByLabel('Mobile Width').first().fill('');
  await expect(status).toHaveCount(0);

  await copy.click();
  await expect(status).toContainText('Without a value, so not copied: mobile_width.');
  await expect(page.locator('html')).toHaveAttribute(
    'data-copied',
    '--jpeg-quality 80 \\\n  --no-lazy-load-images',
  );
});
