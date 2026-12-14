// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { readFileSync } from 'node:fs';
import { test, expect, type Page } from '@playwright/test';
import { mockScan, reportBody, startScan, type Fixture } from './helpers/scan-mock';

// The AI readability panel. The scanner and PageSpeed Insights are mocked;
// the real services are never called.

const fixture = (name: string) =>
  name.includes('warnings')
    ? reportBody(name as Fixture)
    : readFileSync(new URL(`./fixtures/scan/report-${name}.json`, import.meta.url), 'utf8');

interface Calls {
  scan: number;
  psi: number;
}

async function mock(
  page: Page,
  opts: {
    report?:
      | 'full'
      | 'clean'
      | 'ungraded'
      | 'summary'
      | 'warnings'
      | 'warnings-hedged'
      | 'warnings-flagged'
      | 'ungraded-warnings';
    scanStatus?: number;
    scanError?: string;
    abort?: boolean;
    hang?: boolean;
  } = {},
): Promise<Calls> {
  const calls: Calls = { scan: 0, psi: 0 };
  await page.route('**/psi/v5/runPagespeed**', async (route) => {
    calls.psi += 1;
    await route.fulfill({
      status: 200,
      contentType: 'application/json',
      body: JSON.stringify({ lighthouseResult: { categories: { performance: { score: 0.9 } } } }),
    });
  });
  await page.route('**/ai-readability/api/scan**', async (route) => {
    calls.scan += 1;
    if (opts.hang) return new Promise<void>(() => {});
    if (opts.abort) return route.abort();
    if (opts.scanStatus && opts.scanStatus !== 200) {
      return route.fulfill({
        status: opts.scanStatus,
        contentType: 'application/json',
        body: JSON.stringify({ error: opts.scanError ?? 'scanner unavailable' }),
      });
    }
    return route.fulfill({
      status: 200,
      contentType: 'application/json',
      body: fixture(opts.report ?? 'full'),
    });
  });
  return calls;
}

async function warm(page: Page, path: string) {
  await page.goto(path);
  await page.waitForLoadState('networkidle');
}

async function runScan(page: Page) {
  await warm(page, '/ai-readability/');
  await page.fill('#scan-url', 'shop.example.com');
  await page.click('#scan-submit');
  await expect(page.locator('[data-scan-tile="airead"] [data-scan-status]')).not.toHaveText(
    'Checking…',
    { timeout: 15000 },
  );
}

const panel = (page: Page) => page.locator('[data-scan-panel="airead"]');

async function openAiread(page: Page) {
  const tile = page.locator('[data-scan-tile="airead"]');
  if ((await tile.getAttribute('aria-expanded')) !== 'true') await tile.click();
  await expect(panel(page)).toBeVisible();
}

