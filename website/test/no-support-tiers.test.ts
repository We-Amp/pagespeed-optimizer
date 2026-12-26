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
// existing customers find their invoices. What a running IISpeed subscription
// includes is on the migration page and in the terms, pinned below.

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
  /\bpaid support\b|\bwe sell\b|\b(?:Standard|Priority|Enterprise)(?:-level)? support\b|\bBuy (?:Standard|Priority)\b|\bsupport (?:tiers?|plans?|pricing)\b/i;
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
      'Paid support by email',
      'We sell support',
      'Priority-level support for your team',
      'Support pricing',
      'See support plans',
    ]) {
      expect(TIER.test(bad), bad).toBe(true);
    }
    expect(PRICE.test('from €7,500 a year')).toBe(true);
    expect(CHECKOUT.test('https://mpspro.onfastspring.com/support-standard-annual')).toBe(true);
    for (const good of ['Enterprise Linux 9', 'priority hints']) {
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
    ];
    expect(files.length).toBeGreaterThan(50);
    expect(files.flatMap((f) => hits(f, readFileSync(f, 'utf8').replace(PORTAL, '')))).toEqual([]);
  });
});

describe('existing IISpeed customers', () => {
  it('the migration page says what a running subscription includes, and no response time', () => {
    const page = readFileSync(path.join(ROOT, 'src/content/docs/migrate-from-iispeed.md'), 'utf8');
    expect(page).toContain(
      'A running IISpeed subscription includes help by email with the move and with mod_pagespeed, at no extra cost, for as long as it runs.',
    );
    expect(page).not.toMatch(/Standard support|first-response|business days?/i);
  });

  it('/terms/ says the same, and names no plan', () => {
    const terms = readFileSync(path.join(ROOT, 'src/pages/terms.astro'), 'utf8').replace(
      /\s+/g,
      ' ',
    );
    expect(terms).toContain(
      'A running IISpeed subscription includes help by email, with the move to mod_pagespeed and with mod_pagespeed itself, at no extra cost, for as long as it runs.',
    );
    expect(terms).toContain('We no longer sell support subscriptions.');
    expect(terms).not.toMatch(
      /\bStandard\b|\bPriority\b|\bEnterprise\b|\btiers?\b|first-response|severity 1|business days?/,
    );
  });

  it('/terms/ promises no advance notice of security releases', () => {
    const terms = readFileSync(path.join(ROOT, 'src/pages/terms.astro'), 'utf8').replace(
      /\s+/g,
      ' ',
    );
    expect(terms).not.toMatch(
      /advance notices?|security contact|\bnotices? (?:is|are) confidential/i,
    );
    // Everyone gets a security fix at the same time.
    expect(terms).toContain(
      'Security fixes reach every user at the same time, through the public channels.',
    );
  });

  it('the rate promise is about renewing an IISpeed subscription, wherever it stands', () => {
    for (const file of [
      'src/data/faq-pricing.ts',
      'src/pages/support.astro',
      'src/pages/alternatives/iispeed.astro',
    ]) {
      const text = readFileSync(path.join(ROOT, file), 'utf8').replace(/\s+/g, ' ');
      const all = text.match(/keep their current rate[^.]*\./g) ?? [];
      expect(all.length, file).toBeGreaterThan(0);
      for (const promise of all) {
        expect(promise, file).toBe(
          'keep their current rate when they renew their IISpeed subscription.',
        );
      }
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
