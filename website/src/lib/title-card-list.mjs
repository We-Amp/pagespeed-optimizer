// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// title-card-list.mjs: every social title card the site serves besides the
// default card, as { name, path, eyebrow, title }.
//
//   name     the file under public/og-cards/ without ".png" (it may hold a
//            folder: "docs/getting-started", "examples/rewrite_css"; a blog
//            post's card is the flat "<slug>"); pages point at it through
//            ogCardPath(name) in src/data/og-image.ts
//   path     the page that carries the card
//   eyebrow  the mono label above the rule
//   title    the page's H1, which the card repeats
//
// scripts/generate-title-cards.mjs renders the list at build and dev-server
// start (the folder cards are not committed); the tests read it to check that
// every card is a 1200x630 PNG and that every page in it advertises its own
// card. Docs, filter, example, how-it-works and blog cards follow their
// sources, so a new page gets a card on the next build (the blog cards are
// committed with their post; a post with `coverImage` brings its own image
// and has no card here). The hand-listed page
// cards (PAGE_CARDS) repeat the page's H1: edit both together.
//
// The pages read it too, at build time (src/data/og-image.ts): the card URL
// carries ?v=<cardVersion>, a hash of what the card shows, so a retitled card
// gets a new URL, and the card title is the image's alt text.

import { createHash } from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { parse as parseYaml } from 'yaml';
import { loadFilterTopics, GROUP_TITLES, websiteRoot } from './filter-topics.mjs';
import { PRODUCT_DISPLAY_NAME } from '../data/product-facts.mjs';
import { exampleCatalogRecords } from './page-lastmod.mjs';

/**
 * The default card (og-default.png): the product name over the home page's
 * title tagline.
 */
export const DEFAULT_CARD = {
  eyebrow: PRODUCT_DISPLAY_NAME,
  title: 'PageSpeed module for nginx and Apache',
};

/** Part of every card's version: change it with the card's design, so the
 * redrawn cards get new URLs. */
const CARD_DESIGN = 'yellow-1';

/**
 * A short hash of what a card shows (eyebrow and title), for the ?v= query of
 * its URL: it changes exactly when the rendered card would.
 */
export function cardVersion(/** @type {{ eyebrow: string, title: string }} */ card) {
  return createHash('sha256')
    .update(`${CARD_DESIGN}\n${card.eyebrow}\n${card.title}`)
    .digest('hex')
    .slice(0, 8);
}

/**
 * @typedef {{ name: string, path: string, eyebrow: string, title: string }} TitleCard
 */

/**
 * Static pages with a card of their own. The first five predate the pages/
 * folder and keep their URLs; later ones live in pages/ so that a page card
 * can never take a blog post's file name. The eyebrow is the page's own eyebrow
 * where it has one, otherwise its family; the title is its H1.
 * @type {TitleCard[]}
 */