test.describe('AI readability panel', () => {
  test('the grade row and the five category rows show the report', async ({ page }) => {
    // What the full fixture report grades to.
    const want = {
      grade: 'C',
      score: 'Score 64 of 100',
      cats: [
        {
          key: 'Content fidelity',
          name: 'Text in the raw HTML',
          state: 'Fail',
          score: '12/30',
          flag: 'mostly missing without JavaScript',
          verdict: 'The raw HTML holds about 38% as much text as the rendered page.',
        },
        {
          key: 'Token efficiency',
          name: 'Markup around the text',
          state: 'Attention',
          score: '8/20',
          flag: '',
          verdict: 'About 98 tokens of HTML per token of text',
        },
        {
          key: 'Structured data',
          name: 'Metadata for machines',
          state: 'Pass',
          score: '20/20',
          flag: '',
          verdict: 'Found JSON-LD (Organization, WebSite, Product)',
        },
        {
          key: 'Crawler access',
          name: 'Crawler access',
          state: 'Pass',
          score: '18/20',
          flag: '',
          verdict: 'robots.txt blocks none of the AI crawlers we check from the home page.',
        },
        {
          key: 'Citation readiness',
          name: 'Source details',
          state: 'Pass',
          score: '6/10',
          flag: '',
          verdict: 'Has a title, a canonical link and a date.',
        },
      ],
    };
    await mock(page);
    await runScan(page);
    await openAiread(page);
    const cats = page.locator('.scan-airead-cat');
    await expect(cats).toHaveCount(5);
    await expect(page.locator('[role="img"][aria-label^="Grade"]')).toHaveText(want.grade);
    await expect(panel(page)).toContainText(want.score);
    for (let i = 0; i < 5; i++) {
      // The scanner's name stays the key; the visitor sees the site's name and the row's state.
      await expect(cats.nth(i)).toHaveAttribute('data-scan-cat', want.cats[i].key);
      await expect(cats.nth(i).locator('[data-scan-cat-state]')).toHaveText(
        new RegExp(`${want.cats[i].state}$`),
      );
      const text = await cats.nth(i).innerText();
      expect(text).toContain(want.cats[i].name);
      expect(text).toContain(want.cats[i].score);
      expect(text).toContain(want.cats[i].verdict);
      if (want.cats[i].flag) expect(text).toContain(want.cats[i].flag);
    }
  });

  test('shows the content-gap flag, the verdict line and the token line', async ({ page }) => {
    await mock(page);
    await runScan(page);
    await openAiread(page);
    await expect(panel(page).locator('[data-scan-airead-verdict]')).toHaveText(
      'A crawler that skips JavaScript gets about 38% of this page’s text.',
    );
    await expect(panel(page).locator('[data-scan-airead-score]')).toHaveText(
      'Score 64 of 100 · grade C. The score also counts metadata and page size.',
    );
    await expect(panel(page)).not.toContainText('THIS is the big one');
    await expect(panel(page)).not.toContainText('choke');
    await expect(panel(page).getByText('mostly missing without JavaScript')).toHaveCount(1);
    await expect(panel(page)).toContainText(
      'Readable text in raw HTML: ~190 tokens · after JavaScript: ~540 tokens',
    );
  });

  test('the crawler text sits behind a disclosure and scrolls inside its box', async ({ page }) => {
    await mock(page, { report: 'clean' });
    await runScan(page);
    await openAiread(page);
    const pre = panel(page).locator('pre');
    await expect(pre).toBeHidden();
    await panel(page).getByText('Show what a crawler reads').click();
    await expect(pre).toBeVisible();
    const box = await pre.evaluate((el) => {
      const cs = getComputedStyle(el);
      return {
        overflowY: cs.overflowY,
        maxHeight: parseFloat(cs.maxHeight),
        lineHeight: parseFloat(cs.lineHeight),
        pageScroll: document.documentElement.scrollWidth > document.documentElement.clientWidth,
      };
    });
    expect(box.overflowY).toBe('auto');
    expect(box.maxHeight / box.lineHeight).toBeLessThanOrEqual(16.01);
    expect(box.pageScroll).toBe(false);
  });

  test('the cut blocks are absent', async ({ page }) => {
    await mock(page);
    await runScan(page);
    await openAiread(page);
    const body = (await panel(page).innerText()).toLowerCase();
    for (const gone of [
      'beyond the grade',
      'after rendering javascript',
      'agent verification',
      'provenance',
      'sovereignty',
      'webmcp',
      'hidden layer',
      'posture',
      'blocked',
      'accessibility score',
    ]) {
      expect(body).not.toContain(gone);
    }
    await expect(panel(page).locator('pre')).toHaveCount(1);
  });

  test('"Also found" lines appear only when their gate fires', async ({ page }) => {
    await mock(page, { report: 'full' });
    await runScan(page);
    await openAiread(page);
    const found = panel(page).locator('[data-scan-also-found] li');
    await expect(found).toHaveCount(3);
    await expect(found.nth(0)).toContainText(
      'The scan saw no sign that your server checks agent signatures or license tokens.',
    );
    await expect(found.nth(1)).toContainText('signed-agent requests differently');
    // Accessibility is an ungraded row of its own here, not an "Also found" line.
    const ungraded = panel(page).locator('[data-scan-ungraded]');
    await expect(ungraded).toContainText('Also checked, not graded');
    await expect(ungraded).toContainText('Not graded');
    await expect(ungraded).toContainText('Accessibility: 7 issues found by automated checks');
    await expect(found.nth(2)).toContainText(
      'This page did not return Markdown when asked for it (Accept: text/markdown).',
    );
    const more = found.nth(2).getByRole('link', { name: 'How it works' });
    await expect(more).toHaveAttribute('href', '/docs/agent-optimize/');
  });

  test('a clean report has only the Markdown row in "Also found"', async ({ page }) => {
    await mock(page, { report: 'clean' });
    await runScan(page);
    await openAiread(page);
    const found = panel(page).locator('[data-scan-also-found] li');
    await expect(found).toHaveCount(1);
    await expect(found).toHaveText('This page returns Markdown on request.');
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-value]')).toHaveText(
      'Grade A · 100/100',
    );
  });
});

