// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect, type Page } from '@playwright/test';
import { mockScan } from './helpers/scan-mock';
import { stubUmami, trackedEvents } from './helpers/umami';

// The scan interface of /analyze/ and /ai-readability/: the one scan box, the
// deep link that runs each request once, and the tile states of the results.
// There is one interface; an old `?ui=` choice selects nothing.

const PSI_BODY = (score: number) => ({
  lighthouseResult: {
    categories: { performance: { score } },
    audits: {
      'render-blocking-resources': {
        id: 'render-blocking-resources',
        title: 'Eliminate render-blocking resources',
        score: 0.4,
      },
    },
  },
});

const SCAN_BODY = {
  cached: false,
  id: 'abc123',
  permalink: 'https://modpagespeed.com/ai-readability/r/abc123',
  report: {
    url: 'https://example.com/',
    grade: 'C',
    score: 64,
    categories: {},
    preConsentLeak: { status: 'ok', verdict: 'leaks', trackerCount: 3 },
    scriptInventory: { status: 'ok', verdict: 'clean' },
  },
};

interface Calls {
  mobile: number;
  desktop: number;
  scan: number;
}

async function mockBackends(
  page: Page,
  opts: {
    mobile?: number;
    desktop?: number;
    psiStatus?: number;
    scanStatus?: number;
    scanAbort?: boolean;
    delayMs?: number;
  } = {},
): Promise<Calls> {
  const calls: Calls = { mobile: 0, desktop: 0, scan: 0 };
  const delay = () => new Promise((r) => setTimeout(r, opts.delayMs ?? 0));
  await page.route('**/psi/v5/runPagespeed**', async (route) => {
    const strategy = new URL(route.request().url()).searchParams.get('strategy');
    if (strategy === 'mobile') calls.mobile += 1;
    if (strategy === 'desktop') calls.desktop += 1;
    await delay();
    if (opts.psiStatus && opts.psiStatus !== 200) {
      await route.fulfill({
        status: opts.psiStatus,
        contentType: 'application/json',
        body: JSON.stringify({ error: { message: 'PSI rate limit' } }),
      });
      return;
    }
    await route.fulfill({
      status: 200,
      contentType: 'application/json',
      body: JSON.stringify(
        PSI_BODY(strategy === 'mobile' ? (opts.mobile ?? 0.4) : (opts.desktop ?? 0.95)),
      ),
    });
  });
  await page.route('**/ai-readability/api/scan**', async (route) => {
    calls.scan += 1;
    await delay();
    if (opts.scanAbort) {
      await route.abort();
      return;
    }
    const status = opts.scanStatus ?? 200;
    await route.fulfill({
      status,
      contentType: 'application/json',
      body: JSON.stringify(status === 200 ? SCAN_BODY : { error: 'scan failed' }),
    });
  });
  return calls;
}

// A cold dev server re-optimizes its module graph on the first hit of a page
// and reloads once; do that outside the measured visit.
async function warm(page: Page, path: string) {
  await page.goto(path);
  await page.waitForLoadState('networkidle');
}

const PAGES = ['/analyze/', '/ai-readability/'];