export const PAGE_CARDS = [
  {
    name: 'platform',
    path: '/platform/',
    eyebrow: 'platform',
    title: 'Two jobs at your origin',
  },
  {
    name: 'platform-consent',
    path: '/platform/consent/',
    eyebrow: 'planned · consent enforcement at the origin',
    title: 'Does your site leak before consent?',
  },
  {
    name: 'platform-edge-seo',
    path: '/platform/edge-seo/',
    eyebrow: 'edge SEO at the origin',
    title: 'Technical SEO fixes at serve time, for sites that are not on a CDN',
  },
  {
    name: 'ai-readability',
    path: '/ai-readability/',
    eyebrow: 'AI readability checker · a free tool',
    title: 'Can AI crawlers read your page?',
  },
  {
    name: 'ai-readability-hosted-builders',
    path: '/ai-readability/hosted-builders/',
    eyebrow: 'AI readability · a guide',
    title: 'AI readability on Wix, Squarespace and Shopify: what you can change',
  },
  {
    name: 'pages/ai-readability-robots-txt',
    path: '/ai-readability/robots-txt/',
    eyebrow: 'AI readability checker · a free tool',
    title: 'robots.txt checker for AI crawlers: which ones may fetch your home page',
  },
  {
    name: 'pages/ai-readability-llms-txt',
    path: '/ai-readability/llms-txt/',
    eyebrow: 'AI readability checker · a free tool',
    title: 'llms.txt checker: find the llms.txt of any site',
  },
  {
    name: 'pages/ai-readability-json-ld',
    path: '/ai-readability/json-ld/',
    eyebrow: 'AI readability checker · a free tool',
    title: 'JSON-LD checker for AI: is your structured data in the HTML?',
  },
  {
    name: 'pages/ai-readability-markdown-negotiation',
    path: '/ai-readability/markdown-negotiation/',
    eyebrow: 'AI readability checker · a free tool',
    title: 'Markdown for AI agents checker: test Accept: text/markdown',
  },
  // Docs and guide hubs.
  { name: 'pages/docs', path: '/docs/', eyebrow: 'docs', title: 'Documentation' },
  {
    name: 'pages/examples',
    path: '/examples/',
    eyebrow: 'examples',
    title: 'Examples',
  },
  {
    name: 'pages/docs-filters',
    path: '/docs/filters/',
    eyebrow: 'docs · filters',
    title: 'PageSpeed filters',
  },
  {
    name: 'pages/how-it-works',
    path: '/how-it-works/',
    eyebrow: 'how it works',
    title: 'How a server-side web optimizer works',
  },
  {
    name: 'pages/core-web-vitals',
    path: '/core-web-vitals/',
    eyebrow: 'core web vitals',
    title: 'Fix Core Web Vitals at the server layer',
  },
  {
    name: 'pages/core-web-vitals-lcp',
    path: '/core-web-vitals/lcp/',
    eyebrow: 'core web vitals · LCP',
    title: 'How to fix Largest Contentful Paint (LCP)',
  },
  {
    name: 'pages/core-web-vitals-cls',
    path: '/core-web-vitals/cls/',
    eyebrow: 'core web vitals · CLS',
    title: 'How to fix Cumulative Layout Shift (CLS)',
  },
  {
    name: 'pages/core-web-vitals-inp',
    path: '/core-web-vitals/inp/',
    eyebrow: 'core web vitals · INP',
    title: 'Interaction to Next Paint (INP): diagnose it, then fix it',
  },
  // Standalone guides.
  {
    name: 'pages/pagespeed-insights',
    path: '/pagespeed-insights/',
    eyebrow: 'Lighthouse audit reference',
    title: 'Fix failing Lighthouse and PageSpeed Insights audits on the server',
  },
  {
    name: 'pages/pagespeed-optimization',
    path: '/pagespeed-optimization/',
    eyebrow: 'guide',
    title: 'PageSpeed optimization: what to fix, and what a server can do for you',
  },
  {
    name: 'pages/self-hosted-image-optimization',
    path: '/self-hosted-image-optimization/',
    eyebrow: 'image delivery',
    title: 'Self-hosted image optimization, without the egress bill',
  },
  {
    name: 'pages/mod-pagespeed-still-maintained',
    path: '/mod-pagespeed-still-maintained/',
    eyebrow: 'maintenance status',
    title: 'Is mod_pagespeed still maintained?',
  },
  {
    name: 'pages/aspnet-core-performance',
    path: '/aspnet-core-performance/',
    eyebrow: 'server-side optimization for .NET',
    title: 'ASP.NET Core performance, optimized at the server layer',
  },
  {
    name: 'pages/ai-agent-traffic',
    path: '/ai-agent-traffic/',
    eyebrow: 'AI agent traffic',
    title: 'What AI crawlers and agents cost your server, and what they need',
  },
  {
    name: 'pages/pagespeed-markers',
    path: '/pagespeed-markers/',
    eyebrow: 'reference',
    title: '.pagespeed. URLs and data-pagespeed-no-defer, explained',
  },
  {
    name: 'pages/psol',
    path: '/psol/',
    eyebrow: 'reference',
    title: 'PageSpeed Optimization Libraries (PSOL)',
  },
  {
    name: 'pages/wordpress-speed',
    path: '/wordpress/speed/',
    eyebrow: 'WordPress guide',
    title: 'How to speed up a slow WordPress site',
  },
  {
    name: 'pages/ai-crawler-cost-anubis-signed-agents',
    path: '/ai-crawler-cost/anubis-signed-agents/',
    eyebrow: 'AI crawler cost · a guide',
    title: 'Let signed AI agents past Anubis',
  },
  {
    name: 'pages/ai-crawler-cost-apache-verified-crawlers',
    path: '/ai-crawler-cost/apache-verified-crawlers/',
    eyebrow: 'AI crawler cost · a guide',
    title:
      'Let real AI crawlers through Apache httpd and refuse the ones that only claim to be them',
  },
  {
    name: 'pages/ai-crawler-cost-rate-limit-impostor-crawlers',
    path: '/ai-crawler-cost/rate-limit-impostor-crawlers/',
    eyebrow: 'AI crawler cost · a guide',
    title: 'Rate-limit traffic that claims to be an AI crawler but is not',
  },
  // Server landing pages.
  ...[
    ['nginx', 'PageSpeed for nginx'],
    ['apache', 'PageSpeed for Apache'],
    ['iis', 'PageSpeed for IIS'],
  ].map(([slug, title]) => ({
    name: `pages/${slug}`,
    path: `/${slug}/`,
    eyebrow: 'server guide',
    title,
  })),
  // Alternatives.
  {
    name: 'pages/alternatives',
    path: '/alternatives/',
    eyebrow: 'alternatives',
    title: 'Alternatives to mod_pagespeed, ngx_pagespeed, and IISpeed',
  },
  ...[
    ['cloudflare-apo', 'mod_pagespeed vs Cloudflare APO'],
    ['cloudinary', 'mod_pagespeed vs Cloudinary'],
    ['google-pagespeed-module', 'What is the Google PageSpeed module?'],
    ['iispeed', 'IISpeed alternative'],
    ['imgix', 'mod_pagespeed vs imgix'],
    ['imgproxy', 'mod_pagespeed vs imgproxy'],
    ['mod-pagespeed', 'mod_pagespeed alternative'],
    ['ngx-pagespeed', 'ngx_pagespeed alternative'],
    ['nitropack', 'mod_pagespeed vs NitroPack'],
    ['shortpixel', 'mod_pagespeed vs ShortPixel'],
    ['thumbor', 'mod_pagespeed vs Thumbor'],
    ['wp-rocket', 'mod_pagespeed vs WP Rocket'],
  ].map(([slug, title]) => ({
    name: `pages/alternatives-${slug}`,
    path: `/alternatives/${slug}/`,
    eyebrow: 'alternatives',
    title,
  })),
];