test.describe('a result the scan could not render reliably (no grade)', () => {
  test('shows the reason, no letter or score, and the other rows', async ({ page }) => {
    await mock(page, { report: 'ungraded' });
    await runScan(page);
    const tile = page.locator('[data-scan-tile="airead"]');
    await expect(tile.locator('[data-scan-status]')).toHaveText('Unclear');
    await expect(tile.locator('[data-scan-value]')).toHaveText('No grade');
    await expect(page.locator('[data-scan-health]')).toHaveText(
      'We could not render this page reliably: HTTP 403; title "Access Denied".',
    );
    await openAiread(page);
    await expect(page.locator('[role="img"][aria-label^="Grade"]')).toHaveCount(0);
    await expect(panel(page).locator('[data-scan-airead-score]')).toHaveText(
      'No grade: without a reliable render there is nothing to compare the raw HTML against.',
    );
    await expect(panel(page).locator('[data-scan-render-reason]')).toHaveText(
      'What the check saw: HTTP 403; title "Access Denied"',
    );
    const text = panel(page).locator('[data-scan-cat="Content fidelity"]');
    await expect(text.locator('[data-scan-cat-state]')).toHaveText(/Not measured$/);
    await expect(text).not.toContainText('/30');
    await expect(text.locator('i')).toHaveCount(0);
    await expect(panel(page).locator('.scan-airead-cat')).toHaveCount(5);
    for (const t of [/null/, /NaN/, /undefined/]) await expect(panel(page)).not.toContainText(t);
    await expect(tile).not.toContainText(/null|NaN/);
  });
});

