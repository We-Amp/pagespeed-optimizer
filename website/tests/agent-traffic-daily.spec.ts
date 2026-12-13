// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The daily section of /ai-agent-traffic/: it renders a published feed of
// per-day aggregates, sums 7 and 30 days, draws the chart and the tables, and
// says so plainly when the feed is missing or malformed. The feed is served
// by the web server, not by this site, so every test answers it locally.
import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

const FEED = '**/data/own-agent-traffic-daily.json';

function addDays(date: string, n: number): string {
  return new Date(Date.parse(`${date}T00:00:00Z`) + n * 86_400_000).toISOString().slice(0, 10);
}

// 28 of the last 30 days: two gaps, so the gap note shows.
function feed() {
  const days = [];
  for (let i = 0; i < 30; i++) {
    if (i === 3 || i === 4) continue;
    const date = addDays('2026-11-07', i);
    const crawlerRequests = 2000 + i * 50;
    days.push({
      date,
      requests: crawlerRequests * 3,
      crawlerRequests,
      crawlerBytes: crawlerRequests * 14_000,
      crawlerPageRequests: crawlerRequests - 600,
      referredVisits: i % 3 === 0 ? 4 : 2,
      crawlers: [
        {
          token: 'Meta-ExternalAgent',
          operator: 'Meta',
          kind: 'training',
          requests: crawlerRequests - 700,
          bytes: (crawlerRequests - 700) * 14_000,
        },
        {
          token: 'ClaudeBot',
          operator: 'Anthropic',
          kind: 'training',
          requests: 500,
          bytes: 7_000_000,
        },
        { token: 'PetalBot', operator: 'Huawei', kind: 'search', requests: 200, bytes: 2_800_000 },
      ],
    });
  }
  return { schema: 1, generated: '2026-12-07T07:30:00Z', sites: 4, days };
}

async function serveFeed(page: Page, body: unknown, status = 200) {
  await page.route(FEED, (route) =>
    route.fulfill({
      status,
      contentType: 'application/json',
      body: typeof body === 'string' ? body : JSON.stringify(body),
    }),
  );
}

test.describe('/ai-agent-traffic/ daily numbers', () => {
  test('renders 7- and 30-day totals, the chart and the tables', async ({ page }) => {
    await serveFeed(page, feed());
    await page.goto('/ai-agent-traffic/');
    const section = page.locator('[data-daily]');
    await expect(section.locator('[data-daily-body]')).toBeVisible();
    await expect(section.locator('[data-daily-status]')).toHaveCount(0);

    // Last 7 days: 2026-11-30 .. 2026-12-06, i = 23..29, all present.
    const seven = [23, 24, 25, 26, 27, 28, 29].reduce((n, i) => n + 2000 + i * 50, 0);
    await expect(section.locator('[data-stat="7-requests"]')).toHaveText(
      seven.toLocaleString('en-US'),
    );
    await expect(section.locator('[data-stat="7-agents"]')).toHaveText('3');
    await expect(section.locator('[data-stat="30-top"]')).toHaveText('Meta-ExternalAgent');
    await expect(section.locator('[data-daily-gaps]')).toContainText('2 of the 30 days');

    const bars = section.locator('[data-daily-chart] svg g');
    await expect(bars).toHaveCount(30);
    await expect(section.locator('[data-daily-chart] svg')).toHaveAttribute('role', 'img');
    await expect(section.locator('[data-daily-top] tr')).toHaveCount(3);
    await expect(section.locator('[data-daily-days] tr')).toHaveCount(28);
    await expect(section.locator('[data-daily-days] tr').first()).toContainText('2026-12-06');
    await expect(section.locator('[data-daily-updated]')).toContainText('6 Dec');
  });

  test('a missing feed leaves the static read and a plain note', async ({ page }) => {
    await serveFeed(page, 'not found', 404);
    await page.goto('/ai-agent-traffic/');
    const section = page.locator('[data-daily]');
    await expect(section.locator('[data-daily-status]')).toContainText('not available right now');
    await expect(section.locator('[data-daily-body]')).toBeHidden();
    await expect(page.locator('#our-numbers')).toBeVisible();
  });

  test('a malformed feed is refused, and feed text is never parsed as HTML', async ({ page }) => {
    const bad = feed();
    bad.days[0].crawlers[0].token = '<img src=x onerror=alert(1)>';
    bad.days[1].crawlerRequests = -5;
    await serveFeed(page, bad);
    await page.goto('/ai-agent-traffic/');
    await expect(page.locator('[data-daily-status]')).toContainText('not available right now');

    const hostile = feed();
    hostile.days[0].crawlers[0].token = '<b>x</b>';
    await page.unroute(FEED);
    await serveFeed(page, hostile);
    await page.reload();
    await expect(page.locator('[data-daily-body]')).toBeVisible();
    await expect(page.locator('[data-daily] b')).toHaveCount(0);
  });
});
