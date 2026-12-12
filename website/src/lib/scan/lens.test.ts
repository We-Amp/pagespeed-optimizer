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
      ['Training crawlers blocked', '2 of 3'],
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
    expect(m.summary).toContain('robots.txt blocks 2 of 3 AI crawlers');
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

  it('llms-txt: present, absent and not checked', () => {
    expect(lensModel('llms-txt', { access: { llmsTxt: true } }).rows[0].value).toBe('answers');
    expect(lensModel('llms-txt', { access: { llmsTxt: false } }).summary).toContain(
      'has no /llms.txt',
    );
    expect(lensModel('llms-txt', {}).rows[0].value).toBe('not checked');
  });

  it('json-ld: lists the types and each metadata signal', () => {
    const m = lensModel('json-ld', {
      signals: {
        hasJsonLd: true,
        jsonLdTypes: ['Organization', 'Product'],
        hasOG: true,
        canonical: true,
        metaDescription: false,
        author: false,
        published: true,
        modified: false,
      },
      categories: { 'Structured data': { score: 18, max: 20 } },
    });
    expect(m.summary).toBe('The page carries JSON-LD with 2 types.');
    expect(m.rows[0]).toEqual({ label: 'JSON-LD', value: 'Organization, Product', state: 'good' });
    expect(m.rows.find((r) => r.label === 'Meta description')?.value).toBe('none');
    expect(m.rows.at(-1)).toEqual({
      label: 'Structured data (grade)',
      value: '18/20',
      state: 'info',
    });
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
