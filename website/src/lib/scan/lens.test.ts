// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { describe, it, expect } from 'vitest';
import { lensModel, isTool, TOOLS, LIMITS } from './lens';

const rules = {
  parsed: true,
  reason: null,
  truncated: false,
  training: { allowed: ['ClaudeBot'], blocked: ['GPTBot', 'CCBot'] },
  answer: { allowed: ['OAI-SearchBot', 'PerplexityBot'], blocked: [] },
  wildcardBlocksAll: false,
  sitemaps: ['https://example.com/sitemap.xml'],
};

describe('tool lens', () => {
  it('knows the four tools', () => {
    expect(TOOLS).toEqual(['robots-txt', 'llms-txt', 'json-ld', 'markdown-negotiation']);
    expect(isTool('json-ld')).toBe(true);
    expect(isTool('checker')).toBe(false);
  });

  it('every tool states what it does not measure', () => {
    for (const tool of TOOLS) expect(lensModel(tool, {}).limits).toBe(LIMITS[tool]);
  });

  it('robots-txt: counts and lists the crawlers from the parsed rules', () => {
    const m = lensModel('robots-txt', {
      access: { robotsFound: true, crawlerRules: rules },
      agentSignals: {
        contentSignals: { robotsFetched: true, present: true, signals: { 'ai-train': 'no' } },
      },
    });
    expect(m.rows.map((r) => [r.label, r.value])).toEqual([
      ['AI training crawlers blocked', '2 of 3'],
      ['Search and user-triggered crawlers blocked', '0 of 2'],
      ['Rule for every other crawler (*)', 'does not block it'],
      ['Sitemap lines', '1'],
      ['Content-Signal', 'ai-train=no'],
    ]);
    expect(m.crawlers.map((c) => `${c.group}:${c.name}:${c.blocked}`)).toEqual([
      'training:CCBot:true',
      'training:ClaudeBot:false',
      'training:GPTBot:true',
      'answer:OAI-SearchBot:false',
      'answer:PerplexityBot:false',
    ]);
    // The summary is crawlerRulesLine's sentence (airead.ts), not worded here.
    expect(m.summary).toBe(
      'For the home page (/), robots.txt blocks 2 of the 3 AI training crawlers we check (GPTBot, CCBot) and 0 of the 2 search and user-triggered crawlers.',
    );
  });

  it('robots-txt: an older result without the reading falls back to the verdict', () => {
    const m = lensModel('robots-txt', {
      access: { robotsFound: true },
      categories: { 'Crawler access': { score: 18, max: 20, verdict: 'AI crawlers are allowed.' } },
    });
    expect(m.summary).toBe('AI crawlers are allowed.');
    expect(m.rows).toEqual([{ label: 'robots.txt', value: 'found', state: 'info' }]);
    expect(m.crawlers).toEqual([]);
  });

  it('llms-txt: a success status is neutral, not a pass', () => {
    const found = lensModel('llms-txt', { access: { llmsTxt: true } });
    expect(found.rows[0]).toEqual({
      label: '/llms.txt',
      value: 'answered with a success status; content not checked',
      state: 'info',
    });
    expect(found.summary).toContain('What the file says is not checked');
    const none = lensModel('llms-txt', { access: { llmsTxt: false } });
    expect(none.summary).toContain('has no /llms.txt');
    expect(none.rows[0].value).toContain('an empty answer counts as none');
    expect(lensModel('llms-txt', {}).rows[0].value).toBe('not checked');
  });

  const signals = {
    hasJsonLd: true,
    jsonLdTypes: ['Organization', 'Product'],
    hasOG: true,
    canonical: true,
    metaDescription: false,
    author: false,
    published: true,
    modified: false,
  };
  const sd = (jsonLd: object, defects: string[] = []) => ({
    status: 'ok',
    staticCompared: true,
    defects,
    jsonLd,
  });

  it('json-ld: in the HTML, before any script runs', () => {
    const m = lensModel('json-ld', {
      signals,
      seoDefects: sd({
        static: { blocks: 1, invalid: 0, types: ['Organization', 'Product'] },
        rendered: { blocks: 1, invalid: 0, types: ['Organization', 'Product'] },
        renderOnlyTypes: [],
      }),
      categories: { 'Structured data': { score: 18, max: 20 } },
    });
    expect(m.summary).toBe('The HTML carries JSON-LD with 2 types before any script runs.');
    expect(m.rows[0]).toEqual({
      label: 'JSON-LD in the HTML (no JavaScript)',
      value: 'Organization, Product',
      state: 'good',
    });
    expect(m.rows[1]).toEqual({
      label: 'JSON-LD only after JavaScript',
      value: 'none',
      state: 'good',
    });
    expect(m.rows[2]).toEqual({
      label: 'JSON-LD blocks that do not parse',
      value: '0',
      state: 'good',
    });
    expect(m.rows.find((r) => r.label === 'Meta description')?.value).toBe('none');
    expect(m.rows.at(-1)).toEqual({
      label: 'Structured data (grade)',
      value: '18/20',
      state: 'info',
    });
  });

  it('json-ld: only after JavaScript, and blocks that do not parse', () => {
    const m = lensModel('json-ld', {
      signals,
      seoDefects: sd(
        {
          static: { blocks: 0, invalid: 0, types: [] },
          rendered: { blocks: 3, invalid: 1, types: ['Organization', 'Product'] },
          renderOnlyTypes: ['Organization', 'Product'],
        },
        ['jsonld-js-only', 'jsonld-invalid'],
      ),
    });
    expect(m.summary).toBe(
      'The JSON-LD appears only after JavaScript runs: a crawler that does not run scripts sees none. 1 block does not parse.',
    );
    expect(m.rows[0]).toMatchObject({ value: 'none', state: 'attention' });
    expect(m.rows[1]).toEqual({
      label: 'JSON-LD only after JavaScript',
      value: 'Organization, Product',
      state: 'attention',
    });
    expect(m.rows[2]).toMatchObject({ value: '1', state: 'attention' });
  });

  it('json-ld: some types in the HTML, more after JavaScript', () => {
    const m = lensModel('json-ld', {
      signals,
      seoDefects: sd(
        {
          static: { blocks: 1, invalid: 0, types: ['Organization'] },
          rendered: { blocks: 2, invalid: 0, types: ['Organization', 'Product'] },
          renderOnlyTypes: ['Product'],
        },
        ['jsonld-js-only'],
      ),
    });
    expect(m.summary).toBe(
      'The HTML carries JSON-LD, but 1 type appears only after JavaScript runs.',
    );
  });

  it('json-ld: no comparison with the served HTML says so', () => {
    const m = lensModel('json-ld', {
      signals,
      seoDefects: { status: 'ok', staticCompared: false, defects: [], jsonLd: {} },
    });
    expect(m.summary).toContain('could not compare the page with the HTML as served');
    expect(m.rows[0]).toMatchObject({
      label: 'JSON-LD after JavaScript',
      value: 'Organization, Product',
      state: 'info',
    });
    expect(m.rows[1]).toMatchObject({ value: 'not compared', state: 'unknown' });
  });

  it('markdown-negotiation: negotiated without Vary: Accept is called out', () => {
    const m = lensModel('markdown-negotiation', {
      agentSignals: {
        status: 'ok',
        markdown: {
          probed: true,
          httpStatus: 200,
          contentType: 'text/markdown',
          negotiated: true,
          varyAccept: false,
          xMarkdownTokens: 812,
        },
        link: { present: false, rels: [], markdownAlternate: false },
      },
    });
    expect(m.summary).toContain('does not carry Vary: Accept');
    expect(m.rows.find((r) => r.label === 'Vary: Accept')?.state).toBe('attention');
    expect(m.rows.find((r) => r.label === 'x-markdown-tokens')?.value).toBe('812');
  });

  it('markdown-negotiation: a probe that did not run claims nothing', () => {
    const m = lensModel('markdown-negotiation', { agentSignals: { status: 'error' } });
    expect(m.summary).toContain('did not complete');
    expect(m.rows[0].state).toBe('unknown');
  });
});
