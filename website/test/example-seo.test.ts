// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// example-seo.test.ts: the search-facing head of the /examples/ gallery
// (src/lib/example-seo.ts): title and description lengths, the noindex rule,
// the example cards and the llms.txt Examples section.

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { describe, it, expect } from 'vitest';
import { EXAMPLES } from '../src/data/examples';
import { topicForExample } from '../src/data/filters';
import { exampleImpact } from '../src/lib/example-impact';
import {
  DESCRIPTION_MAX,
  MIN_OWN_WORDS,
  TITLE_MAX,
  exampleDescription,
  exampleIndexable,
  exampleTitle,
  galleryDescription,
  galleryTitle,
  indexableExamples,
  noindexReason,
  ownWords,
  rendersDiff,
} from '../src/lib/example-seo';
import { exampleCards, titleCards } from '../src/lib/title-card-list.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');

describe('example titles and descriptions', () => {
  it('every title says "example" and fits a search result', () => {
    for (const ex of EXAMPLES) {
      const t = exampleTitle(ex);
      expect([...t].length, t).toBeLessThanOrEqual(TITLE_MAX);
      expect(t.startsWith(`${ex.title} example`), t).toBe(true);
      // A tail names mod_pagespeed in full, or the title ends at "example".
      expect(t === `${ex.title} example` || /example: mod_pagespeed \S/.test(t), t).toBe(true);
    }
  });

  it('shortens the tail, never the example title', () => {
    expect(exampleTitle({ title: 'Minify CSS' })).toBe(
      'Minify CSS example: mod_pagespeed before and after',
    );
    expect(exampleTitle({ title: 'Rewrite style attributes with url()' })).toBe(
      'Rewrite style attributes with url() example',
    );
  });

  it('every description fits a snippet and promises savings only when the page shows them', () => {
    for (const ex of EXAMPLES) {
      const impact = exampleImpact(ex.slug)!;
      const d = exampleDescription(impact);
      expect(d.length, d).toBeLessThanOrEqual(DESCRIPTION_MAX);
      expect(d.startsWith(ex.blurb), d).toBe(true);
      if (impact.tiles.length === 0) expect(d, ex.slug).not.toMatch(/savings/);
      if (!rendersDiff(impact)) expect(d, ex.slug).not.toMatch(/source diff/);
    }
  });

  it('a beacon page, which renders no diff, does not promise one', () => {
    const impact = exampleImpact('resize_rendered_image_dimensions')!;
    expect(impact.notApplied).toBe('beacon');
    expect(rendersDiff(impact)).toBe(false);
    expect(exampleDescription(impact)).not.toMatch(/source diff/);
    expect(exampleDescription(impact)).toMatch(/ Live before and after\.$/);
  });

  it('the gallery title and description carry the catalog count and fit', () => {
    for (const n of [EXAMPLES.length, 9, 100]) {
      expect([...galleryTitle(n)].length).toBeLessThanOrEqual(TITLE_MAX);
      expect(galleryDescription(n).length).toBeLessThanOrEqual(DESCRIPTION_MAX);
    }
    expect(galleryTitle()).toBe(
      `mod_pagespeed examples: ${EXAMPLES.length} live before-and-after demos`,
    );
    expect(galleryDescription()).toMatch(new RegExp(`^${EXAMPLES.length} `));
    expect(galleryTitle()).not.toMatch(/every/i);
  });
});

describe('which example pages are indexable', () => {
  it('an example whose filter topic page is noindex is noindex too', () => {
    for (const ex of EXAMPLES) {
      const topic = topicForExample(ex.slug, ex.filters);
      if (topic && !topic.topicIndexable) expect(exampleIndexable(ex.slug), ex.slug).toBe(false);
    }
  });

  it('an example with no changed source line is noindex', () => {
    for (const ex of EXAMPLES) {
      const diff = exampleImpact(ex.slug)?.diff ?? [];
      if (!diff.some((l) => l.t === '+' || l.t === '-')) {
        expect(exampleIndexable(ex.slug), ex.slug).toBe(false);
      }
    }
  });

  it('an indexable example has data, its own text and an indexable topic', () => {
    const indexable = indexableExamples();
    expect(indexable.length).toBeGreaterThan(0);
    for (const ex of indexable) {
      const impact = exampleImpact(ex.slug)!;
      expect(impact.indexable, ex.slug).toBe(true);
      expect(ownWords(impact), ex.slug).toBeGreaterThanOrEqual(MIN_OWN_WORDS);
      expect(noindexReason(ex.slug), ex.slug).toBeNull();
    }
  });

  it('the sitemap filter and the page use the same rule', () => {
    const config = readFileSync(path.join(root, 'astro.config.mjs'), 'utf8');
    expect(config).toMatch(/EXAMPLES\.filter\(\(ex\) => exampleIndexable\(ex\.slug\)\)/);
    const page = readFileSync(path.join(root, 'src/pages/examples/[slug].astro'), 'utf8');
    expect(page).toMatch(/noindex=\{!indexable\}/);
  });
});

describe('example title cards', () => {
  it('the catalog text parse agrees with the catalog', () => {
    expect(exampleCards()).toEqual(
      EXAMPLES.map((ex) => ({ slug: ex.slug, title: ex.title, category: ex.category })),
    );
  });

  it('every example and the gallery index have a card whose title is the H1', () => {
    const byPath = new Map(titleCards().map((c) => [c.path, c]));
    for (const ex of EXAMPLES) {
      const c = byPath.get(`/examples/${ex.slug}/`);
      expect(c?.name, ex.slug).toBe(`examples/${ex.slug}`);
      expect(c?.title, ex.slug).toBe(ex.title);
    }
    expect(byPath.get('/examples/')?.name).toBe('pages/examples');
    expect(byPath.get('/examples/')?.title).toBe('Examples');
  });
});

describe('llms.txt Examples section', () => {
  it('lists exactly the indexable examples, in catalog order', () => {
    const llms = readFileSync(path.join(root, 'public/llms.txt'), 'utf8');
    const section = llms.split('\n## Examples\n')[1]?.split('\n## ')[0] ?? '';
    const listed = [
      ...section.matchAll(/\]\(https:\/\/modpagespeed\.com\/examples\/([^/]+)\/\)/g),
    ].map((m) => m[1]);
    expect(listed).toEqual(indexableExamples().map((ex) => ex.slug));
    expect(llms).not.toMatch(/Every optimization the module performs/);
  });
});
