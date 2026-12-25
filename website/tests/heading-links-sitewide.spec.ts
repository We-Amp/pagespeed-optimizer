// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Sitewide guard for heading links. The text of every section heading is a
// link to the heading (src/lib/rehype-heading-anchors.mjs on Markdown pages,
// src/components/SectionHeading.astro on template pages), and the "#" hint is
// CSS generated content. An earlier permalink wrote the "#" into the heading,
// so a copy, reader mode, crawlers and a Markdown copy of the page read
// "Roll back#". Every static page, docs page, how-it-works page and blog
// post is loaded, plus representative pages of the dynamic routes (filter
// pages, examples, Core Web Vitals pages), and every linked heading checked:
//
//   - the link holds all of the heading's text and the "#" adds nothing:
//     textContent, innerText and a selection of the heading read the same as
//     the link's own text;
//   - its accessible name is its own text, read once;
//   - the hint is generated content after the link text;
//   - on a screen that can hover, the hint is invisible until the link is
//     hovered or focused;
//   - on a touch screen, the hint is faint and keeps a gap to the text.
//
// No check looks for a literal "#": a heading may end in one ("C#"). That
// every section heading has the link is checked at build time
// (`npm run check:content`, rule heading-link).

import { test, expect, devices, type Page } from '@playwright/test';
import { readdirSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { axQuery } from './helpers/ax-tree';

const SRC = fileURLToPath(new URL('../src', import.meta.url));

/**
 * A page that forwards by itself can leave while a check still reads it, so it
 * is skipped. Only a tag at the start of a line counts: a page may show the
 * same tag inside a code example.
 */
const FORWARDS = /^\s*<meta\s[^>]*http-equiv=["']refresh["']/im;

/** Static routes under src/pages, with the same exclusions as links.spec. */
function staticRoutes(): string[] {
  const out: string[] = [];
  for (const entry of readdirSync(`${SRC}/pages`, { recursive: true }) as string[]) {
    const rel = entry.replace(/\\/g, '/');
    if (!rel.endsWith('.astro') || rel.includes('[')) continue;
    if (rel === '404.astro' || rel === '500.astro') continue;
    if (rel.startsWith('1.0/') || rel.startsWith('1.1/') || rel.startsWith('api/')) continue;
    if (FORWARDS.test(readFileSync(`${SRC}/pages/${rel}`, 'utf8'))) continue;
    if (rel === 'index.astro') out.push('/');
    else if (rel.endsWith('/index.astro')) out.push(`/${rel.slice(0, -'/index.astro'.length)}/`);
    else out.push(`/${rel.slice(0, -'.astro'.length)}/`);
  }
  return out.sort();
}

/** Routes of a content collection: one page per Markdown file. */
function collectionRoutes(dir: string, prefix: string): string[] {
  return readdirSync(`${SRC}/content/${dir}`)
    .filter((f) => /\.mdx?$/.test(f))
    .map((f) => `${prefix}${f.replace(/\.mdx?$/, '')}/`)
    .sort();
}

const DOCS = collectionRoutes('docs', '/docs/');
const HOW = collectionRoutes('how-it-works', '/how-it-works/');
// Blog drafts have no page; the check below skips a 404 only for the blog.
const BLOG = collectionRoutes('blog', '/blog/');
const STATIC = staticRoutes();

interface Reading {
  textContent: string;
  innerText: string;
  selection: string;
}

interface HeadingFacts {
  tag: string;
  id: string;
  heading: Reading;
  link: Reading;
}

/**
 * Every visible heading whose text is a link to itself, read the way a reader,
 * a copy or a crawler reads it: the whole heading, and the link alone.
 */
async function headingTexts(page: Page): Promise<HeadingFacts[]> {
  return page.locator(':is(h2, h3, h4)[id] > a.heading-link').evaluateAll((links) => {
    const read = (el: HTMLElement) => {
      const sel = window.getSelection();
      let selection = '';
      if (sel) {
        const range = document.createRange();
        range.selectNodeContents(el);
        sel.removeAllRanges();
        sel.addRange(range);
        selection = sel.toString();
        sel.removeAllRanges();
      }
      return { textContent: el.textContent ?? '', innerText: el.innerText, selection };
    };
    const out = [];
    for (const a of links as HTMLElement[]) {
      const el = a.parentElement as HTMLElement;
      // checkVisibility also skips the body of a closed <details>, which
      // keeps its layout boxes but leaves the accessibility tree.
      if (!el.checkVisibility()) continue;
      out.push({ tag: el.tagName.toLowerCase(), id: el.id, heading: read(el), link: read(a) });
    }
    return out;
  });
}

const squash = (s: string) => s.replace(/\s+/g, ' ').trim();

async function load(page: Page, path: string): Promise<boolean> {
  const res = await page.goto(path, { waitUntil: 'load' });
  if (res?.status() === 404 && path.startsWith('/blog/')) return false; // a draft
  expect(res?.status(), `${path} status`).toBe(200);
  return true;
}

// Dynamic routes ([name], [slug], [metric]) have no file per page; these are
// representative pages of each, with h2 and h3 section headings.
const DYNAMIC = [
  '/docs/filters/rewrite_images/',
  '/docs/filters/lazyload_images/',
  '/examples/combine_css/',
  '/examples/rewrite_images/',
  '/core-web-vitals/lcp/',
  '/core-web-vitals/inp/',
];

const ALL = [...STATIC, ...DOCS, ...HOW, ...BLOG, ...DYNAMIC];

// A device descriptor's browser type cannot change inside a describe group.
const device = (name: string) => {
  const { defaultBrowserType: _ignored, ...rest } = devices[name];
  return rest;
};

test.describe('heading links, every page type', () => {
  // Reduced motion turns the hint's fade off (global.css), so the hover check
  // reads the end state at once instead of waiting out the transition.
  test.use({ ...device('Desktop Chrome'), reducedMotion: 'reduce' });

  for (const path of ALL) {
    test(`${path}`, async ({ page }) => {
      if (!(await load(page, path))) return;

      // The link holds the whole text, and the "#" adds no character to the
      // text a reader, a copy or a crawler takes from the heading.
      const headings = await headingTexts(page);
      for (const h of headings) {
        for (const how of ['textContent', 'innerText', 'selection'] as const) {
          expect(squash(h.heading[how]), `${h.tag}#${h.id} ${how}`).toBe(squash(h.link[how]));
        }
      }

      // Accessible names: a linked heading is named by its own text, once.
      const names = (await axQuery(page, 'body', 'heading')).map((h) => squash(h.name));
      for (const h of headings) {
        // innerText, not textContent: the accessibility tree reads the
        // rendered text, so an uppercase eyebrow heading is named in capitals.
        const text = squash(h.heading.innerText);
        expect(names, `name of ${h.tag}#${h.id}`).toContain(text);
        expect(names, `name of ${h.tag}#${h.id}`).not.toContain(`${text} ${text}`);
      }
      if (headings.length === 0) return;

      const links = page.locator(':is(h2, h3, h4)[id] > a.heading-link');
      const facts = await links.evaluateAll((els) =>
        els.map((a) => ({
          after: getComputedStyle(a, '::after').content,
          opacity: getComputedStyle(a, '::after').opacity,
          cursor: getComputedStyle(a).cursor,
          href: a.getAttribute('href'),
          id: a.parentElement?.id,
        })),
      );
      for (const f of facts) {
        expect(f.after, `hint glyph in #${f.id}`).toMatch(/^"#"/);
        expect(f.href).toBe(`#${f.id}`);
        expect(f.cursor, `cursor in #${f.id}`).toBe('pointer');
        // Hidden on a screen that can hover until hovered or focused.
        expect(f.opacity, `resting hint opacity in #${f.id}`).toBe('0');
      }

      // Hovering the link reveals the hint and leaving hides it again;
      // checked on the first visible link of the page (the rule is the same
      // for every link; the resting state of all of them is checked above).
      const hintOpacity = (a: typeof links) =>
        a.evaluate((el) => getComputedStyle(el, '::after').opacity);
      const count = await links.count();
      for (let i = 0; i < count; i++) {
        const link = links.nth(i);
        if (!(await link.isVisible())) continue;
        await link.hover();
        await expect.poll(() => hintOpacity(link)).toBe('1');
        await page.mouse.move(0, 0);
        await expect.poll(() => hintOpacity(link)).toBe('0');
        break;
      }
    });
  }
});

test.describe('heading links on a touch screen', () => {
  test.use(device('Pixel 5'));

  for (const path of [...DOCS, ...HOW]) {
    test(`${path}`, async ({ page }) => {
      await load(page, path);
      expect(await page.evaluate(() => matchMedia('(hover: none)').matches)).toBe(true);

      // A visible hint is faint and never abuts the heading text: at least
      // 4px of margin before the drawn "#".
      const hints = await page.locator('main :is(h2, h3, h4) > a.heading-link').evaluateAll((els) =>
        els
          .filter((a) => a.getClientRects().length > 0)
          .map((a) => {
            const cs = getComputedStyle(a, '::after');
            return { id: a.parentElement?.id, opacity: cs.opacity, gap: parseFloat(cs.marginLeft) };
          }),
      );
      for (const g of hints) {
        expect(g.opacity, `touch hint opacity in #${g.id}`).toBe('0.4');
        expect(g.gap, `gap before "#" in #${g.id}`).toBeGreaterThanOrEqual(4);
      }
    });
  }
});