test.describe('one scan interface', () => {
  for (const path of PAGES) {
    test(`${path}: the scan box shows and nothing of the old form is in the page`, async ({
      page,
    }) => {
      await page.goto(path);
      await expect(page.locator('form[data-scan-box]')).toBeVisible();
      await expect(page.locator('form[data-scan-box]')).toHaveCount(1);
      await expect(page.locator('#psi-form, #ar-form, #ar-out, #psi-results')).toHaveCount(0);
      await expect(page.locator('html')).not.toHaveAttribute('data-scan-ui');
    });

    test(`${path}: ?ui=v1 and a stored choice select nothing, and the stored choice is removed`, async ({
      page,
    }) => {
      await page.goto(path);
      await page.evaluate(() => window.localStorage.setItem('scan-ui', 'v1'));
      await page.goto(`${path}?ui=v1`);
      await expect(page.locator('form[data-scan-box]')).toBeVisible();
      await expect(page.locator('form[data-scan-box]')).toHaveCount(1);
      await expect(page.locator('#psi-form, #ar-form')).toHaveCount(0);
      await expect
        .poll(() => page.evaluate(() => window.localStorage.getItem('scan-ui')))
        .toBeNull();
      // The address is left as it was: nothing rewrites or reloads it.
      expect(new URL(page.url()).search).toBe('?ui=v1');
    });
  }

  test('the hero keeps one disclaimer and one privacy note', async ({ page }) => {
    await page.goto('/analyze/');
    await expect(page.locator('p:visible', { hasText: 'This tool calls Google' })).toHaveCount(1);
    await expect(page.getByRole('link', { name: 'Privacy policy' }).first()).toBeVisible();
  });
});

test.describe('deep link runs each request once', () => {
  test('/analyze/?url= runs all three requests once', async ({ page }) => {
    const calls = await mockBackends(page);
    await warm(page, '/analyze/');
    calls.mobile = calls.desktop = calls.scan = 0;
    await page.goto('/analyze/?url=https://example.com');
    await expect(page.locator('[data-scan-tile="speed"] [data-scan-status]')).not.toHaveText(
      'Checking…',
      { timeout: 15000 },
    );
    await page.waitForTimeout(500);
    expect(calls).toEqual({ mobile: 1, desktop: 1, scan: 1 });
  });

  test('/ai-readability/?url= runs all three requests once', async ({ page }) => {
    const calls = await mockBackends(page);
    await warm(page, '/ai-readability/');
    calls.mobile = calls.desktop = calls.scan = 0;
    await page.goto('/ai-readability/?url=https://example.com');
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-status]')).not.toHaveText(
      'Checking…',
      { timeout: 15000 },
    );
    await page.waitForTimeout(500);
    expect(calls).toEqual({ mobile: 1, desktop: 1, scan: 1 });
  });
});