test.describe('scanner failures', () => {
  test('an error answer marks both tiles Not measured and shows the message', async ({ page }) => {
    await mock(page, { scanStatus: 503, scanError: 'busy — try again in a moment' });
    await runScan(page);
    for (const t of ['airead', 'risk']) {
      await expect(page.locator(`[data-scan-tile="${t}"] [data-scan-status]`)).toHaveText(
        'Not measured',
      );
    }
    await openAiread(page);
    await expect(panel(page)).toContainText('Couldn’t scan that.');
    await expect(panel(page)).toContainText('The scanner is busy. Try again in a moment.');
    await expect(panel(page).getByRole('button', { name: 'Try again' })).toBeVisible();
    await page.click('[data-scan-tile="risk"]');
    await expect(page.locator('[data-scan-panel="risk"]')).toContainText(
      'The scanner is busy. Try again in a moment.',
    );
    await expect(panel(page)).not.toContainText('busy —');
  });

  test('an unreachable scanner says so', async ({ page }) => {
    await mock(page, { abort: true });
    await runScan(page);
    await expect(page.locator('[data-scan-tile="risk"] [data-scan-status]')).toHaveText(
      'Not measured',
    );
    await openAiread(page);
    await expect(panel(page)).toContainText(
      'Could not reach the scanner service. Check the URL and try again.',
    );
  });

  test('a non-JSON proxy rate-limit page reads as a rate limit, not as a bad URL', async ({
    page,
  }) => {
    await page.route('**/psi/v5/runPagespeed**', (route) => route.abort());
    await page.route('**/ai-readability/api/scan**', (route) =>
      route.fulfill({
        status: 429,
        contentType: 'text/html',
        body: '<h1>429 Too Many Requests</h1>',
      }),
    );
    await runScan(page);
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-status]')).toHaveText(
      'Not measured',
    );
    await expect(page.locator('[data-scan-tile="airead"]')).toContainText(
      'Rate limit reached. Try again in a minute.',
    );
    await openAiread(page);
    await expect(panel(page)).toContainText('Rate limit reached. Try again in a minute.');
    await expect(panel(page)).not.toContainText('Check the URL');
    await expect(panel(page)).not.toContainText('HTTP 429');
  });

  test('a non-JSON proxy 502 reads as busy, not as a raw status', async ({ page }) => {
    await page.route('**/psi/v5/runPagespeed**', (route) => route.abort());
    await page.route('**/ai-readability/api/scan**', (route) =>
      route.fulfill({ status: 502, contentType: 'text/html', body: '<h1>Bad gateway</h1>' }),
    );
    await runScan(page);
    await openAiread(page);
    await expect(panel(page)).toContainText('The scanner is busy. Try again in a moment.');
    await expect(panel(page)).not.toContainText('HTTP 502');
    await expect(panel(page)).not.toContainText('Couldn’t scan that.');
  });

  test('a scanner that never answers times out', async ({ page }) => {
    await page.clock.install();
    await mock(page, { hang: true });
    await warm(page, '/ai-readability/');
    await page.fill('#scan-url', 'shop.example.com');
    await page.click('#scan-submit');
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-status]')).toHaveText(
      'Checking…',
    );
    await page.clock.runFor(46_000);
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-status]')).toHaveText(
      'Not measured',
    );
    await expect(page.locator('[data-scan-tile="risk"] [data-scan-status]')).toHaveText(
      'Not measured',
    );
    await openAiread(page);
    await expect(panel(page)).toContainText('The scanner did not answer in time.');
  });

  test('Try again re-runs only the scanner', async ({ page }) => {
    let fail = true;
    const calls: Calls = { scan: 0, psi: 0 };
    await page.route('**/psi/v5/runPagespeed**', (route) => {
      calls.psi += 1;
      return route.fulfill({
        status: 200,
        contentType: 'application/json',
        body: JSON.stringify({ lighthouseResult: { categories: { performance: { score: 0.9 } } } }),
      });
    });
    await page.route('**/ai-readability/api/scan**', (route) => {
      calls.scan += 1;
      if (fail) {
        return route.fulfill({
          status: 500,
          contentType: 'application/json',
          body: JSON.stringify({ error: 'boom' }),
        });
      }
      return route.fulfill({ status: 200, contentType: 'application/json', body: fixture('full') });
    });
    await runScan(page);
    await openAiread(page);
    const psiBefore = calls.psi;
    expect(calls.scan).toBe(1);
    fail = false;
    await panel(page).getByRole('button', { name: 'Try again' }).click();
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-status]')).toHaveText(
      'Mostly hidden',
    );
    expect(calls.scan).toBe(2);
    expect(calls.psi).toBe(psiBefore);
    await expect(page.locator('[data-scan-tile="risk"] [data-scan-status]')).not.toHaveText(
      'Not measured',
    );
  });
});

