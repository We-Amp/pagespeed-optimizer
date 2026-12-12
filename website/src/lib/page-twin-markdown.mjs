// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Markdown twins of the pages that are not built from Markdown (home, pricing,
// download, the comparison and server pages, the guides, ...). The docs and
// blog pages render their twin from their Markdown source
// (src/lib/docs-markdown.mjs, src/lib/blog-markdown.mjs); these pages exist
// only as Astro templates, so their twin is made from the built HTML: the
// page's <main> without the navigation, the interactive controls and the
// decorative icons, with every link and image made absolute. It is the same
// text a visitor reads, in the same order, and the tables keep their values.
//
// scripts/build-page-twins.mjs writes them after the build, next to the page
// (/pricing/ -> /pricing.md, / -> /index.md). The layout advertises the twin
// in <head>, and the web server answers a request for the page that asks for
// text/markdown with it.

import { fromHtml } from 'hast-util-from-html';
import { toMdast } from 'hast-util-to-mdast';
import { toMarkdown } from 'mdast-util-to-markdown';
import { gfmToMarkdown } from 'mdast-util-gfm';

export const SITE_ORIGIN = 'https://modpagespeed.com';

/**
 * The twin of a page path: `/a/b/` -> `/a/b.md`, `/` -> `/index.md`. Only
 * paths made of letters, digits, `_` and `-` per segment, ending in a slash,
 * have one (the web server builds the same path from the same characters);
 * anything else returns null.
 * @param {string} pathname
 * @returns {string | null}
 */
export function twinPathFor(pathname) {
  if (pathname === '/') return '/index.md';
  const m = pathname.match(/^\/((?:[A-Za-z0-9_-]+\/)*[A-Za-z0-9_-]+)\/$/);
  return m ? `/${m[1]}.md` : null;
}

// Elements that are never page text: scripts and styles, the interactive
// controls (the scan box, the copy buttons, the forms and dialogs), the
// navigation (breadcrumb row, "on this page", related links) and icons.
const DROP_TAGS = new Set([
  'script',
  'style',
  'noscript',
  'template',
  'svg',
  'canvas',
  'button',
  'input',
  'select',
  'textarea',
  'label',
  'form',
  'dialog',
  'nav',
  'iframe',
  'object',
  'embed',
  'video',
  'audio',
]);

const BREAKPOINT_HIDDEN = /^(?:sm|md|lg|xl|2xl):hidden$/;

/**
 * @param {any} node a hast element
 */
function dropped(node) {
  if (DROP_TAGS.has(node.tagName)) return true;
  const p = node.properties ?? {};
  if (p.hidden !== undefined && p.hidden !== false && p.hidden !== null) return true;
  if (String(p.ariaHidden) === 'true') return true;
  // data-pagefind-ignore marks chrome inside <main> (breadcrumb row, the
  // scan interface, the no-JavaScript lead form): the same parts the site
  // search leaves out of its excerpts.
  if (p.dataPagefindIgnore !== undefined) return true;
  /** @type {string[]} */
  const cls = Array.isArray(p.className) ? p.className.map(String) : [];
  // Hidden until a script shows it (scan results, demo panels).
  if (cls.includes('hidden') && !cls.some((c) => /^(?:sm|md|lg|xl|2xl):(?!hidden)/.test(c)))
    return true;
  // A narrow-screen copy of content the page also lays out for wide screens
  // (the stacked cards under a comparison table): keep the wide one only.
  if (!cls.includes('hidden') && cls.some((c) => BREAKPOINT_HIDDEN.test(c))) return true;
  return false;
}

/**
 * @param {string} url
 * @param {string} base
 */
function absolute(url, base) {
  if (!url || /^(mailto|tel|data|javascript):/i.test(url)) return url;
  try {
    return new URL(url, base).href;
  } catch {
    return url;
  }
}

/** @param {any} node */
const isLink = (node) => node.type === 'element' && node.tagName === 'a';
/** @param {any} node */
const isBlank = (node) => node.type === 'comment' || (node.type === 'text' && !node.value.trim());

/**
 * Remove dropped elements and comments, make links and images absolute, and
 * reshape the few widgets that have no Markdown form of their own.
 * @param {any} node
 * @param {string} base
 */