test.describe('shell tile states', () => {
  test('tiles start as Checking and settle independently', async ({ page }) => {
    await mockBackends(page, { mobile: 0.4, desktop: 0.95 });
    await warm(page, '/analyze/');
    await page.fill('#scan-url', 'example.com');
    await page.click('#scan-submit');

    const speed = page.locator('[data-scan-tile="speed"]');
    const airead = page.locator('[data-scan-tile="airead"]');
    const risk = page.locator('[data-scan-tile="risk"]');
    await expect(page.locator('[data-scan-results]')).toBeVisible();
    await expect(speed.locator('[data-scan-status]')).toHaveText('Poor', { timeout: 15000 });
    await expect(speed.locator('[data-scan-value]')).toHaveText('Mobile 40 · Desktop 95');
    await expect(airead.locator('[data-scan-status]')).toHaveText('Partly readable');
    await expect(airead.locator('[data-scan-value]')).toHaveText('Grade C · 64/100');
    await expect(risk.locator('[data-scan-status]')).toHaveText('1 flagged');
    await expect(risk.locator('[data-scan-value]')).toHaveText('1 check needs attention');
    // The result has a step (Speed is poor), so the line counts the steps.
    await expect(page.locator('[data-scan-health]')).toHaveText(
      '1 thing to improve. Start with the step below.',
    );
    await expect(page.locator('[data-scan-live]')).not.toBeEmpty();
  });

  test('a scanner error keeps the tile value to one line and explains in the panel', async ({
    page,
  }) => {
    await mockBackends(page, { scanStatus: 503 });
    await warm(page, '/analyze/');
    await page.fill('#scan-url', 'https://example.com');
    await page.click('#scan-submit');
    for (const p of ['airead', 'risk']) {
      const tile = page.locator(`[data-scan-tile="${p}"]`);
      await expect(tile.locator('[data-scan-status]')).toHaveText('Not measured', {
        timeout: 15000,
      });
      await expect(tile.locator('[data-scan-value]')).toContainText(
        'The scan did not complete. Try again in a moment.',
      );
      // The reason is one truncated line: the value box keeps its 28 px height.
      const box = await tile.locator('[data-scan-value]').boundingBox();
      expect(Math.round(box!.height)).toBe(28);
      await tile.click();
      const panel = page.locator(`#scan-panel-${p}`);
      await expect(panel).toContainText('The scan did not complete. Try again in a moment.');
      await expect(panel.getByRole('button', { name: 'Try again' })).toBeVisible();
    }
  });

  test('a not-measured tile is exactly as tall as a measured one', async ({ page }) => {
    await mockBackends(page, { scanStatus: 503 });
    await warm(page, '/analyze/');
    await page.fill('#scan-url', 'https://example.com');
    await page.click('#scan-submit');
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-status]')).toHaveText(
      'Not measured',
      { timeout: 15000 },
    );
    const heights = await page
      .locator('[data-scan-tile]')
      .evaluateAll((els) => els.map((e) => Math.round(e.getBoundingClientRect().height)));
    expect(new Set(heights).size).toBe(1);
    const values = await page
      .locator('[data-scan-value]')
      .evaluateAll((els) => els.map((e) => Math.round(e.getBoundingClientRect().height)));
    expect(new Set(values).size).toBe(1);
  });

  test('each tile shows a visible Show details / Hide details control that follows aria-expanded', async ({
    page,
  }) => {
    await mockBackends(page);
    await warm(page, '/analyze/');
    await page.fill('#scan-url', 'https://example.com');
    await page.click('#scan-submit');
    const speed = page.locator('[data-scan-tile="speed"]');
    await expect(speed.locator('.scan-toggle-closed')).toHaveText('Show details ▾');
    await expect(speed.locator('.scan-toggle-closed')).toBeVisible();
    await expect(speed.locator('.scan-toggle-open')).toBeHidden();
    const closed = await speed.boundingBox();
    await speed.click();
    await expect(speed.locator('.scan-toggle-open')).toHaveText('Hide details ▴');
    await expect(speed.locator('.scan-toggle-open')).toBeVisible();
    await expect(speed.locator('.scan-toggle-closed')).toBeHidden();
    // A non-colour cue: the open tile carries an inset ring on top of its border.
    expect(await speed.evaluate((e) => getComputedStyle(e).boxShadow)).not.toBe('none');
    expect((await speed.boundingBox())!.height).toBe(closed!.height);
    // The accessible name is the visible text: label, status, value, control.
    await expect(speed).not.toHaveAttribute('aria-label', /.*/);
    await expect(speed).toHaveAccessibleName('Speed Poor Mobile 40 · Desktop 95 Hide details');
  });

  test('Try again re-runs only the source behind that tile', async ({ page }) => {
    const calls = await mockBackends(page, { scanStatus: 503 });
    await warm(page, '/analyze/');
    await page.fill('#scan-url', 'https://example.com');
    await page.click('#scan-submit');
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-status]')).toHaveText(
      'Not measured',
      { timeout: 15000 },
    );
    await expect(page.locator('[data-scan-tile="speed"] [data-scan-status]')).toHaveText('Poor');
    const before = { ...calls };
    await page.locator('[data-scan-tile="airead"]').click();
    await page.locator('#scan-panel-airead').getByRole('button', { name: 'Try again' }).click();
    await expect(page.locator('[data-scan-tile="airead"] [data-scan-status]')).toHaveText(
      'Not measured',
    );
    await page.waitForTimeout(300);
    expect(calls.scan).toBe(before.scan + 1);
    expect(calls.mobile).toBe(before.mobile);
    expect(calls.desktop).toBe(before.desktop);
  });

  test('an invalid URL is rejected before any request', async ({ page }) => {
    const calls = await mockBackends(page);
    await warm(page, '/analyze/');
    await page.fill('#scan-url', 'ftp://example.com');
    await page.click('#scan-submit');
    await expect(page.locator('#scan-form-error')).toHaveText(
      'Only http:// and https:// URLs are supported.',
    );
    await expect(page.locator('[data-scan-results]')).toBeHidden();
    expect(calls).toEqual({ mobile: 0, desktop: 0, scan: 0 });
  });

  test('tiles are disclosure buttons and only one panel is open', async ({ page }) => {
    await mockBackends(page);
    await warm(page, '/analyze/');
    await page.fill('#scan-url', 'https://example.com');
    await page.click('#scan-submit');
    const speed = page.locator('[data-scan-tile="speed"]');
    const airead = page.locator('[data-scan-tile="airead"]');
    await expect(speed).toHaveAttribute('aria-expanded', 'false');
    await expect(speed).toHaveAttribute('aria-controls', 'scan-panel-speed');
    await speed.click();
    await expect(speed).toHaveAttribute('aria-expanded', 'true');
    await expect(speed).toHaveAccessibleName(/^Speed Poor .* Hide details$/);
    await expect(airead).toHaveAccessibleName(/^AI readability Partly readable .* Show details$/);
    await expect(page.locator('#scan-panel-speed')).toBeVisible();
    await airead.click();
    await expect(speed).toHaveAttribute('aria-expanded', 'false');
    await expect(airead).toHaveAttribute('aria-expanded', 'true');
    await expect(page.locator('#scan-panel-speed')).toBeHidden();
    await expect(page.locator('#scan-panel-airead')).toBeVisible();
    await airead.click();
    await expect(page.locator('#scan-panel-airead')).toBeHidden();
  });

  test('the fixture hook paints every tile without a network', async ({ page }) => {
    await warm(page, '/ai-readability/');
    await page.goto('/ai-readability/?fixture=full');
    await expect(page.locator('[data-scan-tile="speed"] [data-scan-status]')).toHaveText(
      'Needs work',
    );
    await expect(page.locator('[data-scan-tile="risk"] [data-scan-status]')).toHaveText(
      '2 flagged',
    );
  });
});

