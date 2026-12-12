// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect } from '@playwright/test';
import { mockScan } from './helpers/scan-mock';
import { stubUmami, trackedEvents } from './helpers/umami';

// The tool pages under /ai-readability/: each runs the checker's scan and
// shows its own check first. The scanner and PageSpeed Insights are mocked.

const TOOLS = [
  {
    tool: 'robots-txt',
    h1: 'AI crawler checker: what your robots.txt lets AI crawlers fetch',
    lens: 'AI crawlers in robots.txt',
  },
  { tool: 'llms-txt', h1: 'llms.txt checker: find the llms.txt of any site', lens: 'llms.txt' },
  {
    tool: 'json-ld',
    h1: 'JSON-LD checker for AI crawlers: is your structured data in the HTML?',
    lens: 'Structured data',
  },
  {
    tool: 'markdown-negotiation',
    h1: 'Markdown for AI agents checker: test Accept: text/markdown',
    lens: 'Markdown on request',
  },
];

for (const t of TOOLS) {
  const path = `/ai-readability/${t.tool}/`;

  test.describe(path, () => {
    test('heading, form and bookmarklet belong to this tool', async ({ page }) => {
      await stubUmami(page);
      await page.goto(path);
      await expect(page.locator('h1')).toHaveText(t.h1);
      const form = page.locator('form[data-scan-box]');
      await expect(form).toHaveAttribute('action', path);
      await expect(form).toHaveAttribute('data-scan-tool', t.tool);
      expect(await page.locator('[data-bookmarklet]').getAttribute('href')).toContain(
        `${path}?src=bm&url=`,
      );
      expect(await page.locator('meta[name="robots"]').count()).toBe(0);
    });

    test('every FAQPage question is on the page with its answer', async ({ page }) => {
      await page.goto(path);
      const blocks = await page.locator('script[type="application/ld+json"]').allTextContents();
      const nodes = blocks.flatMap((b) => [JSON.parse(b)].flat());
      expect(nodes.map((n) => n['@type'])).toEqual(
        expect.arrayContaining(['WebApplication', 'FAQPage', 'BreadcrumbList']),
      );
      const faq = nodes.find((n) => n['@type'] === 'FAQPage');
      const visible = (await page.locator('main details').allTextContents()).map((s) =>
        s.replace(/\s+/g, ' ').trim(),
      );
      for (const item of faq.mainEntity) {
        const match = visible.find((s) => s.startsWith(item.name));
        expect(match, item.name).toBeTruthy();
        expect(match).toContain(item.acceptedAnswer.text);
      }
    });

    test('a scan shows this tool first and names it in the ai-scan event', async ({ page }) => {
      await mockScan(page, 'full');
      await stubUmami(page);
      await page.goto(path);
      await page.waitForLoadState('networkidle');
      await page.fill('#scan-url', 'studio.example.org');
      await page.click('#scan-submit');
      const lens = page.locator(`[data-scan-lens="${t.tool}"]`);
      await expect(lens).toHaveAttribute('data-state', 'done', { timeout: 15000 });
      await expect(lens.getByRole('heading')).toHaveText(t.lens);
      await expect(lens.locator('[data-scan-lens-summary]')).not.toBeEmpty();
      const lensTop = (await lens.boundingBox())!.y;
      const tilesTop = (await page.locator('[data-scan-tiles]').boundingBox())!.y;
      expect(lensTop).toBeLessThan(tilesTop);
      const scan = (await trackedEvents(page)).find((e) => e.name === 'ai-scan');
      expect(scan!.data).toMatchObject({ mode: 'page', source_path: path, tool: t.tool });
    });
  });
}

test.describe('tool pages without JavaScript', () => {
  test.use({ javaScriptEnabled: false });

  for (const t of TOOLS) {
    test(`/ai-readability/${t.tool}/ shows the example and the explainer`, async ({ page }) => {
      await page.goto(`/ai-readability/${t.tool}/`);
      await expect(page.locator('h1')).toHaveText(t.h1);
      await expect(page.locator('[data-tool-sample]')).toBeVisible();
      await expect(page.locator('.tool-explainer h2').first()).toBeVisible();
      await expect(page.locator('#scan-form')).toBeHidden();
    });
  }
});

test('the checker links to every tool page', async ({ page }) => {
  await page.goto('/ai-readability/');
  const hrefs = await page
    .locator('[data-airead-tools] a')
    .evaluateAll((as) => as.map((a) => a.getAttribute('href')));
  expect(hrefs).toEqual(TOOLS.map((t) => `/ai-readability/${t.tool}/`));
});

test('the checker FAQ points the robots.txt and llms.txt questions to their tool pages', async ({
  page,
}) => {
  await page.goto('/ai-readability/');
  const hrefs = await page
    .locator('[data-faq-more] a')
    .evaluateAll((as) => as.map((a) => a.getAttribute('href')));
  expect(hrefs).toEqual(['/ai-readability/robots-txt/', '/ai-readability/llms-txt/']);
});
