// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// "Pages fetched on a person's behalf" inside the AI crawler cost meter: the
// table renders from a fixture log, opens from the keyboard, passes axe, fires
// its own event (never a crawler-cost* one) with no properties, and no request
// made while it renders carries anything from the log.
import { readFileSync } from 'node:fs';
import AxeBuilder from '@axe-core/playwright';
import { expect, test } from '@playwright/test';
import { stubUmami, trackedEvents } from './helpers/umami';

const fixture = new URL('../test/fixtures/crawler-cost/cc-onbehalf.log', import.meta.url).pathname;

test.describe('Pages fetched on a person’s behalf', () => {
  test.beforeEach(async ({ page }) => {
    await page.route('**/api/send', (route) => route.fulfill({ status: 200, body: '{}' }));
  });

  test('renders the per-path table from the fixture', async ({ page }) => {
    await page.goto('/ai-crawler-cost/');
    await expect(page.locator('#cc-drop[data-ready="1"]')).toBeAttached();
    await page.setInputFiles('#cc-file', fixture);
    await expect(page.locator('#cc-results')).toBeVisible();
    const view = page.locator('#ob-view');
    await expect(view).not.toHaveAttribute('open');
    await view.locator('summary').click();

    const table = page.locator('#ob-table');
    await expect(table.locator('caption')).toContainText(
      "Fetches made on a person's behalf per page path and operator",
    );
    await expect(table.locator('thead th')).toHaveText([
      'Page path',
      'Perplexity',
      'OpenAI',
      'Anthropic',
      'All fetches',
      'Visits sent back',
    ]);
    for (const th of await table.locator('thead th').all())
      await expect(th).toHaveAttribute('scope', 'col');
    const rows = table.locator('tbody tr');
    await expect(rows).toHaveCount(25);
    // /guide, /guide/, /guide// and /guide?ref=... are one path; repeats
    // within 60 seconds by the same operator count once.
    await expect(rows.nth(0).locator('th')).toHaveText('/guide');
    await expect(rows.nth(0).locator('th')).toHaveAttribute('scope', 'row');
    await expect(rows.nth(0).locator('td')).toHaveText(['1', '2', '1', '4', '2']);
    await expect(rows.nth(1).locator('th')).toHaveText('/pricing');
    await expect(rows.nth(1).locator('td')).toHaveText(['0', '1', '0', '1', '1']);
    await expect(rows.nth(2).locator('th')).toHaveText('/docs/p01');
    await expect(table).not.toContainText('?');
    await expect(table).not.toContainText('app.js');
    await expect(page.locator('#ob-totals')).toHaveText(
      '33 fetches after folding repeats (36 requests in the log) and 4 visits sent back, on 31 page paths.',
    );
    await expect(page.locator('#ob-more')).toHaveText(
      '6 more paths not shown: 5 fetches, 1 visit sent back.',
    );
    await expect(page.locator('#ob-untracked')).toHaveText('');
    await expect(view).toContainText('Google AI Overviews and AI Mode do not show up in logs.');
    await expect(view).toContainText('Claude-User can only partly be verified by address');
    await expect(view).toContainText('It does not show that the page was shown to that person');
    await expect(view).not.toContainText(/cited by|ranks you/i);
  });

  test('a log with no fetches and no referrals says so and shows no table', async ({ page }) => {
    await page.goto('/ai-crawler-cost/');
    await expect(page.locator('#cc-drop[data-ready="1"]')).toBeAttached();
    await page.setInputFiles('#cc-file', {
      name: 'crawl-only.log',
      mimeType: 'text/plain',
      buffer: Buffer.from(
        '203.0.113.5 - - [10/Oct/2026:13:56:01 +0000] "GET /guide/ HTTP/1.1" 200 5120 "-" "Mozilla/5.0 (compatible; GPTBot/1.2)"\n',
      ),
    });
    await expect(page.locator('#cc-results')).toBeVisible();
    await page.locator('#ob-view summary').click();
    await expect(page.locator('#ob-totals')).toHaveText(
      "No fetches made on a person's behalf and no visits from AI assistants in this log.",
    );
    await expect(page.locator('#ob-table-wrap')).toBeHidden();
  });

  test('opens from the keyboard and passes axe when open', async ({ page }) => {
    await page.goto('/ai-crawler-cost/');
    await expect(page.locator('#cc-drop[data-ready="1"]')).toBeAttached();
    await page.setInputFiles('#cc-file', fixture);
    await expect(page.locator('#cc-results')).toBeVisible();
    await page.locator('#ob-view summary').focus();
    await page.keyboard.press('Enter');
    await expect(page.locator('#ob-view')).toHaveAttribute('open');
    await expect(page.locator('#ob-table tbody tr').first()).toBeVisible();
    const results = await new AxeBuilder({ page }).include('#ob-view').analyze();
    expect(results.violations.map((v) => `${v.id}: ${v.help}`)).toEqual([]);
  });

  test('fires onbehalf-view once per analysis with no data and leaves crawler-cost alone', async ({
    page,
  }) => {
    await stubUmami(page);
    await page.goto('/ai-crawler-cost/');
    await expect(page.locator('#cc-drop[data-ready="1"]')).toBeAttached();
    await page.setInputFiles('#cc-file', fixture);
    await expect(page.locator('#cc-results')).toBeVisible();
    // Not opened yet: only the completion event.
    expect((await trackedEvents(page)).map((e) => e.name)).toEqual(['crawler-cost']);
    const summary = page.locator('#ob-view summary');
    await summary.click();
    await summary.click();
    await summary.click();
    await expect
      .poll(async () => (await trackedEvents(page)).map((e) => e.name))
      .toEqual(['crawler-cost', 'onbehalf-view']);
    // A second analysis with the list already open: one more of each.
    await page.setInputFiles('#cc-file', []);
    await page.setInputFiles('#cc-file', fixture);
    await expect
      .poll(async () => (await trackedEvents(page)).map((e) => e.name))
      .toEqual(['crawler-cost', 'onbehalf-view', 'crawler-cost', 'onbehalf-view']);
    for (const e of await trackedEvents(page)) expect(e.data).toBeUndefined();
    for (const t of ['readability', 'markdown', 'impostors'])
      await expect(page.locator(`#ob-view a[data-umami-event="onbehalf-next-${t}"]`)).toHaveCount(
        1,
      );
    const names = await page
      .locator('#ob-view [data-umami-event]')
      .evaluateAll((els) => els.map((e) => e.getAttribute('data-umami-event') ?? ''));
    for (const name of names) expect(name).toMatch(/^onbehalf-next-[a-z-]+$/);
  });

  test('no request carries log data while the view renders, and the summary stays path-free', async ({
    context,
    page,
  }) => {
    await page.goto('/ai-crawler-cost/');
    await page.waitForLoadState('networkidle');
    await expect(page.locator('#cc-drop[data-ready="1"]')).toBeAttached();
    const seen: Array<{ url: string; headers: string; body: string }> = [];
    context.on('request', (r) => {
      void r.allHeaders().then((h) =>
        seen.push({
          url: r.url(),
          headers: JSON.stringify(h),
          body: r.postDataBuffer()?.toString('latin1') ?? '',
        }),
      );
    });
    const text = readFileSync(fixture, 'utf8');
    const needles = new Set<string>();
    for (const m of text.matchAll(/"GET (\S+) HTTP/g)) {
      needles.add(m[1]);
      needles.add(m[1].split('?')[0].replace(/\/+$/, ''));
    }
    for (const m of text.matchAll(/\b\d{1,3}(?:\.\d{1,3}){3}\b|[A-Za-z]+-User\/[\d.]+/g))
      needles.add(m[0]);
    needles.delete('');
    expect(needles.size).toBeGreaterThan(30);

    await page.setInputFiles('#cc-file', fixture);
    await expect(page.locator('#cc-results')).toBeVisible();
    await page.locator('#ob-view summary').click();
    await expect(page.locator('#ob-table tbody tr')).toHaveCount(25);
    await page.click('#cc-copy');
    await expect(page.locator('#cc-summary')).toBeVisible();
    await page.waitForTimeout(500);

    const pageOrigin = new URL(page.url()).origin;
    for (const r of seen) {
      // An own-site asset path (for example /docs/...) may coincide with a log
      // path, so an own-origin URL is checked by its query and fragment only;
      // headers and bodies are checked whole.
      const u = new URL(r.url);
      const own = u.origin === pageOrigin;
      const headers = r.headers.replace(/"user-agent":"[^"]*"/, '');
      const hay = decodeURIComponent(
        [u.search, u.hash, own ? '' : u.host + u.pathname, headers, r.body].join('\n'),
      );
      for (const needle of needles)
        expect(hay, `${r.url} must not contain ${needle}`).not.toContain(needle);
    }

    const summary = (await page.locator('#cc-summary').textContent()) ?? '';
    const body = summary.replace(`${pageOrigin}/ai-crawler-cost/`, '');
    for (const needle of needles)
      if (needle.startsWith('/') && needle !== '/') expect(body).not.toContain(needle);
    expect(body).not.toContain('203.0.113');
  });
});