test.describe('shell details', () => {
  test('tiles open and close with Enter and Space', async ({ page }) => {
    await warm(page, '/analyze/');
    await page.goto('/analyze/?fixture=full');
    const speed = page.locator('[data-scan-tile="speed"]');
    await expect(speed).toBeVisible();
    await speed.focus();
    await page.keyboard.press('Enter');
    await expect(speed).toHaveAttribute('aria-expanded', 'true');
    await page.keyboard.press('Space');
    await expect(speed).toHaveAttribute('aria-expanded', 'false');
    await page.keyboard.press('Space');
    await expect(speed).toHaveAttribute('aria-expanded', 'true');
  });

  test('the panel region is named by the tile name', async ({ page }) => {
    await warm(page, '/analyze/');
    await page.goto('/analyze/?fixture=full');
    await page.locator('[data-scan-tile="speed"]').click();
    await expect(page.getByRole('region', { name: 'Speed', exact: true })).toBeVisible();
  });

  test('the request form note starts empty', async ({ page }) => {
    await page.goto('/analyze/');
    await expect(page.locator('#scan-lead-note')).toHaveValue('');
  });

  for (const path of PAGES) {
    test(`${path} has no duplicate ids`, async ({ page }) => {
      await page.goto(path);
      const dupes = await page.evaluate(() => {
        const seen = new Map<string, number>();
        for (const el of document.querySelectorAll('[id]')) {
          seen.set(el.id, (seen.get(el.id) ?? 0) + 1);
        }
        return [...seen].filter(([, n]) => n > 1).map(([id]) => id);
      });
      expect(dupes).toEqual([]);
    });

    test(`${path} sends no scan-ui event`, async ({ page }) => {
      await stubUmami(page);
      await page.goto(path);
      await page.waitForLoadState('networkidle');
      const events = (await trackedEvents(page)).filter((e) => e.name === 'scan-ui');
      expect(events).toEqual([]);
    });
  }
});