/** The YAML frontmatter of a Markdown file, or {} when it has none. */
function frontmatter(/** @type {string} */ file) {
  const m = /^---\r?\n([\s\S]*?)\r?\n---/.exec(fs.readFileSync(file, 'utf8'));
  return m ? (parseYaml(m[1]) ?? {}) : {};
}

/** Entries of a content collection folder: { id, data } per .md/.mdx file. */
function collection(/** @type {string} */ dir) {
  const base = path.join(websiteRoot(), dir);
  return fs
    .readdirSync(base)
    .filter((f) => /\.mdx?$/.test(f))
    .sort()
    .map((f) => ({ id: f.replace(/\.mdx?$/, ''), data: frontmatter(path.join(base, f)) }));
}

const MONTHS = [
  'January',
  'February',
  'March',
  'April',
  'May',
  'June',
  'July',
  'August',
  'September',
  'October',
  'November',
  'December',
];

/**
 * "June 2026" for a frontmatter date (`YYYY-MM-DD`, as a string or as the Date
 * a YAML parser may make of it), read from its components so the time zone
 * never moves it to another month; '' when there is none.
 */
export function formatMonthYear(/** @type {unknown} */ date) {
  const iso = date instanceof Date ? date.toISOString() : String(date ?? '');
  const m = /^(\d{4})-(\d{2})-(\d{2})/.exec(iso);
  const month = m ? MONTHS[Number(m[2]) - 1] : undefined;
  return m && month ? `${month} ${m[1]}` : '';
}

