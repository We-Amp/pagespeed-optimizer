// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * The URL inspector on a worker that is open for reading without the API
 * token, and so hides the query values of URLs.
 *
 * The demo stack adds a token to every request, so this file answers the API
 * itself.
 */
import { test, expect } from '@playwright/test';
import type { Page } from '@playwright/test';

const TOKEN = 'the-api-token';

interface Call {
  method: string;
  path: string;
  body: string;
}

async function mockWorker(
  page: Page,
  { publicReader = false, logsFailures = 0 } = {},
): Promise<Call[]> {
  const calls: Call[] = [];
  await page.routeWebSocket(/\/v1\/ws\//, () => {});
  await page.route(/\/v1\/(?!ws\/)/, async (route) => {
    const request = route.request();
    const url = new URL(request.url());
    const path = url.pathname.replace(/^\/console/, '');
    calls.push({
      method: request.method(),
      path: path + url.search,
      body: request.postData() ?? '',
    });
    const authorization = request.headers()['authorization'];
    const full = !publicReader && authorization === `Bearer ${TOKEN}`;
    const refuse = (status: number, message: string) =>
      route.fulfill({
        status,
        json: {
          error: {
            code: 'UNAUTHORIZED',
            message,
            ...(publicReader ? { details: { reason: 'public_reader' } } : {}),
          },
        },
      });
    switch (path) {
      case '/v1/health':
        return route.fulfill({
          json: {
            status: 'ok',
            checks: {
              cache_open: { pass: true },
              cache_configured: { pass: true },
            },
            uptime_seconds: 1,
            connections: { active: 1, max: 100 },
            inflight: 0,
            ready: true,
          },
        });
      case '/v1/logs':
        if (logsFailures-- > 0) {
          return route.fulfill({ status: 502, body: 'Bad gateway' });
        }
        if (full) return route.fulfill({ json: { entries: [] } });
        return refuse(authorization ? 403 : 401, 'Invalid token');
      case '/v1/cache/urls':
        return route.fulfill({
          json: {
            total: 2,
            offset: 0,
            limit: 50,
            next_offset: 2,
            has_more: false,
            ...(full ? {} : { query_values_hidden: true }),
            urls: [
              {
                url: full ? '/page?id=42' : '/page?id=***',
                hostname: 'example.com',
                alternate_count: 1,
                ...(full ? {} : { query_masked: true }),
              },
              { url: '/plain', hostname: 'example.com', alternate_count: 1 },
            ],
          },
        });
      case '/v1/cache/cooldowns':
        return route.fulfill({
          json: {
            cooldowns: ['/plain', full ? '/page?id=42' : '/page?id=***'].map(
              (cooled) => ({
                url: cooled,
                hostname: 'example.com',
                reason: 'processing',
                remaining_seconds: 50,
                duration_seconds: 60,
              }),
            ),
            count: 2,
            enabled: true,
          },
        });
      case '/v1/cache/alternates':
        return route.fulfill({ json: { alternates: [] } });
      case '/v1/cache/purge':
        if (full) return route.fulfill({ json: { deleted: 1 } });
        return refuse(401, 'Authentication required');
      default:
        return route.fulfill({ json: {} });
    }
  });
  return calls;
}

test.describe('Hidden query values', () => {
  test('the token shows the full URLs, a wrong one is refused', async ({
    page,
  }) => {
    const calls = await mockWorker(page);
    await page.goto('/console/urls');
    await expect(page.getByText('/page?id=***')).toBeVisible();

    await page.getByRole('button', { name: 'Enter the API token' }).click();
    await page.locator('#api-token').fill('a-wrong-token');
    await page.getByRole('button', { name: 'Connect', exact: true }).click();
    await expect(page.getByText('Invalid token')).toBeVisible();
    expect(
      await page.evaluate(() => sessionStorage.getItem('pagespeed_api_token')),
    ).toBeNull();

    await page.locator('#api-token').fill(TOKEN);
    await page.getByRole('button', { name: 'Connect', exact: true }).click();
    await expect(page.getByText('/page?id=42')).toBeVisible();
    await expect(page.locator('.login-overlay')).toHaveCount(0);
    await expect(page.getByTestId('token-notice')).toHaveCount(0);

    await page.getByText('/page?id=42').click();
    await page.getByRole('button', { name: 'Purge', exact: true }).click();
    await page.getByRole('button', { name: 'Confirm' }).click();
    await expect(page.getByText('Purged 1 variant(s).')).toBeVisible();
    const purges = calls.filter((call) => call.path === '/v1/cache/purge');
    expect(purges.map((call) => JSON.parse(call.body).url)).toEqual([
      '/page?id=42',
    ]);
  });

  test('a URL with hidden values is never sent to the worker', async ({
    page,
  }) => {
    const calls = await mockWorker(page);
    await page.goto('/console/urls');
    await page.getByText('/page?id=***').click();
    await expect(page.getByTestId('token-notice')).toBeVisible();
    for (const name of ['Purge', 'Reprocess', 'Add to Group']) {
      await expect(page.getByRole('button', { name })).toHaveCount(0);
    }

    // The token, entered here, leads back to the list with the full URLs.
    await page.getByRole('button', { name: 'Enter the API token' }).click();
    await page.locator('#api-token').fill(TOKEN);
    await page.getByRole('button', { name: 'Connect', exact: true }).click();
    await expect(page.getByText('/page?id=42')).toBeVisible();
    expect(
      calls.filter(
        (call) =>
          decodeURIComponent(call.path).includes('***') ||
          call.body.includes('***'),
      ),
    ).toEqual([]);
  });

  test('a console served to the public does not ask for the token', async ({
    page,
  }) => {
    await mockWorker(page, { publicReader: true });
    await page.goto('/console/urls');
    const notice = page.getByTestId('token-notice');
    await expect(notice).toContainText('served for public reading');
    await page.getByText('/page?id=***').click();
    await expect(notice).toContainText('served for public reading');
    await expect(
      page.getByRole('button', { name: 'Enter the API token' }),
    ).toHaveCount(0);
  });

  test('the token is offered once a failed check has an answer', async ({
    page,
  }) => {
    await mockWorker(page, { logsFailures: 1 });
    const failed = page.waitForResponse(
      (r) => r.url().includes('/v1/logs') && r.status() === 502,
    );
    await page.goto('/console/urls');
    await failed;
    const enter = page.getByRole('button', { name: 'Enter the API token' });
    await expect(page.getByTestId('token-notice')).toBeVisible();
    await expect(enter).toHaveCount(0);
    // Another list fetch asks again.
    await page.getByPlaceholder('Filter by hostname...').fill('example');
    await expect(enter).toBeVisible();
  });

  test('a cooldown shows only on the row it is certain to belong to', async ({
    page,
  }) => {
    await mockWorker(page);
    await page.goto('/console/urls');
    const row = (url: string) =>
      page.locator('tr.url-row', { hasText: url }).locator('.cooldown-badge');
    await expect(row('/plain')).toHaveCount(1);
    await expect(row('/page?id=***')).toHaveCount(0);
  });

  test('an action that is refused offers to enter the token', async ({
    page,
  }) => {
    await mockWorker(page);
    await page.goto('/console/urls');
    await page.getByText('/plain').click();
    await expect(page.getByTestId('token-notice')).toHaveCount(0);
    await page.getByRole('button', { name: 'Purge', exact: true }).click();
    await page.getByRole('button', { name: 'Confirm' }).click();
    await page.getByRole('button', { name: 'Enter the API token' }).click();
    await page.getByRole('button', { name: 'Cancel', exact: true }).click();
    await expect(page.locator('.login-overlay')).toHaveCount(0);
  });
});