test.describe('layout', () => {
  test('one tile column on a phone, three on a desktop, no horizontal scroll', async ({ page }) => {
    await warm(page, '/analyze/');
    for (const [width, columns] of [
      [390, 1],
      [1280, 3],
    ] as const) {
      await page.setViewportSize({ width, height: 844 });
      await page.goto('/analyze/?fixture=full');
      await expect(page.locator('[data-scan-results]')).toBeVisible();
      const lefts = await page
        .locator('[data-scan-tile]')
        .evaluateAll((els) => els.map((e) => Math.round(e.getBoundingClientRect().left)));
      expect(new Set(lefts).size).toBe(columns);
      const overflow = await page.evaluate(
        () => document.documentElement.scrollWidth - document.documentElement.clientWidth,
      );
      expect(overflow).toBeLessThanOrEqual(0);
      const box = await page.locator('[data-scan-tile="speed"]').boundingBox();
      expect(box!.height).toBeGreaterThanOrEqual(44);
    }
  });

  for (const path of ['/analyze/', '/ai-readability/']) {
    test(`${path}: the skeleton and the tile swap shift the layout by at most 0.02`, async ({
      page,
    }) => {
      await page.addInitScript(() => {
        const w = window as unknown as { __cls: number };
        w.__cls = 0;
        new PerformanceObserver((list) => {
          for (const entry of list.getEntries()) {
            const shift = entry as PerformanceEntry & { hadRecentInput?: boolean; value?: number };
            if (!shift.hadRecentInput) w.__cls += shift.value ?? 0;
          }
        }).observe({ type: 'layout-shift', buffered: true });
      });
      await mockBackends(page, { delayMs: 1500 });
      await warm(page, `${path}`);
      await page.goto(`${path}`);
      await page.fill('#scan-url', 'https://example.com');
      await page.click('#scan-submit');
      await expect(page.locator('[data-scan-tile="speed"] [data-scan-status]')).toHaveText('Poor', {
        timeout: 15000,
      });
      await expect(page.locator('[data-scan-tile="risk"] [data-scan-status]')).toHaveText(
        '1 flagged',
      );
      await page.waitForTimeout(500);
      const cls = await page.evaluate(() => (window as unknown as { __cls: number }).__cls);
      expect(cls).toBeLessThanOrEqual(0.02);
    });
  }

  // Three steps are the tallest list: it must fit the room kept for it between
  // 640 and 1023 px as well, where the sentences wrap more.
  for (const [path, fixture] of [
    ['/analyze/', 'full'],
    ['/analyze/', 'sample-static'],
    ['/ai-readability/', 'full'],
    ['/ai-readability/', 'sample-static'],
  ] as const) {
    test(`${path}: the steps shift the layout by at most 0.02 at 768 px (${fixture})`, async ({
      page,
    }) => {
      await page.addInitScript(() => {
        const w = window as unknown as { __cls: number };
        w.__cls = 0;
        new PerformanceObserver((list) => {
          for (const entry of list.getEntries()) {
            const shift = entry as PerformanceEntry & { hadRecentInput?: boolean; value?: number };
            if (!shift.hadRecentInput) w.__cls += shift.value ?? 0;
          }
        }).observe({ type: 'layout-shift', buffered: true });
      });
      // 800 px high: the steps and the top of the form are on screen. A taller
      // screen also shows the form's topic list filling in, which this test is
      // not about.
      await page.setViewportSize({ width: 768, height: 800 });
      await mockScan(page, fixture, { scanDelay: 1500, psiDelay: 1500 });
      await warm(page, `${path}?ui=v2`);
      await page.goto(`${path}?ui=v2`);
      await page.fill('#scan-url', 'https://example.com');
      await page.click('#scan-submit');
      const block = page.locator('[data-scan-steps]');
      await expect(block).toBeVisible();
      const reserved = (await block.boundingBox())!.height;
      if (path === '/analyze/') {
        await expect(page.locator('[data-scan-step]')).toHaveCount(3, { timeout: 15000 });
      } else {
        await expect(page.locator('[data-scan-step]').first()).toBeVisible({ timeout: 15000 });
      }
      await expect(page.locator('[data-scan-tile="speed"] [data-scan-status]')).toHaveText('Poor');
      // The list fits the room kept for it: the block did not grow.
      expect((await block.boundingBox())!.height).toBeLessThanOrEqual(reserved + 1);
      await page.waitForTimeout(500);
      const cls = await page.evaluate(() => (window as unknown as { __cls: number }).__cls);
      expect(cls).toBeLessThanOrEqual(0.02);
    });
  }

  // A hosted result shows its notice only once the scan says so, which moves
  // the page once; it has its own ceiling.
  for (const path of ['/analyze/', '/ai-readability/']) {
    test(`${path}: a hosted result shifts the layout by at most 0.1`, async ({ page }) => {
      await page.addInitScript(() => {
        const w = window as unknown as { __cls: number };
        w.__cls = 0;
        new PerformanceObserver((list) => {
          for (const entry of list.getEntries()) {
            const shift = entry as PerformanceEntry & { hadRecentInput?: boolean; value?: number };
            if (!shift.hadRecentInput) w.__cls += shift.value ?? 0;
          }
        }).observe({ type: 'layout-shift', buffered: true });
      });
      await mockScan(page, 'hosted', { scanDelay: 1500, psiDelay: 1500 });
      await warm(page, `${path}?ui=v2`);
      await page.goto(`${path}?ui=v2`);
      await page.fill('#scan-url', 'https://studio.example.org');
      await page.click('#scan-submit');
      await expect(page.locator('[data-scan-tile="speed"] [data-scan-status]')).toHaveText('Poor', {
        timeout: 15000,
      });
      await expect(page.locator('[data-scan-fit-notice]')).toBeVisible();
      if (path === '/analyze/') await expect(page.locator('[data-scan-step]')).toHaveCount(3);
      else await expect(page.locator('[data-scan-step]').first()).toBeVisible();
      await page.waitForTimeout(500);
      const cls = await page.evaluate(() => (window as unknown as { __cls: number }).__cls);
      expect(cls).toBeLessThanOrEqual(0.1);
    });
  }

  test('/ai-readability/ results use the full tool width and start under the logo on a phone', async ({
    page,
  }) => {
    await warm(page, '/ai-readability/');
    await page.setViewportSize({ width: 390, height: 844 });
    await page.goto('/ai-readability/?fixture=full');
    await expect(page.locator('[data-scan-results]')).toBeVisible();
    const tile = await page.locator('[data-scan-tile="speed"]').boundingBox();
    const logo = await page.locator('header a[href="/"]').first().boundingBox();
    expect(Math.abs(tile!.x - logo!.x)).toBeLessThanOrEqual(0.5);
    expect(tile!.x).toBeLessThan(24);
    await page.setViewportSize({ width: 1280, height: 800 });
    await page.goto('/ai-readability/?fixture=full');
    await expect(page.locator('[data-scan-results]')).toBeVisible();
    const grid = await page.locator('[data-scan-tiles]').boundingBox();
    expect(grid!.width).toBeGreaterThan(900);
  });

  for (const path of ['/analyze/', '/ai-readability/']) {
    test(`${path}: the error path shifts the layout by at most 0.02 at 390 px`, async ({
      page,
    }) => {
      await page.addInitScript(() => {
        const w = window as unknown as { __cls: number };
        w.__cls = 0;
        new PerformanceObserver((list) => {
          for (const entry of list.getEntries()) {
            const shift = entry as PerformanceEntry & { hadRecentInput?: boolean; value?: number };
            if (!shift.hadRecentInput) w.__cls += shift.value ?? 0;
          }
        }).observe({ type: 'layout-shift', buffered: true });
      });
      await page.setViewportSize({ width: 390, height: 844 });
      await mockBackends(page, { psiStatus: 429, scanAbort: true, delayMs: 1500 });
      await warm(page, `${path}`);
      await page.goto(`${path}`);
      await page.fill('#scan-url', 'https://example.com');
      await page.click('#scan-submit');
      for (const p of ['speed', 'airead', 'risk']) {
        await expect(page.locator(`[data-scan-tile="${p}"] [data-scan-status]`)).toHaveText(
          'Not measured',
          { timeout: 15000 },
        );
      }
      await page.waitForTimeout(500);
      const cls = await page.evaluate(() => (window as unknown as { __cls: number }).__cls);
      expect(cls).toBeLessThanOrEqual(0.02);
    });
  }

  // The summary line keeps its height from the start of a scan to the last
  // answer, also when PageSpeed is slower than the scan (the common order) and
  // the elapsed counter shares the line with the final headline.
  for (const [width, rootPx] of [
    [320, 16],
    [390, 16],
    [320, 32],
  ] as const) {
    for (const fixture of ['full', 'hosted', 'blocked', 'unknown', 'ungraded', 'error'] as const) {
      test(`/ai-readability/: the summary line keeps its height and the counter stays off the headline with a slow PageSpeed at ${width} px, ${rootPx} px root (${fixture})`, async ({
        page,
      }) => {
        await page.setViewportSize({ width, height: 844 });
        // 32 px root: the layout of a 200% text zoom.
        if (rootPx !== 16) {
          await page.addInitScript((px) => {
            document.addEventListener('DOMContentLoaded', () => {
              document.documentElement.style.fontSize = `${px}px`;
            });
          }, rootPx);
        }
        if (fixture === 'error') {
          await mockBackends(page, { psiStatus: 429, scanAbort: true, delayMs: 1000 });
          await page.route('**/psi/v5/runPagespeed**', async (route) => {
            await new Promise((done) => setTimeout(done, 4000));
            await route.fulfill({
              status: 429,
              contentType: 'application/json',
              body: JSON.stringify({ error: { message: 'PSI rate limit' } }),
            });
          });
        } else {
          await mockScan(page, fixture, { scanDelay: 1000, psiDelay: 4000 });
        }
        await warm(page, '/ai-readability/');
        await page.goto('/ai-readability/');
        await page.fill('#scan-url', 'https://example.com');
        await page.click('#scan-submit');
        const summary = page.locator('p:has(> [data-scan-health])');
        await expect(summary).toBeVisible();
        const heights = new Set<number>();
        const sample = async () => {
          const seen = await summary.evaluate((p) => {
            const lines = [...p.querySelector('[data-scan-health]')!.getClientRects()];
            const c = p.querySelector('[data-scan-elapsed]')!.getBoundingClientRect();
            const hit =
              c.width > 0 &&
              lines.some(
                (r) =>
                  r.width > 0 &&
                  r.left < c.right &&
                  r.right > c.left &&
                  r.top < c.bottom &&
                  r.bottom > c.top,
              );
            const settled =
              p
                .closest('[data-scan-results]')!
                .querySelector<HTMLElement>('[data-scan-tile="airead"]')!.dataset.state !==
              'checking';
            return { height: Math.round(p.getBoundingClientRect().height), hit, settled };
          });
          expect(seen.hit, 'the counter overlaps the headline').toBe(false);
          // A headline longer than the room kept grows the line once, when it
          // lands; after that nothing (the counter clearing included) moves it.
          if (seen.settled) heights.add(seen.height);
        };
        await sample();
        // The scan answers at 1 s, PageSpeed at 4 s: sample the whole way.
        const speed = page.locator('[data-scan-tile="speed"] [data-scan-status]');
        for (let i = 0; i < 100; i += 1) {
          await sample();
          if ((await speed.textContent()) !== 'Checking…') break;
          await page.waitForTimeout(100);
        }
        await sample();
        await expect(speed).not.toHaveText('Checking…');
        await sample();
        expect([...heights]).toHaveLength(1);
      });
    }
  }
});

