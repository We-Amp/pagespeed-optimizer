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
    await expect(page.locator('#ob-overflow')).toHaveText('');
    await expect(view).toContainText(
      "Google's AI Overviews and AI Mode answer from Google's search index",
    );
    await expect(view).toContainText('Claude-User can only partly be verified by address');
    await expect(view).toContainText('It does not show that the page was shown to that person');
    await expect(view).toContainText('an assistant requested the page while answering someone');
    await expect(view).toContainText('Fetches count whatever status your server answered');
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

  // What this proves: no request the page or its worker makes while the view
  // renders and the summary is copied (own assets, any third party) carries a
  // path, address or agent from the log. The analytics tracker only runs on the
  // production hostnames, so it sends nothing here; the payload of its events
  // is covered by the stubbed-tracker test above (fixed names, no data).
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

  test('hostile paths and agents render as text and inject nothing', async ({ page }) => {
    await page.goto('/ai-crawler-cost/');
    await expect(page.locator('#cc-drop[data-ready="1"]')).toBeAttached();
    const ua = (extra: string) =>
      `Mozilla/5.0 ${extra} compatible; ChatGPT-User/1.0; +https://openai.com/bot`;
    const lines = [
      ['/<img/src=x/onerror=window.__pwned=1>', ua('<script>window.__pwned=1</script>')],
      ['/<script>window.__pwned=1</script>', ua('<img src=x onerror=window.__pwned=1>')],
      ['/<svg/onload=window.__pwned=1>?q=<b>', ua('<svg onload=window.__pwned=1>')],
    ].map(
      ([path, agent], i) =>
        `203.0.113.${i + 1} - - [10/Oct/2026:10:0${i}:00 +0000] "GET ${path} HTTP/1.1" 200 10 "-" "${agent}"`,
    );
    await page.setInputFiles('#cc-file', {
      name: 'hostile-paths.log',
      mimeType: 'text/plain',
      buffer: Buffer.from(lines.join('\n') + '\n'),
    });
    await expect(page.locator('#cc-results')).toBeVisible();
    await page.locator('#ob-view summary').click();
    const table = page.locator('#ob-table');
    await expect(table.locator('tbody tr')).toHaveCount(3);
    await expect(table).toContainText('/<img/src=x/onerror=window.__pwned=1>');
    await expect(table).toContainText('/<script>window.__pwned=1</script>');
    await expect(table.locator('img, script, svg, b')).toHaveCount(0);
    expect(
      await page.evaluate(() => (window as unknown as { __pwned?: number }).__pwned),
    ).toBeUndefined();
  });

  test('a log with more distinct paths than the list keeps says so and keeps the busy path', async ({
    page,
  }) => {
    await page.goto('/ai-crawler-cost/');
    await expect(page.locator('#cc-drop[data-ready="1"]')).toBeAttached();
    const agent = 'Mozilla/5.0 compatible; ChatGPT-User/1.0; +https://openai.com/bot';
    const lines: string[] = [];
    const stamp = (sec: number) => {
      const d = new Date(Date.UTC(2026, 9, 10) + sec * 1000);
      const p = (x: number) => String(x).padStart(2, '0');
      return `${p(d.getUTCDate())}/Oct/2026:${p(d.getUTCHours())}:${p(d.getUTCMinutes())}:${p(d.getUTCSeconds())} +0000`;
    };
    for (let i = 0; i < 12_000; i++) {
      lines.push(`203.0.113.7 - - [${stamp(i)}] "GET /scan/${i}/ HTTP/1.1" 404 10 "-" "${agent}"`);
      if (i % 120 === 0)
        lines.push(`203.0.113.8 - - [${stamp(i)}] "GET /busy/ HTTP/1.1" 200 10 "-" "${agent}"`);
    }
    await page.setInputFiles('#cc-file', {
      name: 'many-paths.log',
      mimeType: 'text/plain',
      buffer: Buffer.from(lines.join('\n') + '\n'),
    });
    await expect(page.locator('#cc-results')).toBeVisible();
    await page.locator('#ob-view summary').click();
    await expect(page.locator('#ob-table tbody tr').first().locator('th')).toHaveText('/busy');
    await expect(page.locator('#ob-totals')).toHaveText(/^About 12,100 fetches after folding/);
    await expect(page.locator('#ob-overflow')).toContainText(
      'This log has more distinct page paths than the 10,000 the list keeps in memory',
    );
    await expect(page.locator('#ob-overflow')).toContainText(
      'Paths with few requests may be missing',
    );
    await expect(page.locator('#ob-overflow')).toContainText('the listed paths may be low');
    await expect(page.locator('#ob-more')).toHaveText(
      /^At least [\d,]+ more paths not shown: at least [\d,]+ fetches, at least 0 visits sent back\.$/,
    );
  });

  test('a failure inside the list leaves the result and the crawler-cost event as before', async ({
    page,
  }) => {
    await stubUmami(page);
    await page.goto('/ai-crawler-cost/');
    await expect(page.locator('#cc-drop[data-ready="1"]')).toBeAttached();
    // Remove a part the list renders into, so rendering it throws.
    await page.evaluate(() => document.querySelector('#ob-table thead')?.remove());
    await page.setInputFiles('#cc-file', fixture);
    await expect(page.locator('#cc-results')).toBeVisible();
    await expect(page.locator('#cc-table tbody tr').first()).toBeVisible();
    await expect(page.locator('#ob-totals')).toHaveText(
      'This list could not be shown for this log.',
    );
    await expect
      .poll(async () => (await trackedEvents(page)).filter((e) => e.name === 'crawler-cost'))
      .toHaveLength(1);
  });
});