test.describe('ungraded warnings', () => {
  for (const [label, width, height] of [
    ['desktop', 1280, 800],
    ['390 px', 390, 844],
  ] as const) {
    test(`a graded result lists both warnings under "Also checked, not graded" at ${label}`, async ({
      page,
    }, info) => {
      await page.setViewportSize({ width, height });
      await mock(page, { report: 'warnings' });
      await runScan(page);
      await openAiread(page);
      const group = panel(page).locator('[data-scan-ungraded]');
      await expect(group).toContainText('Also checked, not graded');
      const csr = group.locator('[data-scan-warning="csr-gap"]');
      await expect(csr).toContainText('Not graded');
      await expect(csr).toContainText(
        'The raw HTML holds about 38% of the rendered text, so AI crawlers that don’t run JavaScript see only part of the content.',
      );
      const robots = group.locator('[data-scan-warning="search-crawlers-blocked"]');
      await expect(robots).toContainText(
        'robots.txt blocks 2 search-index crawlers for this page, a subset of the search and user-triggered crawlers counted above: OAI-SearchBot, PerplexityBot. The answer engines behind these crawlers may not show this page.',
      );
      // The grade is the one the report earns without the warnings.
      await expect(page.locator('[data-scan-tile="airead"] [data-scan-value]')).toHaveText(
        'Grade C · 64/100',
      );
      expect(
        await page.evaluate(
          () => document.documentElement.scrollWidth <= document.documentElement.clientWidth,
        ),
      ).toBe(true);
      await group.scrollIntoViewIfNeeded();
      await group.screenshot({ path: info.outputPath(`warnings-${width}.png`) });
    });
  }

  test('an ungraded result shows the robots warning without any grade wording', async ({
    page,
  }) => {
    await mock(page, { report: 'ungraded-warnings' });
    await runScan(page);
    await openAiread(page);
    const w = panel(page).locator('[data-scan-warning]');
    await expect(w).toHaveCount(1);
    await expect(w).toContainText(
      'The answer engines behind these crawlers may not show this page.',
    );
    await expect(w.locator('p').last()).not.toContainText(/grade/i);
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-value]')).toHaveText(
      'No grade',
    );
  });

  test('a report without warnings shows none', async ({ page }) => {
    await mock(page, { report: 'full' });
    await runScan(page);
    await openAiread(page);
    await expect(panel(page).locator('[data-scan-warning]')).toHaveCount(0);
  });
});

test.describe('ungraded warnings on /analyze/', () => {
  for (const [fixture, csrText] of [
    [
      'warnings',
      'The raw HTML holds about 38% of the rendered text, so AI crawlers that don’t run JavaScript see only part of the content.',
    ],
    [
      'warnings-hedged',
      'The raw HTML holds about 38% of the rendered text, so AI crawlers that don’t run JavaScript may see only part of the content.',
    ],
  ] as const) {
    test(`the ${fixture} result lists both warnings and keeps the grade`, async ({ page }) => {
      await mockScan(page, fixture);
      await startScan(page, true, '/analyze/');
      await page.click('[data-scan-tile="airead"]');
      const group = page.locator('[data-scan-panel="airead"] [data-scan-ungraded]');
      await expect(group).toContainText('Also checked, not graded');
      await expect(group.locator('[data-scan-warning="csr-gap"]')).toContainText(
        'Text added by JavaScript',
      );
      await expect(group.locator('[data-scan-warning="csr-gap"] p').last()).toHaveText(csrText);
      await expect(group.locator('[data-scan-warning="search-crawlers-blocked"]')).toContainText(
        'The answer engines behind these crawlers may not show this page.',
      );
      await expect(page.locator('[data-scan-tile="airead"] [data-scan-value]')).toHaveText(
        'Grade C · 64/100',
      );
    });
  }

  test('the JavaScript warning is left out when the graded row already flags the gap', async ({
    page,
  }) => {
    await mockScan(page, 'warnings-flagged');
    await startScan(page, true, '/analyze/');
    await page.click('[data-scan-tile="airead"]');
    const panelEl = page.locator('[data-scan-panel="airead"]');
    await expect(panelEl.locator('[data-scan-warning="csr-gap"]')).toHaveCount(0);
    await expect(panelEl.locator('[data-scan-warning="search-crawlers-blocked"]')).toHaveCount(1);
    await expect(panelEl).toContainText('mostly missing without JavaScript');
  });
});
