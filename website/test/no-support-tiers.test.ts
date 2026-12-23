// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// no-support-tiers.test.ts: the site sells no support plans. No page states a
// support price, names a tier or links to a checkout. Two layers:
//
//   1. Source (always runs): pages, components, layouts, data and the agent
//      files. Published blog posts and release notes are not scanned here.
//   2. Built output (runs after `npm run build`, skips itself otherwise): every
//      page in dist/client, /pricing/ and /support/ in detail.
//
// One exception: /contact/ keeps the one link to the customer portal, where
// existing customers find their invoices. Running IISpeed subscriptions count as
// Standard support: /terms/ and the IISpeed migration page say what that is, and
// the wording is pinned below.

import { existsSync, readFileSync, readdirSync, statSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { describe, expect, it } from 'vitest';
import { ISSUES_URL, SUPPORT_EMAIL, SUPPORT_GROUPS } from '../src/data/product-facts.mjs';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const DIST = path.join(ROOT, 'dist/client');
const BUILT = existsSync(path.join(DIST, 'pricing/index.html'));

const PORTAL = 'https://mpspro.onfastspring.com/account';
const CHECKOUT = /onfastspring\.com/i;
const TIER =
  /\b(?:Standard|Priority|Enterprise)(?:-level)? support\b|\bBuy (?:Standard|Priority)\b|\bsupport (?:tiers?|plans?|pricing)\b/i;
// The amounts that were published: three yearly prices and the audit.
const PRICE = /(?:€|&euro;)\s?(?:490|1,900|7,500|950)\b/;

function walk(dir: string, keep: RegExp): string[] {
  return readdirSync(dir).flatMap((name) => {
    const abs = path.join(dir, name);
    if (statSync(abs).isDirectory()) return walk(abs, keep);
    return keep.test(name) ? [abs] : [];
  });
}

function hits(file: string, text: string): string[] {
  const rel = path.relative(ROOT, file);
  return [CHECKOUT, TIER, PRICE].flatMap((re) => {
    const m = text.match(re);
    return m ? [`${rel}: ${m[0]}`] : [];
  });
}

describe('no support tiers: sources', () => {
  it('the matchers catch what they are for', () => {
    for (const bad of [
      'Standard support is a ticket channel',
      'Priority-level support for your team',
      'Support pricing',
      'See support plans',
    ]) {
      expect(TIER.test(bad), bad).toBe(true);
    }
    expect(PRICE.test('from €7,500 a year')).toBe(true);
    expect(CHECKOUT.test('https://mpspro.onfastspring.com/support-standard-annual')).toBe(true);
    for (const good of ['Enterprise Linux 9', 'paid support by email', 'priority hints']) {
      expect(TIER.test(good), good).toBe(false);
    }
  });

  it('no page, component, layout or data source sells support', () => {
    const files = [
      ...['src/pages', 'src/components', 'src/layouts', 'src/data'].flatMap((d) =>
        walk(path.join(ROOT, d), /\.(?:astro|ts|mjs)$/),
      ),
      path.join(ROOT, 'public/llms.txt'),
      path.join(ROOT, 'public/.well-known/ai-plugin.json'),
    ].filter((f) => path.relative(ROOT, f) !== path.join('src', 'pages', 'terms.astro'));
    expect(files.length).toBeGreaterThan(50);
    expect(files.flatMap((f) => hits(f, readFileSync(f, 'utf8').replace(PORTAL, '')))).toEqual([]);
  });
});

describe('existing IISpeed customers', () => {
  it('/terms/ keeps the Standard support promise, and no other tier', () => {
    const terms = readFileSync(path.join(ROOT, 'src/pages/terms.astro'), 'utf8').replace(
      /\s+/g,
      ' ',
    );
    for (const promise of [
      'A running IISpeed subscription counts as Standard support:',
      'Standard support: First response within 2 business days.',
      'Support runs on CET business days, and business hours are CET.',
      'advance notice of security releases',
      'Advance notices of security releases.',
    ]) {
      expect(terms).toContain(promise);
    }
    expect(terms).not.toMatch(/\bPriority\b|\bEnterprise\b|\btiers?\b/);
  });

  it('the migration page states the support they keep, in full', () => {
    const page = readFileSync(path.join(ROOT, 'src/content/docs/migrate-from-iispeed.md'), 'utf8');
    for (const promise of [
      'counts as Standard support for mod_pagespeed, at no extra cost, for as long as it runs',
      'a ticket and email channel',
      'within 2 business days, on CET business days',
      'one person at your organization who can open tickets',
    ]) {
      expect(page).toContain(promise);
    }
  });

  it('/pricing/ and /support/ keep the promise on their rate', () => {
    for (const file of ['src/data/faq-pricing.ts', 'src/pages/support.astro']) {
      const text = readFileSync(path.join(ROOT, file), 'utf8').replace(/\s+/g, ' ');
      expect(text, file).toContain('Existing customers keep their current rate.');
    }
  });
});

if (!BUILT) {
  // eslint-disable-next-line no-console
  console.log(
    `[no-support-tiers] built output not found under ${DIST}; skipping the built-page ` +
      'check. Run "npm run build" first to exercise it.',
  );
}

describe.runIf(BUILT)('no support tiers: built pages', () => {
  const read = (rel: string) => readFileSync(path.join(DIST, rel), 'utf8');

  it('no page links to the store, except the customer portal on /contact/', () => {
    const linking = walk(DIST, /\.html$/).filter((f) => CHECKOUT.test(readFileSync(f, 'utf8')));
    expect(linking.map((f) => path.relative(DIST, f))).toEqual([
      path.join('contact', 'index.html'),
    ]);
    const urls = read('contact/index.html').match(/https:\/\/[a-z.]*onfastspring\.com[^"'<\s]*/g);
    expect(new Set(urls)).toEqual(new Set([PORTAL]));
  });

  it('no page states one of the former support prices', () => {
    const priced = walk(DIST, /\.(?:html|md|txt|json)$/).filter((f) =>
      PRICE.test(readFileSync(f, 'utf8')),
    );
    expect(priced.map((f) => path.relative(DIST, f))).toEqual([]);
  });

  for (const page of ['pricing', 'support']) {
    it(`/${page}/ names the groups, the issue tracker and the address, and no amount`, () => {
      const html = read(`${page}/index.html`);
      for (const group of SUPPORT_GROUPS) expect(html).toContain(`href="${group.url}"`);
      expect(html).toContain(`href="${ISSUES_URL}"`);
      expect(html).toContain(`href="mailto:${SUPPORT_EMAIL}"`);
      expect(html).not.toMatch(/€|&euro;|OfferCatalog/);
      expect(hits(page, html)).toEqual([]);
    });
  }
});