test.describe('the result view once the scan has answered', () => {
  // The wait hint describes the scan. On the checker pages it goes when the
  // scan's result lands, while PageSpeed is still on its way; /analyze/ keeps
  // it until the whole run is done, because there PageSpeed is the slow part.
  for (const [path, hintAfterScan] of [
    ['/ai-readability/', ''],
    ['/analyze/', 'Usually takes 20 to 40 seconds.'],
  ] as const) {
    test(`${path}: the wait hint ${hintAfterScan ? 'stays while PageSpeed is still running' : 'goes when the scan result lands'}`, async ({
      page,
    }) => {
      await mockScan(page, 'clean', { scanDelay: 500, psiDelay: 4000 });
      await warm(page, path);
      await page.goto(path);
      await page.fill('#scan-url', 'https://example.com');
      await page.click('#scan-submit');
      const hint = page.locator('[data-scan-hint]');
      await expect(hint).toHaveText('Usually takes 20 to 40 seconds.');
      await expect(page.locator('[data-scan-tile="airead"]')).not.toHaveAttribute(
        'data-state',
        'checking',
      );
      // PageSpeed has not answered yet.
      await expect(page.locator('[data-scan-tile="speed"] [data-scan-status]')).toHaveText(
        'Checking…',
      );
      await expect(hint).toHaveText(hintAfterScan);
      await expect(page.locator('[data-scan-tile="speed"] [data-scan-status]')).not.toHaveText(
        'Checking…',
        { timeout: 15000 },
      );
      await expect(hint).toHaveText('');
    });
  }

  // "Nothing urgent" is one line under the heading: the card takes the height
  // of what it says instead of the room kept for three steps.
  for (const width of [390, 768, 1280]) {
    test(`/ai-readability/: a result with nothing urgent has a compact next-steps card at ${width} px`, async ({
      page,
    }) => {
      await page.setViewportSize({ width, height: 900 });
      await mockScan(page, 'clean', { scanDelay: 500 });
      await warm(page, '/ai-readability/');
      await page.goto('/ai-readability/');
      await page.fill('#scan-url', 'https://example.com');
      await page.click('#scan-submit');
      const steps = page.locator('[data-scan-steps]');
      await expect(steps).toHaveAttribute('data-state', 'none');
      await expect(page.locator('[data-scan-steps-none]')).toHaveText(
        'Nothing urgent on this page. Open a panel for the details.',
      );
      const { height, contentBottom } = await steps.evaluate((el) => {
        const box = el.getBoundingClientRect();
        const last = [...el.children]
          .filter((c) => (c as HTMLElement).offsetParent !== null)
          .map((c) => c.getBoundingClientRect().bottom)
          .reduce((a, b) => Math.max(a, b), 0);
        return { height: box.height, contentBottom: box.bottom - last };
      });
      // The block ends one padding under its last line (1 rem), not a card's
      // worth of empty room.
      expect(contentBottom).toBeLessThanOrEqual(20);
      expect(height).toBeLessThan(200);
    });
  }

  test('/analyze/: the next-steps card keeps the room it holds for the steps', async ({ page }) => {
    await page.setViewportSize({ width: 1280, height: 900 });
    await mockScan(page, 'clean', { speed: 'good', scanDelay: 300 });
    await warm(page, '/analyze/');
    await page.goto('/analyze/');
    await page.fill('#scan-url', 'https://example.com');
    await page.click('#scan-submit');
    await expect(page.locator('[data-scan-steps]')).toHaveAttribute('data-state', 'none', {
      timeout: 15000,
    });
    const h = (await page.locator('[data-scan-steps]').boundingBox())!.height;
    expect(h).toBeGreaterThanOrEqual(13 * 16 - 1);
  });
});
