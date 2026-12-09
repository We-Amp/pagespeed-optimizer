// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The configuration samples on the server landing pages are copied as they
// are, so they must not leave the admin console open: every nginx server block
// with `pagespeed on` serves it, and only the include limits it to localhost.
import { expect, test } from '@playwright/test';

test('/nginx/ server block restricts the admin pages', async ({ page }) => {
  await page.goto('/nginx/');
  const sample = page.locator('main pre', { hasText: 'pagespeed on;' });
  await expect(sample).toHaveCount(1);
  await expect(sample).toContainText('include /etc/nginx/snippets/pagespeed_admin_localhost.conf;');
});

test('/apache/ and /iis/ samples do not open the admin pages', async ({ page }) => {
  for (const url of ['/apache/', '/iis/']) {
    await page.goto(url);
    const text = (await page.locator('main pre').allTextContents()).join('\n');
    expect(text, url).not.toMatch(/InfoUrlsLocalOnly\s+off|Require all granted|AdminDomains/i);
  }
});