function prune(node, base) {
  if (!node.children) return;
  // Option pickers (radio inputs with labels, one panel per option): the
  // inputs are gone, so each label moves to the top of its panel.
  const picker = node.children.find(
    (c) => c.type === 'element' && c.properties?.role === 'radiogroup',
  );
  if (picker) {
    const labels = picker.children.filter((c) => c.type === 'element' && c.tagName === 'label');
    node.children = node.children.filter((c) => c !== picker);
    for (const panel of node.children) {
      const i = Number(panel.properties?.dataIndex);
      if (panel.type !== 'element' || !labels[i]) continue;
      panel.children.unshift({
        type: 'element',
        tagName: 'p',
        properties: {},
        children: [
          { type: 'element', tagName: 'strong', properties: {}, children: labels[i].children },
        ],
      });
    }
  }
  node.children = node.children.filter(
    (c) => c.type !== 'comment' && !(c.type === 'element' && dropped(c)),
  );
  for (const c of node.children) {
    if (c.type !== 'element') continue;
    // A section heading's text is a link to the heading itself
    // (<h2 id="x"><a href="#x">…</a></h2>). The twin keeps the heading as
    // plain text: `## Install`, not `## [Install](…#install)`.
    if (/^h[1-6]$/.test(c.tagName) && c.properties?.id) {
      const self = `#${c.properties.id}`;
      c.children = c.children.flatMap((k) =>
        isLink(k) && k.properties?.href === self ? k.children : [k],
      );
    }
    const p = c.properties ?? {};
    if (typeof p.href === 'string') p.href = absolute(p.href, base);
    if (typeof p.src === 'string') p.src = absolute(p.src, base);
    // A responsive image: the Markdown keeps one URL, the plain src.
    delete p.srcSet;
    // A FAQ question (<details><summary>) reads as a bold line.
    if (c.tagName === 'summary') {
      c.tagName = 'p';
      c.children = [{ type: 'element', tagName: 'strong', properties: {}, children: c.children }];
    }
    // A shell command shown outside <pre> (the install picker) keeps its
    // line breaks as a code block.
    if (c.tagName === 'code' && node.tagName !== 'pre' && textOf(c).includes('\n')) {
      c.tagName = 'pre';
      c.children = [{ type: 'element', tagName: 'code', properties: {}, children: c.children }];
    }
    prune(c, base);
  }
  // A link left with no text (an icon-only link, once its icon is gone) has
  // nothing to read.
  node.children = node.children.filter(
    (c) => !(isLink(c) && !textOf(c).trim() && !find(c, (n) => n.tagName === 'img')),
  );
  // A row of two or more buttons (links side by side) becomes a list, so the
  // links do not run together into one line.
  const kids = node.children.filter((c) => !isBlank(c));
  if (node.tagName !== 'p' && kids.length > 1 && kids.every(isLink)) {
    node.children = [
      {
        type: 'element',
        tagName: 'ul',
        properties: {},
        children: kids.map((a) => ({
          type: 'element',
          tagName: 'li',
          properties: {},
          children: [a],
        })),
      },
    ];
  }
}

/**
 * @param {any} node
 * @param {(n: any) => boolean} test
 * @returns {any}
 */
function find(node, test) {
  if (test(node)) return node;
  for (const c of node.children ?? []) {
    const hit = find(c, test);
    if (hit) return hit;
  }
  return null;
}

/** @param {any} node */
function textOf(node) {
  if (node.type === 'text') return node.value;
  return (node.children ?? []).map(textOf).join('');
}

/**
 * `[Buy Standard ](…)` -> `[Buy Standard](…)`: the space an icon left behind.
 * @param {any} node an mdast node
 */
function trimLinkText(node) {
  if (node.type === 'link' && node.children?.length) {
    const first = node.children[0];
    const last = node.children[node.children.length - 1];
    if (first.type === 'text') first.value = first.value.replace(/^\s+/, '');
    if (last.type === 'text') last.value = last.value.replace(/\s+$/, '');
  }
  for (const c of node.children ?? []) trimLinkText(c);
}

/**
 * The Markdown twin of a built page.
 * @param {string} html the page's built HTML
 * @param {string} pathname the page path (`/pricing/`)
 * @returns {string}
 */
export function pageTwinMarkdown(html, pathname) {
  const tree = fromHtml(html);
  const head = find(tree, (n) => n.tagName === 'head');
  const meta = (/** @type {string} */ name) =>
    find(head, (n) => n.tagName === 'meta' && n.properties?.name === name)?.properties?.content;
  const canonicalLink = find(
    head,
    (n) => n.tagName === 'link' && (n.properties?.rel ?? []).includes('canonical'),
  );
  const pageUrl = canonicalLink?.properties?.href ?? new URL(pathname, SITE_ORIGIN).href;

  const main = find(tree, (n) => n.tagName === 'main');
  if (!main) throw new Error(`${pathname}: no <main>`);
  prune(main, pageUrl);

  // The H1 opens the twin, as on the docs twins; take it out of the body.
  const h1 = find(main, (n) => n.tagName === 'h1');
  const title = (h1 ? textOf(h1) : textOf(find(head, (n) => n.tagName === 'title') ?? {}))
    .replace(/\s+/g, ' ')
    .replace(/ ([.,;:!?])/g, '$1')
    .trim();
  if (h1) {
    h1.tagName = 'div';
    h1.children = [];
  }

  const mdast = /** @type {any} */ (toMdast(main));
  trimLinkText(mdast);
  const body = toMarkdown(mdast, {
    extensions: [gfmToMarkdown()],
    bullet: '-',
    emphasis: '*',
    rule: '-',
    fences: true,
  })
    .replace(/\n{3,}/g, '\n\n')
    .trim();

  const description = String(meta('description') ?? '')
    .replace(/\s+/g, ' ')
    .trim();
  // Plain text from the page: a tag name in it (`<style>`) is text, not HTML.
  // Backslashes first, so an escape the page text already holds stays text.
  const escape = (/** @type {string} */ t) => t.replace(/\\/g, '\\\\').replace(/</g, '\\<');
  const parts = [`# ${escape(title)}`, ''];
  if (description) parts.push(escape(description), '');
  parts.push(`Canonical URL: ${pageUrl}`, '', body);
  return parts.join('\n').replace(/\s+$/, '') + '\n';
}
