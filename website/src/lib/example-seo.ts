// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The search-facing head of the /examples/ gallery: page titles, meta
// descriptions, and which example pages search engines may index. One answer
// for every surface that needs it: the example page (src/pages/examples/
// [slug].astro), the gallery index (src/pages/examples/index.astro), the
// sitemap (astro.config.mjs) and llms.txt (scripts/generate-llms.mjs, which
// loads this module through Vite), so a page, its sitemap entry and its
// llms.txt line cannot disagree.

import { EXAMPLES, type Example } from '../data/examples';
import { topicForExample } from '../data/filters';
import {
  exampleImpact,
  growthClause,
  measuredSentences,
  type ExampleImpact,
} from './example-impact';

/** Most characters of a title a search result shows. */
export const TITLE_MAX = 60;
/** Most characters of a meta description a search result shows. */
export const DESCRIPTION_MAX = 155;

/**
 * Fewer words than this of the page's own text and the example page is
 * noindex. Own text is what this page says that no other page does: the
 * catalog's blurb, note and "what to look at" line (`look`, which the page
 * renders), plus the sentence that
 * states this demo's measured result. The shared captions, the install call
 * to action and the diff legend repeat on every example page and do not
 * count.
 */
export const MIN_OWN_WORDS = 20;

/**
 * The example page's title: "<Title> example: mod_pagespeed before and
 * after", shortened from the end to fit TITLE_MAX. "Example" is in every
 * variant: the gallery answers "<technique> example" searches, while the
 * filter topic page (/docs/filters/<name>/) answers the filter name itself.
 */
export function exampleTitle(ex: Pick<Example, 'title'>): string {
  const tails = [
    ' example: mod_pagespeed before and after',
    ' example: mod_pagespeed live demo',
    ' example',
  ];
  const fit = tails.find((tail) => [...`${ex.title}${tail}`].length <= TITLE_MAX);
  return `${ex.title}${fit ?? ''}`;
}

/**
 * The page renders a source diff with at least one changed line: the
 * condition of the "What changed in the source" section in [slug].astro.
 */
export function rendersDiff(impact: ExampleImpact): boolean {
  const { diff, substantive } = impact;
  return (
    !!diff &&
    diff.length > 0 &&
    substantive &&
    diff.some((line) => line.t === '+' || line.t === '-')
  );
}

/**
 * The example page's meta description: the blurb, then the longest tail that
 * fits DESCRIPTION_MAX. "Source diff" is promised only when the page renders
 * one, and "measured savings" only when it shows a byte or request reduction.
 */
export function exampleDescription(impact: ExampleImpact): string {
  const { ex } = impact;
  const diff = rendersDiff(impact);
  const saved = diff && impact.tiles.length > 0;
  const tails = [
    saved
      ? ' Live before and after, with the source diff and measured savings.'
      : diff
        ? ' Live before and after, with the source diff.'
        : ' Live before and after.',
    ' Live before and after.',
    '',
  ];
  const fit = tails.find((tail) => ex.blurb.length + tail.length <= DESCRIPTION_MAX);
  return `${ex.blurb}${fit ?? ''}`;
}

function words(text: string | undefined): number {
  return (text ?? '').split(/\s+/).filter(Boolean).length;
}

/** Words of the page's own text (see MIN_OWN_WORDS). */
export function ownWords(impact: ExampleImpact): number {
  const ex = impact.ex as Example & { look?: string };
  const result = [...measuredSentences(impact), growthClause(impact) ?? ''].join(' ');
  return words(ex.blurb) + words(ex.note) + words(ex.look) + words(result);
}

/** Why an example page is noindex, or null when search engines may index it. */
export type NoindexReason = 'no-data' | 'not-applied' | 'empty-diff' | 'topic-noindex' | 'thin';

/**
 * Why `slug` is noindex, or null when it is indexable. In order:
 *  - 'no-data': the generator has no capture of this example.
 *  - 'not-applied': no settled capture of the filter acting (example-impact.ts
 *    `indexable`: beacon-gated, header-only, or the filter did not act).
 *  - 'empty-diff': the capture holds no changed source line, so the page has
 *    nothing of its own to show.
 *  - 'topic-noindex': the filter's topic page is noindex because its guide is
 *    thin; the demo page, which says less, follows it. Enriching the guide
 *    lifts both on the next build. A demo with no topic page (a directive
 *    such as MapProxyDomain) skips this check.
 *  - 'thin': fewer than MIN_OWN_WORDS words of its own text.
 */
export function noindexReason(slug: string): NoindexReason | null {
  const impact = exampleImpact(slug);
  if (!impact?.present) return 'no-data';
  if (!impact.indexable) return 'not-applied';
  if (!rendersDiff(impact)) return 'empty-diff';
  const topic = topicForExample(impact.ex.slug, impact.ex.filters);
  if (topic && !topic.topicIndexable) return 'topic-noindex';
  if (ownWords(impact) < MIN_OWN_WORDS) return 'thin';
  return null;
}

/** Search engines may index /examples/<slug>/. */
export function exampleIndexable(slug: string): boolean {
  return noindexReason(slug) === null;
}

/** The indexable examples, in catalog order. */
export function indexableExamples(): Example[] {
  return EXAMPLES.filter((ex) => exampleIndexable(ex.slug));
}

/** The gallery index's title, with the catalog's count. */
export function galleryTitle(count = EXAMPLES.length): string {
  return `mod_pagespeed examples: ${count} live before-and-after demos`;
}

/** The gallery index's meta description, with the catalog's count. */
export function galleryDescription(count = EXAMPLES.length): string {
  return `${count} live mod_pagespeed examples on small demo pages: the original and optimized page side by side, the source diff, and the measured result.`;
}
