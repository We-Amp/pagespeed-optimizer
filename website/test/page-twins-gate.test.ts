// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Every page in the sitemap has a Markdown twin, so an agent that asks for
// text/markdown gets Markdown on its first request (the web server answers
// the page URL with the twin). Reads the build output: like anchor-gate, it
// skips itself when dist/client is absent (CI's unit job runs without a
// build) and runs for real after `npm run build`.
//
// Checked:
// - every sitemap URL has its twin (src/lib/page-twin-markdown.mjs
//   twinPathFor) and advertises it in <head>, or is listed in
//   test/fixtures/markdown-twin-exclusions.txt (a listed page must still be in
//   the sitemap and must not have a twin);
// - every advertised twin exists;
// - every .md file in the build is the twin of a built page, apart from the
//   recipes, so the web server can name the page as the twin's canonical;
// - the twins made from HTML carry no markup or relative links.

import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { describe, expect, it } from 'vitest';
import { twinPathFor } from '../src/lib/page-twin-markdown.mjs';
import { advertisedTwin } from '../scripts/build-page-twins.mjs';

const WEBSITE_ROOT = fileURLToPath(new URL('..', import.meta.url));
const DIST = path.join(WEBSITE_ROOT, 'dist/client');
const SITEMAP = path.join(DIST, 'sitemap-0.xml');
const BUILT = existsSync(SITEMAP);

if (!BUILT) {
  // eslint-disable-next-line no-console
  console.log(
    `[page-twins-gate] ${SITEMAP} not found: skipping the Markdown-twin check. ` +
      'Run "npm run build" first to exercise it.',
  );
}

const EXCLUSIONS = new Set(
  readFileSync(path.join(WEBSITE_ROOT, 'test/fixtures/markdown-twin-exclusions.txt'), 'utf8')
    .split('\n')
    .map((l) => l.replace(/#.*/, '').trim())
    .filter(Boolean),
);

function sitemapPaths(): string[] {
  const xml = readFileSync(SITEMAP, 'utf8');
  return [...xml.matchAll(/<loc>([^<]+)<\/loc>/g)].map((m) => new URL(m[1]).pathname);
}

function files(dir: string, ext: string): string[] {
  const out: string[] = [];
  for (const e of readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) out.push(...files(p, ext));
    else if (e.name.endsWith(ext)) out.push(p);
  }
  return out;
}

const pageHtml = (p: string) => path.join(DIST, p, 'index.html');

describe.skipIf(!BUILT)('Markdown twins in the build', () => {
  it('every sitemap page has a twin and advertises it, or is listed as excluded', () => {
    const missing: string[] = [];
    for (const p of sitemapPaths()) {
      if (EXCLUSIONS.has(p)) continue;
      const twin = twinPathFor(p);
      if (!twin || !existsSync(path.join(DIST, twin))) {
        missing.push(`${p}: no twin file ${twin ?? '(path has no twin form)'}`);
        continue;
      }
      const html = existsSync(pageHtml(p)) ? readFileSync(pageHtml(p), 'utf8') : '';
      if (advertisedTwin(html) !== twin) missing.push(`${p}: <head> does not advertise ${twin}`);
    }
    expect(missing).toEqual([]);
  });

  it('the exclusion list names only sitemap pages without a twin', () => {
    const inSitemap = new Set(sitemapPaths());
    const stale = [...EXCLUSIONS].filter((p) => {
      const twin = twinPathFor(p);
      return !inSitemap.has(p) || (twin !== null && existsSync(path.join(DIST, twin)));
    });
    expect(stale).toEqual([]);
  });

  it('every advertised twin exists', () => {
    const broken = files(DIST, '.html')
      .map((f) => [f, advertisedTwin(readFileSync(f, 'utf8'))] as const)
      .filter(([, twin]) => twin && !existsSync(path.join(DIST, twin)))
      .map(([f, twin]) => `${path.relative(DIST, f)} -> ${twin}`);
    expect(broken).toEqual([]);
  });

  it('every .md file is the twin of a built page (recipes apart)', () => {
    const strays = files(DIST, '.md')
      .map((f) => '/' + path.relative(DIST, f).split(path.sep).join('/'))
      .filter((rel) => !rel.startsWith('/recipes/'))
      .filter((rel) => {
        const page = rel === '/index.md' ? '/' : rel.replace(/\.md$/, '/');
        return twinPathFor(page) !== rel || !existsSync(pageHtml(page));
      });
    expect(strays).toEqual([]);
  });

  it('twins made from HTML are clean Markdown', () => {
    const bad: string[] = [];
    for (const p of sitemapPaths()) {
      const twin = twinPathFor(p);
      if (!twin || EXCLUSIONS.has(p)) continue;
      const md = readFileSync(path.join(DIST, twin), 'utf8');
      // The body after the header lines (an own-route twin keeps its
      // description as written). Code samples may show markup; prose escapes it.
      const prose = md
        .slice(md.indexOf('\nCanonical URL: '))
        .replace(/```[\s\S]*?```/g, '')
        .replace(/`[^`\n]*`/g, '');
      if (!md.startsWith('# ')) bad.push(`${twin}: does not open with an H1`);
      if (!md.includes(`Canonical URL: https://modpagespeed.com${p}`))
        bad.push(`${twin}: no canonical URL line`);
      if (/(?<!\\)<(script|style|svg|nav|button|form)\b/i.test(prose))
        bad.push(`${twin}: markup left`);
      if (/\]\((?!https?:|mailto:|tel:)/.test(prose)) bad.push(`${twin}: relative link`);
    }
    expect(bad).toEqual([]);
  });
});