/** A quoted string field ('…' or "…") of a catalog record, unescaped. */
function quotedField(/** @type {string} */ record, /** @type {string} */ field) {
  const m = new RegExp(`^ {4}${field}: (['"])((?:(?!\\1)[^\\\\]|\\\\.)*)\\1,$`, 'm').exec(record);
  return m ? m[2].replace(/\\(.)/g, '$1') : undefined;
}

/**
 * Slug, title and category of every gallery example, read from the
 * src/data/examples.ts catalog text (this module runs in plain Node, which
 * does not load the TypeScript catalog; test/example-seo.test.ts checks the
 * two agree).
 * @returns {Array<{ slug: string, title: string, category: string }>}
 */
export function exampleCards() {
  const text = fs.readFileSync(path.join(websiteRoot(), 'src/data/examples.ts'), 'utf8');
  return [...exampleCatalogRecords(text)].map(([slug, record]) => {
    const title = quotedField(record, 'title');
    const category = quotedField(record, 'category');
    if (!title || !category) throw new Error(`examples.ts: ${slug} has no title or category`);
    return { slug, title, category };
  });
}

/**
 * Every card in the list: the page cards, then one per docs page, filter
 * topic, gallery example, how-it-works explainer and blog post (drafts
 * included, so a post's card is ready when it is published).
 * @returns {TitleCard[]}
 */
export function titleCards() {
  /** @type {TitleCard[]} */
  const cards = [...PAGE_CARDS];
  for (const { id, data } of collection('src/content/docs')) {
    // The docs page heading is `h1` when set, otherwise `title`.
    cards.push({
      name: `docs/${id}`,
      path: `/docs/${id}/`,
      eyebrow: data.group ? `docs · ${String(data.group).toLowerCase()}` : 'docs',
      title: data.h1 ?? data.title,
    });
  }
  for (const t of loadFilterTopics()) {
    const group =
      /** @type {Record<string, string>} */ (GROUP_TITLES)[t.section.page] ?? t.section.page;
    cards.push({
      name: `filters/${t.name}`,
      path: `/docs/filters/${t.name}/`,
      eyebrow: `filter · ${group}`,
      title: `${t.human} (${t.name})`,
    });
  }
  for (const { slug, title, category } of exampleCards()) {
    cards.push({
      name: `examples/${slug}`,
      path: `/examples/${slug}/`,
      eyebrow: `example · ${category}`,
      title,
    });
  }
  for (const { id, data } of collection('src/content/how-it-works')) {
    cards.push({
      name: `how-it-works/${id}`,
      path: `/how-it-works/${id}/`,
      eyebrow: 'how it works',
      title: data.title,
    });
  }
  for (const { id, data } of collection('src/content/blog')) {
    if (data.coverImage) continue;
    cards.push({
      name: id,
      path: `/blog/${id}/`,
      eyebrow: ['blog', formatMonthYear(data.date)].filter(Boolean).join(' · '),
      title: data.title || id,
    });
  }
  // A blog card and a flat page card share the og-cards/ folder: the check
  // below also stops one from overwriting the other.
  const seen = new Set();
  for (const c of cards) {
    if (seen.has(c.name)) throw new Error(`title card ${c.name} listed twice`);
    seen.add(c.name);
  }
  return cards;
}
