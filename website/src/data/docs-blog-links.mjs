// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// "Background reading" at the end of a docs page: blog posts that explain why
// a setting exists, show measurements or work through a case the reference
// page does not. Keyed by docs id (the file name under src/content/docs/);
// rendered by src/components/docs/DocsBackgroundReading.astro on the page and
// by src/lib/docs-markdown.mjs in the Markdown twin and llms-full.txt. The title and
// the date come from the post itself; `why` is one line saying what the post
// adds for a reader of this page. Mark a post about an experimental feature
// with `experimental: true` so the block labels it.
//
// Keep it short: at most MAX_DOCS_BLOG_LINKS posts per page. A post that is
// already linked from the page text does not repeat here.
// test/docs-blog-links.test.ts checks that every post exists, is published
// and indexable, and that no page goes over the limit.

/**
 * @typedef {object} DocsBlogLink
 * @property {string} post Blog post id: the file name under src/content/blog/, without `.md`.
 * @property {string} why One line: what the post adds for a reader of this docs page.
 * @property {boolean} [experimental] The post covers an experimental feature.
 */

export const MAX_DOCS_BLOG_LINKS = 3;

/** @type {Record<string, DocsBlogLink[]>} */
export const DOCS_BLOG_LINKS = {
  'api-reference': [
    {
      post: 'fire-and-forget-worker-ipc',
      why: 'Why the module never waits for a reply from the worker, so a cache miss stays cheap.',
    },
    {
      post: 'cache-key-derivation-and-alternate-fallback',
      why: 'How host and URL become one cache key, and how the best stored variant is scored and picked.',
    },
  ],
  'css-filters': [
    {
      post: 'scoped-css-shadow-dom-at-scope',
      why: 'Which CSS filters move scoped styles, shadow DOM templates and @scope rules, and the workaround for older versions.',
    },
  ],
  'filter-selection': [
    {
      post: 'is-mod-pagespeed-safe',
      why: 'How each rewrite is checked before it is served, and what happens when a check fails.',
    },
  ],
  'html-filters': [
    {
      post: 'server-injected-resource-hints-speculation-rules',
      why: 'How the optimizer worker builds speculation rules and preconnect hints from real traffic, beyond the fixed rule of insert_speculation_rules.',
    },
  ],
  'image-filters': [
    {
      post: 'avif-vs-webp-2026',
      why: 'AVIF against WebP on size and encode time, and how to serve both per request.',
    },
    {
      post: 'preserve-content-credentials-c2pa',
      why: 'Why C2PA content credentials survive metadata stripping, and when a signed image is served unoptimized.',
    },
  ],
  'install-envoy': [
    {
      post: 'envoy-filter-pgo-thinlto',
      why: 'What a PGO and ThinLTO build could change for this filter; no filter numbers yet.',
      experimental: true,
    },
  ],
  'installation-module': [
    {
      post: 'nginx-image-optimization-module',
      why: 'What the native nginx module does with images: WebP by default, AVIF as one opt-in switch.',
    },
  ],
  'migrate-from-ngx-pagespeed': [
    {
      post: 'ngx-pagespeed-wont-build-modern-nginx',
      why: 'Why a compiled-in ngx_pagespeed fails to build on nginx 1.23 and later, error by error.',
    },
  ],
  security: [
    {
      post: 'is-mod-pagespeed-safe',
      why: 'How rewrites are checked, how the worker is isolated, and what to do about updates.',
    },
  ],
  'web-bot-auth': [
    {
      post: 'which-ai-crawlers-sign-their-requests',
      why: 'Measured 19 October 2026: which AI crawler operators publish a key directory you can configure.',
      experimental: true,
    },
  ],
  'worker-configuration': [
    {
      post: 'proactive-variant-generation-cache-warmup',
      why: 'When warming hot URLs pays off, and what building the full variant matrix costs.',
    },
    {
      post: 'ssimulacra2-image-quality-verification',
      why: 'What SSIMULACRA2 scores mean, which encodes are scored, and what happens below the band.',
    },
    {
      post: 'cache-key-url-normalization-tracking-params',
      why: 'The normalization steps in order, the parameter groups, and why stripping parameters is opt-in.',
    },
  ],
};

/**
 * The background-reading posts for a docs page, or none.
 * @param {string} docId
 * @returns {DocsBlogLink[]}
 */
export function docsBlogLinksFor(docId) {
  return DOCS_BLOG_LINKS[docId] ?? [];
}
