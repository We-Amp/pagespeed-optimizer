// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The AI readability panel's formatter: grade, score, word and category rows
// for the fixture reports, and the lines it adds below them.

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, expect, it } from 'vitest';
import {
  MAX_RULES,
  MAX_RULE_TEXT,
  accessibilityFindings,
  crawlerRulesLine,
  crawlersBlocked,
  formatAiread,
  NOT_MEASURED_TEXT,
  UNGRADED_LINE,
  isRenderUnreliable,
  isUngraded,
  renderReason,
  ungradedWarnings,
  verdictLine,
} from './airead';

const fixture = (name: string) =>
  JSON.parse(
    readFileSync(
      fileURLToPath(new URL(`../../../tests/fixtures/scan/report-${name}.json`, import.meta.url)),
      'utf8',
    ),
  ).report;

// The grade, score, word and five category rows the panel shows for the two
// fixture reports.
const GRADING = {
  full: {
    grade: 'C',
    score: 64,
    word: 'Mostly hidden',
    verdict: 'A crawler that skips JavaScript gets about 38% of this page’s text.',
    scoreLine: 'Score 64 of 100 · grade C. The score also counts metadata and page size.',
    categories: [
      {
        name: 'Content fidelity',
        label: 'Text in the raw HTML',
        state: 'fail',
        score: 12,
        max: 30,
        pct: 40,
        flag: 'mostly missing without JavaScript',
        verdict:
          'The raw HTML holds about 38% as much text as the rendered page. A crawler that skips JavaScript misses most of it.',
        note: '',
        fromRules: false,
      },
      {
        name: 'Token efficiency',
        label: 'Markup around the text',
        state: 'attention',
        score: 8,
        max: 20,
        pct: 40,
        flag: '',
        verdict:
          'About 98 tokens of HTML per token of text (52,300 HTML tokens in all). Crawlers strip markup, so this costs fetch size, not answers; very large pages can be cut off.',
        note: '',
        fromRules: false,
      },
      {
        name: 'Structured data',
        label: 'Metadata for machines',
        state: 'pass',
        score: 20,
        max: 20,
        pct: 100,
        flag: '',
        verdict:
          'Found JSON-LD (Organization, WebSite, Product), Open Graph tags, a canonical link and a meta description. Read after JavaScript ran; not validated.',
        note: '',
        fromRules: false,
      },
      {
        name: 'Crawler access',
        label: 'Crawler access',
        state: 'pass',
        score: 18,
        max: 20,
        pct: 90,
        flag: '',
        verdict: 'robots.txt blocks none of the AI crawlers we check from the home page.',
        note: '',
        fromRules: false,
      },
      {
        name: 'Citation readiness',
        label: 'Source details',
        state: 'pass',
        score: 6,
        max: 10,
        pct: 60,
        flag: '',
        verdict: 'Has a title, a canonical link and a date.',
        note: '',
        fromRules: false,
      },
    ],
  },
  clean: {
    grade: 'A',
    score: 100,
    word: 'Readable',
    verdict: 'The text of this page is in the raw HTML.',
    scoreLine: 'Score 100 of 100 · grade A. The score also counts metadata and page size.',
    categories: [
      {
        name: 'Content fidelity',
        label: 'Text in the raw HTML',
        state: 'pass',
        score: 30,
        max: 30,
        pct: 100,
        flag: '',
        verdict:
          'All of this page’s text is in the HTML the server sends. A crawler does not need to run JavaScript to read it.',
        note: '',
        fromRules: false,
      },
      {
        name: 'Token efficiency',
        label: 'Markup around the text',
        state: 'pass',
        score: 20,
        max: 20,
        pct: 100,
        flag: '',
        verdict: 'About 14 tokens of HTML per token of text. Little for a fetcher to strip.',
        note: '',
        fromRules: false,
      },
      {
        name: 'Structured data',
        label: 'Metadata for machines',
        state: 'pass',
        score: 20,
        max: 20,
        pct: 100,
        flag: '',
        verdict:
          'Found JSON-LD (Organization, WebSite, Article), Open Graph tags, a canonical link and a meta description. Read after JavaScript ran; not validated.',
        note: '',
        fromRules: false,
      },
      {
        name: 'Crawler access',
        label: 'Crawler access',
        state: 'pass',
        score: 20,
        max: 20,
        pct: 100,
        flag: '',
        verdict: 'robots.txt blocks none of the AI crawlers we check from the home page.',
        note: '',
        fromRules: false,
      },
      {
        name: 'Citation readiness',
        label: 'Source details',
        state: 'pass',
        score: 10,
        max: 10,
        pct: 100,
        flag: '',
        verdict: 'Has a title, a canonical link, an author and a date.',
        note: '',
        fromRules: false,
      },
    ],
  },
} as const;

describe.each(['full', 'clean'] as const)('grading (%s report)', (name) => {
  const m = formatAiread(fixture(name));
  const want = GRADING[name];

  it('grade, score, word and verdict line', () => {
    expect({
      grade: m.grade,
      score: m.score,
      word: m.word,
      verdict: m.verdict,
      scoreLine: m.scoreLine,
    }).toEqual({
      grade: want.grade,
      score: want.score,
      word: want.word,
      verdict: want.verdict,
      scoreLine: want.scoreLine,
    });
  });

  it('the five category rows', () => {
    expect(m.categories).toEqual(want.categories);
  });
});

describe('formatAiread extras', () => {
  it('flags the content gap on the full report only', () => {
    expect(formatAiread(fixture('full')).categories.map((c) => c.flag)).toContain(
      'mostly missing without JavaScript',
    );
    expect(formatAiread(fixture('clean')).categories.every((c) => c.flag === '')).toBe(true);
  });
  it('fires the gate sentences on the full report only', () => {
    expect(formatAiread(fixture('full')).alsoFound.map((f) => f.wedge)).toEqual([
      'tollbooth',
      'agentpass',
      'compliancefix',
      'markdown-origin',
    ]);
    expect(formatAiread(fixture('clean')).alsoFound.map((f) => f.wedge)).toEqual([
      'markdown-origin',
    ]);
  });
  it('words the Markdown row by outcome and tolerates a missing or failed lens', () => {
    const full = formatAiread(fixture('full')).alsoFound.at(-1)!;
    expect(full.text).toBe(
      'This page did not return Markdown when asked for it (Accept: text/markdown). The mod_pagespeed optimizer worker can serve a rendered Markdown variant at the same URL, on your own server. It is experimental and off by default. The module alone never renders Markdown; with AgentOptimize on it only adds Vary: Accept.',
    );
    expect(full.link).toEqual({ label: 'How it works', href: '/docs/agent-optimize/' });
    const clean = formatAiread(fixture('clean')).alsoFound[0];
    expect(clean.text).toBe('This page returns Markdown on request.');
    expect(clean.link).toBeUndefined();
    const absent = fixture('clean');
    delete absent.agentSignals;
    expect(formatAiread(absent).alsoFound).toEqual([]);
    const failed = fixture('full');
    failed.agentSignals.status = 'error';
    expect(formatAiread(failed).alsoFound.map((f) => f.wedge)).not.toContain('markdown-origin');
    const unknown = fixture('full');
    unknown.agentSignals.markdown.negotiated = null;
    expect(formatAiread(unknown).alsoFound.map((f) => f.wedge)).not.toContain('markdown-origin');
  });
  const NO_CHECK =
    '. The scan saw no sign that your server checks agent signatures or license tokens.';
  const first = (r: Parameters<typeof formatAiread>[0]) => formatAiread(r).alsoFound[0].text;

  it('names no count of allowed crawlers when the result has no robots.txt reading', () => {
    const full = fixture('full');
    expect(first(full)).toBe(
      'About 38% of this page’s content is in the raw HTML, and AI crawlers are allowed to read it' +
        NO_CHECK,
    );
    full.access.crawlerRules = { parsed: false, reason: 'missing' };
    expect(first(full)).toContain('and AI crawlers are allowed to read it');
    expect(first({ ...fixture('hosted'), access: {} })).toBe(
      'About 38% of this page’s content is in the raw HTML, and AI crawlers are allowed to read it.',
    );
  });

  it('takes the crawler clause from the robots.txt reading when there is one', () => {
    // Unknown platform, some crawlers blocked: no claim that crawlers may fetch it.
    expect(first(fixture('unknown'))).toBe(
      'About 38% of this page’s content is in the raw HTML' + NO_CHECK,
    );
    const open = fixture('unknown');
    open.access.crawlerRules = fixture('hosted').access.crawlerRules;
    expect(first(open)).toBe(
      'About 38% of this page’s content is in the raw HTML, and robots.txt lets the AI crawlers this scan checks fetch it' +
        NO_CHECK,
    );
    // Hosted: the same two, without the part about the origin.
    const hosted = fixture('hosted');
    expect(first(hosted)).toBe(
      'About 38% of this page’s content is in the raw HTML, and robots.txt lets the AI crawlers this scan checks fetch it.',
    );
    hosted.access.crawlerRules.wildcardBlocksAll = true;
    expect(first(hosted)).toBe('About 38% of this page’s content is in the raw HTML.');
    hosted.access.crawlerRules = fixture('unknown').access.crawlerRules;
    expect(first(hosted)).toBe('About 38% of this page’s content is in the raw HTML.');
  });

  it('says "all" at 100 percent', () => {
    const hosted = fixture('hosted');
    hosted.agentVerifiability.detail.exposurePct = 100;
    expect(first(hosted)).toBe(
      'All of this page’s content is in the raw HTML, and robots.txt lets the AI crawlers this scan checks fetch it.',
    );
    const unknown = fixture('unknown');
    unknown.agentVerifiability.detail.exposurePct = 100;
    expect(first(unknown)).toBe('All of this page’s content is in the raw HTML' + NO_CHECK);
  });

  it('keeps the findings and drops the server sentences on a hosted platform', () => {
    const found = formatAiread(fixture('hosted')).alsoFound;
    expect(found.map((f) => f.wedge)).toEqual([
      'tollbooth',
      'agentpass',
      'compliancefix',
      'markdown-origin',
    ]);
    expect(found[2].text).toMatch(
      /^Automated checks flagged \d+ accessibility issues? on this page\. We don’t issue compliance certificates\.$/,
    );
    expect(found[3]).toEqual({
      wedge: 'markdown-origin',
      text: 'This page did not return Markdown when asked for it (Accept: text/markdown).',
    });
    for (const f of found) {
      expect(f.text).not.toMatch(/your own server|self-hosted|mod_pagespeed|agent signatures/);
      expect(f.link).toBeUndefined();
    }
    // The same report without the platform reading words them as for an unknown platform.
    const plain = fixture('hosted');
    delete plain.platform;
    expect(formatAiread(plain).alsoFound.map((f) => f.text)).toEqual(
      formatAiread({ ...fixture('hosted'), platform: fixture('unknown').platform }).alsoFound.map(
        (f) => f.text,
      ),
    );
    expect(formatAiread(plain).alsoFound[0].text).toContain('your server checks agent signatures');
  });
  it('builds the token line from the report', () => {
    expect(formatAiread(fixture('full')).tokenLine).toBe(
      'Readable text in raw HTML: ~190 tokens · after JavaScript: ~540 tokens',
    );
  });
});

describe('crawlerRulesLine', () => {
  const rules = (patch: Record<string, unknown> = {}) => ({
    access: {
      crawlerRules: {
        parsed: true,
        reason: null,
        truncated: false,
        training: { allowed: ['GPTBot', 'ClaudeBot', 'CCBot'], blocked: [] },
        answer: { allowed: ['OAI-SearchBot', 'PerplexityBot'], blocked: [] },
        wildcardBlocksAll: false,
        sitemaps: [],
        ...patch,
      },
    },
  });

  it('says nothing when the result has no reading', () => {
    expect(crawlerRulesLine({})).toBe('');
    expect(crawlerRulesLine({ access: {} })).toBe('');
    expect(crawlerRulesLine({ access: { crawlerRules: null } })).toBe('');
    expect(crawlerRulesLine(fixture('full'))).toBe('');
    expect(formatAiread(fixture('full')).categories.every((c) => c.note === '')).toBe(true);
    expect(crawlersBlocked(fixture('full'))).toBeNull();
  });

  it('says why there are no rules, without claiming that crawlers may fetch the site', () => {
    expect(crawlerRulesLine(rules({ parsed: false, reason: 'missing' }))).toBe(
      'The scan could not read a robots.txt file for this site.',
    );
    expect(crawlerRulesLine(rules({ parsed: false, reason: 'empty' }))).toBe(
      'robots.txt holds no rules, so it blocks no crawler.',
    );
    expect(crawlerRulesLine(rules({ parsed: false, reason: 'not-robots' }))).toBe(
      'The address /robots.txt does not return a robots.txt file.',
    );
    expect(crawlerRulesLine(rules({ parsed: false, reason: 'other' }))).toBe('');
    expect(crawlersBlocked(rules({ parsed: false, reason: 'missing' }))).toBeNull();
  });

  it('reports a wildcard block, with the crawlers that have a rule of their own', () => {
    expect(
      crawlerRulesLine(
        rules({
          wildcardBlocksAll: true,
          training: { allowed: [], blocked: ['GPTBot', 'ClaudeBot', 'CCBot'] },
          answer: { allowed: [], blocked: ['OAI-SearchBot', 'PerplexityBot'] },
        }),
      ),
    ).toBe('For the home page (/), robots.txt blocks every crawler that has no rule of its own.');
    expect(
      crawlerRulesLine(
        rules({
          wildcardBlocksAll: true,
          training: { allowed: ['GPTBot'], blocked: ['ClaudeBot', 'CCBot'] },
          answer: { allowed: ['OAI-SearchBot'], blocked: ['PerplexityBot'] },
        }),
      ),
    ).toBe(
      'For the home page (/), robots.txt blocks every crawler that has no rule of its own; 2 AI crawlers we check have their own rule that lets them in.',
    );
    expect(
      crawlerRulesLine(
        rules({
          wildcardBlocksAll: true,
          training: { allowed: ['GPTBot'], blocked: [] },
          answer: { allowed: [], blocked: [] },
        }),
      ),
    ).toBe(
      'For the home page (/), robots.txt blocks every crawler that has no rule of its own; 1 AI crawler we check has its own rule that lets it in.',
    );
    expect(crawlersBlocked(rules({ wildcardBlocksAll: true }))).toBe(true);
  });

  it('says the reading is about the home page when none is blocked', () => {
    expect(crawlerRulesLine(rules())).toBe(
      'robots.txt lets all 5 AI crawlers we check fetch the home page (/). Rules for other paths are not read.',
    );
    expect(crawlerRulesLine(fixture('hosted'))).toBe(
      'robots.txt lets all 21 AI crawlers we check fetch the home page (/). Rules for other paths are not read.',
    );
    expect(crawlersBlocked(fixture('hosted'))).toBe(false);
  });

  it('counts and names the blocked crawlers', () => {
    expect(crawlerRulesLine(fixture('unknown'))).toBe(
      'For the home page (/), robots.txt blocks 2 of the 8 AI training crawlers we check (GPTBot, ClaudeBot) and 1 of the 13 search and user-triggered crawlers (OAI-SearchBot).',
    );
    expect(crawlersBlocked(fixture('unknown'))).toBe(true);
  });

  it('names at most six crawlers per group, then counts the rest', () => {
    const line = crawlerRulesLine(
      rules({
        training: { allowed: [], blocked: ['A'] },
        answer: { allowed: ['X'], blocked: ['B', 'C', 'D', 'E', 'F', 'G', 'H', 'I'] },
      }),
    );
    expect(line).toBe(
      'For the home page (/), robots.txt blocks the 1 AI training crawler we check (A) and 8 of the 9 search and user-triggered crawlers (B, C, D, E, F, G and 2 more).',
    );
  });

  it('says when part of the file was not read', () => {
    expect(crawlerRulesLine(rules({ truncated: true }))).toBe(
      'robots.txt lets all 5 AI crawlers we check fetch the home page (/). Rules for other paths are not read. Part of the file was not read.',
    );
  });

  it('replaces the verdict of the crawler access row when the file was read', () => {
    for (const name of ['unknown', 'hosted']) {
      const report = fixture(name);
      const rows = formatAiread(report).categories;
      const row = rows.find((c) => c.name === 'Crawler access')!;
      expect(row.fromRules).toBe(true);
      expect(row.verdict).toBe(crawlerRulesLine(report));
      expect(row.note).toBe('');
      // One voice: the scanner's own sentence is not shown next to it.
      expect(row.verdict).not.toContain(report.categories['Crawler access'].verdict);
      expect(rows.filter((c) => c.fromRules || c.note)).toHaveLength(1);
      // The score is the scanner's.
      expect(row.score).toBe(report.categories['Crawler access'].score);
    }
  });

  it('replaces the verdict with the line when the file could not be read', () => {
    for (const [reason, line] of [
      ['missing', 'The scan could not read a robots.txt file for this site.'],
      ['not-robots', 'The address /robots.txt does not return a robots.txt file.'],
    ] as const) {
      const report = fixture('full');
      report.access.crawlerRules = { parsed: false, reason };
      const row = formatAiread(report).categories.find((c) => c.name === 'Crawler access')!;
      expect(row.fromRules).toBe(true);
      expect(row.verdict).toBe(line);
      expect(row.note).toBe('');
    }
  });
});

describe('accessibilityFindings', () => {
  it('orders the rules by impact and then by elements, and bounds what it returns', () => {
    const found = accessibilityFindings({
      accessibility: {
        available: true,
        detail: {
          total: 9,
          topRules: [
            { impact: 'moderate', nodes: 3, help: 'Heading levels should only increase by one' },
            { impact: 'serious', nodes: 2, help: 'Elements must meet minimum color contrast.' },
            { impact: 'serious', nodes: 7.9, help: `  ${'word '.repeat(60)}` },
            { impact: 'odd', nodes: 'x', help: 'Unknown impact' },
            { impact: 'minor', nodes: 1, help: '' },
            { impact: 'critical', nodes: 1, help: 'One' },
            { impact: 'minor', nodes: 1, help: 'Two' },
            { impact: 'minor', nodes: 1, help: 'Three' },
          ],
        },
      },
    })!;
    expect(found.total).toBe(9);
    expect(found.rules).toHaveLength(MAX_RULES);
    expect(found.rules.map((r) => r.nodes)).toEqual([1, 7, 2, 3, 1]);
    expect(found.rules[0].help).toBe('One');
    expect(found.rules[2].help).toBe('Elements must meet minimum color contrast');
    expect(found.rules[1].help.length).toBeLessThanOrEqual(MAX_RULE_TEXT);
    expect(found.rules[1].help.endsWith('…')).toBe(true);
  });
  it('is null when the checks found nothing or did not run', () => {
    expect(accessibilityFindings({})).toBeNull();
    expect(
      accessibilityFindings({ accessibility: { available: false, detail: { total: 3 } } }),
    ).toBeNull();
    expect(
      accessibilityFindings({ accessibility: { available: true, detail: { total: 0 } } }),
    ).toBeNull();
  });
});

describe('site wording in place of the scanner verdicts', () => {
  const RETIRED = [/THIS is the big one/i, /choke/i, /—/, /every AI tool/i, /agents must guess/i];
  it.each(['full', 'clean', 'blocked', 'hosted', 'unknown', 'sample-static', 'sample-builder'])(
    'the %s report shows none of the retired phrases',
    (name) => {
      const m = formatAiread(fixture(name));
      for (const text of [m.verdict, m.scoreLine, ...m.categories.map((c) => c.verdict)]) {
        for (const re of RETIRED) expect(text).not.toMatch(re);
      }
    },
  );
  it('keeps the scanner names as keys and shows the site names', () => {
    const rows = formatAiread(fixture('full')).categories;
    expect(rows.map((c) => c.name)).toEqual([
      'Content fidelity',
      'Token efficiency',
      'Structured data',
      'Crawler access',
      'Citation readiness',
    ]);
    expect(rows.map((c) => c.label)).toEqual([
      'Text in the raw HTML',
      'Markup around the text',
      'Metadata for machines',
      'Crawler access',
      'Source details',
    ]);
  });
  it('marks each row pass, attention or fail', () => {
    expect(formatAiread(fixture('full')).categories.map((c) => c.state)).toEqual([
      'fail',
      'attention',
      'pass',
      'pass',
      'pass',
    ]);
    expect(formatAiread(fixture('clean')).categories.every((c) => c.state === 'pass')).toBe(true);
  });
  it('asks for an author and a date on an article only', () => {
    const home = fixture('full');
    expect(formatAiread(home).categories.at(-1)!.verdict).not.toMatch(/author/);
    const article = {
      ...home,
      signals: { ...home.signals, jsonLdTypes: ['Article'], published: false, modified: false },
    };
    const row = formatAiread(article).categories.at(-1)!;
    expect(row.verdict).toContain('No author name and date. On an article, add both.');
    expect(row.state).toBe('attention');
  });
  it('words a nearly full markup bar as lean', () => {
    const r = fixture('full');
    r.categories['Token efficiency'] = { ...r.categories['Token efficiency'], score: 19, max: 20 };
    r.categories['Token efficiency'].detail = {
      bloatX: 19,
      rawHtmlTokens: 15000,
      cleanTokens: 790,
    };
    expect(formatAiread(r).categories[1].verdict).toBe(
      'About 19 tokens of HTML per token of text. Little for a fetcher to strip.',
    );
  });
});

describe('the verdict line', () => {
  const withShare = (fidelity: number, extra: Record<string, unknown> = {}) => {
    const r = fixture('sample-static');
    r.categories['Content fidelity'] = {
      ...r.categories['Content fidelity'],
      flag: undefined,
      detail: { fidelity },
    };
    return { ...r, ...extra };
  };
  it('says how much a crawler gets when most of the text needs JavaScript', () => {
    expect(verdictLine(fixture('full'))).toBe(
      'A crawler that skips JavaScript gets about 38% of this page’s text.',
    );
  });
  it('says what is in the raw HTML when part of it is', () => {
    expect(verdictLine(withShare(0.65))).toBe(
      'About 65% of this page’s text is in the raw HTML. The rest appears only after JavaScript runs.',
    );
  });
  it('names robots.txt when the text is there but search and user-triggered crawlers are kept out', () => {
    const r = withShare(1);
    r.access.crawlerRules.answer.blocked = ['OAI-SearchBot'];
    r.access.crawlerRules.answer.allowed = r.access.crawlerRules.answer.allowed.filter(
      (n: string) => n !== 'OAI-SearchBot',
    );
    expect(verdictLine(r)).toMatch(
      /^The text is in the raw HTML, but robots.txt keeps 1 of the \d+ search and user-triggered crawlers out of the home page, among them OAI-SearchBot\.$/,
    );
    expect(formatAiread(r).word).toBe('Readable, blocked');
  });
  it('separates AI training crawlers from search and user-triggered crawlers', () => {
    const r = withShare(1);
    r.access.crawlerRules.training.blocked = ['GPTBot', 'CCBot'];
    expect(verdictLine(r)).toMatch(
      /^The text is in the raw HTML\. For the home page, robots.txt blocks 2 AI training crawlers and lets all \d+ search and user-triggered crawlers in\.$/,
    );
    expect(formatAiread(r).word).toBe('Readable');
  });
  it('says the page is readable when nothing blocks it', () => {
    expect(verdictLine(fixture('sample-static'))).toBe(
      'The text of this page is in the raw HTML, and robots.txt lets all 21 AI crawlers we check fetch the home page.',
    );
  });
  it('says almost nothing was read on a thin page', () => {
    const r = fixture('blocked');
    for (const k of ['preConsentLeak', 'scriptInventory', 'seoDefects']) r[k].status = 'ok';
    expect(isRenderUnreliable(r)).toBe(false);
    expect(verdictLine(r)).toBe(
      'We could read almost nothing on this page, even after running JavaScript. It may block automated visitors or need a login.',
    );
  });
});

describe('a render the scan doubts', () => {
  it('is read from a blocked risk lens or a render error', () => {
    expect(isRenderUnreliable(fixture('blocked'))).toBe(true);
    expect(isRenderUnreliable({ ...fixture('clean'), renderError: 'timeout' })).toBe(true);
    expect(isRenderUnreliable(fixture('clean'))).toBe(false);
    expect(isRenderUnreliable(fixture('full'))).toBe(false);
    expect(isRenderUnreliable(null)).toBe(false);
  });
  it('drops the JavaScript flag and says the comparison may be wrong', () => {
    const r = { ...fixture('full'), seoDefects: { status: 'blocked', verdict: 'unknown' } };
    const m = formatAiread(r);
    expect(m.verdict).toBe(
      'We could not render this page reliably. The rows below may describe a block page, not the real one.',
    );
    expect(m.word).toBe('Unclear');
    expect(m.categories[0].flag).toBe('');
    expect(m.categories[0].state).toBe('attention');
    expect(m.categories[0].verdict).toContain('so this comparison may be wrong');
  });
});

describe('edge cases in the wording', () => {
  it('leaves out the search-crawler clause when the reading has none', () => {
    const r = fixture('sample-static');
    r.access.crawlerRules.training.blocked = ['GPTBot', 'CCBot'];
    r.access.crawlerRules.answer = { allowed: [], blocked: [] };
    expect(verdictLine(r)).toBe(
      'The text is in the raw HTML. For the home page, robots.txt blocks 2 AI training crawlers.',
    );
  });
  it('treats a title the result does not report as unknown', () => {
    const r = fixture('full');
    delete r.signals.title;
    const row = formatAiread(r).categories.at(-1)!;
    expect(row.verdict).not.toContain('No title.');
    expect(row.state).toBe('pass');
    // A title the result reports as empty is still missing.
    const empty = { ...fixture('full'), signals: { ...fixture('full').signals, title: '' } };
    const emptyRow = formatAiread(empty).categories.at(-1)!;
    expect(emptyRow.verdict).toContain('No title.');
    expect(emptyRow.state).toBe('attention');
  });
});

// The newer report shape: report.render, a category left unmeasured, and a
// ready-made robots.txt sentence. Older and cached results keep the old one.
describe('the newer report shape', () => {
  const SUMMARY =
    'For the home page (/), robots.txt blocks 2 of the 8 AI training crawlers we check (GPTBot, ClaudeBot) and 1 of the 13 search and user-triggered crawlers (OAI-SearchBot).';

  it('prefers the ready-made robots.txt sentence and keeps the builder for older results', () => {
    expect(crawlerRulesLine(fixture('summary'))).toBe(SUMMARY);
    expect(crawlerRulesLine(fixture('unknown'))).toBe(
      'For the home page (/), robots.txt blocks 2 of the 8 AI training crawlers we check (GPTBot, ClaudeBot) and 1 of the 13 search and user-triggered crawlers (OAI-SearchBot).',
    );
    const blank = fixture('summary');
    blank.access.crawlerRules.summary = '  ';
    expect(crawlerRulesLine(blank)).toBe(crawlerRulesLine(fixture('unknown')));
    const row = formatAiread(fixture('summary')).categories.find(
      (c) => c.name === 'Crawler access',
    )!;
    expect(row).toMatchObject({ verdict: SUMMARY, fromRules: true });
  });

  it('reads the render from report.render when present, else from the lenses', () => {
    expect(isRenderUnreliable(fixture('ungraded'))).toBe(true);
    expect(isRenderUnreliable(fixture('summary'))).toBe(false);
    // render.reliable wins over a lens that reports a block.
    const ok = { ...fixture('summary'), seoDefects: { status: 'blocked', verdict: 'unknown' } };
    expect(isRenderUnreliable(ok)).toBe(false);
    // Without report.render the older fields still decide.
    expect(isRenderUnreliable(fixture('blocked'))).toBe(true);
  });

  it('gives the render reason as short plain text', () => {
    expect(renderReason(fixture('ungraded'))).toBe('HTTP 403; title "Access Denied"');
    expect(renderReason(fixture('summary'))).toBe('');
    expect(renderReason(fixture('blocked'))).toBe('');
    const long = fixture('ungraded');
    long.render.reason = 'x'.repeat(500);
    expect(renderReason(long).length).toBeLessThanOrEqual(120);
    const none = fixture('ungraded');
    none.render.reason = null;
    expect(renderReason(none)).toBe('');
  });

  it('shows an ungraded result with no letter, no score and no null or NaN text', () => {
    const r = fixture('ungraded');
    expect(isUngraded(r)).toBe(true);
    expect(isUngraded(fixture('summary'))).toBe(false);
    expect(isUngraded(fixture('full'))).toBe(false);
    const m = formatAiread(r);
    expect(m.grade).toBeNull();
    expect(m.score).toBeNull();
    expect(m.word).toBe('Unclear');
    expect(m.scoreLine).toBe(UNGRADED_LINE);
    expect(m.renderReason).toBe('HTTP 403; title "Access Denied"');
    expect(m.verdict).toBe(
      'We could not render this page reliably, so how much of its text needs JavaScript was not measured. Check that the page is public and does not block automated visitors, then check it again.',
    );
    const text = m.categories[0];
    expect(text).toMatchObject({
      name: 'Content fidelity',
      state: 'not-measured',
      score: null,
      pct: null,
      flag: '',
      verdict: NOT_MEASURED_TEXT,
    });
    // The other rows are still there and measured.
    expect(m.categories.slice(1).every((c) => typeof c.score === 'number')).toBe(true);
    const all = JSON.stringify(m);
    expect(all).not.toMatch(/null\/|NaN|undefined|grade null/);
  });

  it('handles a null score on any category', () => {
    const r = fixture('full');
    r.categories['Token efficiency'].score = null;
    const row = formatAiread(r).categories[1];
    expect(row).toMatchObject({
      state: 'not-measured',
      score: null,
      pct: null,
      verdict: 'Not measured in this check.',
    });
  });
});

describe('the robots.txt line reads the same as the scanner’s sentence', () => {
  const rules = (cr: Record<string, unknown>) => ({
    access: { crawlerRules: { parsed: true, truncated: false, wildcardBlocksAll: false, ...cr } },
  });
  it('says all N when a whole group is blocked', () => {
    expect(
      crawlerRulesLine(
        rules({
          training: { allowed: [], blocked: ['GPTBot', 'ClaudeBot', 'CCBot'] },
          answer: { allowed: ['OAI-SearchBot', 'PerplexityBot'], blocked: [] },
        }),
      ),
    ).toBe(
      'For the home page (/), robots.txt blocks all 3 AI training crawlers we check (GPTBot, ClaudeBot, CCBot) and 0 of the 2 search and user-triggered crawlers.',
    );
  });
  it('says the 1 for a group of one, and leaves out a group the reading does not list', () => {
    expect(
      crawlerRulesLine(
        rules({
          training: { allowed: [], blocked: [] },
          answer: { allowed: [], blocked: ['PerplexityBot'] },
        }),
      ),
    ).toBe(
      'For the home page (/), robots.txt blocks the 1 search and user-triggered crawler (PerplexityBot).',
    );
  });
  it('treats measured: false as not measured, whatever the score says', () => {
    const r = fixture('full');
    r.categories['Structured data'] = { ...r.categories['Structured data'], measured: false };
    expect(formatAiread(r).categories[2]).toMatchObject({
      state: 'not-measured',
      score: null,
      pct: null,
    });
  });
});

describe('ungraded warnings', () => {
  const csr = (share: number) => ({
    id: 'csr-gap',
    kind: 'ungraded',
    reason: 'x',
    detail: { staticTextLen: 1, renderedTextLen: 2, share, threshold: 0.4 },
  });
  const robots = (blocked: unknown, total: unknown = 7) => ({
    id: 'search-crawlers-blocked',
    kind: 'ungraded',
    reason: 'x',
    detail: { path: '/', blocked, blockedCount: 0, total },
  });
  // The report with the graded content row's flag removed, so the warning is
  // not a repeat of it (see the duplicate tests below).
  const unflagged = (r: any) => {
    const c = { ...r.categories };
    if (c['Content fidelity'])
      c['Content fidelity'] = { ...c['Content fidelity'], flag: undefined };
    return { ...r, categories: c };
  };
  const withW = (name: string, warnings: unknown, extra: Record<string, unknown> = {}) => ({
    ...unflagged(fixture(name)),
    warnings,
    ...extra,
  });

  it('names the blocked search crawlers on a graded report', () => {
    const [w] = ungradedWarnings(withW('full', [robots(['OAI-SearchBot', 'PerplexityBot'])]));
    expect(w.id).toBe('search-crawlers-blocked');
    expect(w.text).toBe(
      'robots.txt blocks 2 search-index crawlers for this page, a subset of the search and user-triggered crawlers counted above: OAI-SearchBot, PerplexityBot. The answer engines behind these crawlers may not show this page.',
    );
  });

  it('reads the same on an ungraded report and never mentions a grade', () => {
    const r = withW('ungraded', [robots(['Claude-SearchBot'])]);
    const [w] = ungradedWarnings(r);
    expect(w.text).toBe(
      'robots.txt blocks 1 search-index crawler for this page, a subset of the search and user-triggered crawlers counted above: Claude-SearchBot. The answer engines behind these crawlers may not show this page.',
    );
    expect(w.text.toLowerCase()).not.toMatch(/grade|score/);
    expect(formatAiread(r).grade).toBeNull();
    expect(formatAiread(r).warnings).toHaveLength(1);
  });

  it('says all when every crawler is blocked', () => {
    const all = ['A', 'B', 'C', 'D', 'E', 'F', 'G'];
    expect(ungradedWarnings(withW('full', [robots(all)]))[0].text).toMatch(
      /^robots\.txt blocks all 7 search-index crawlers we check for this page, a subset of the search and user-triggered crawlers counted above: /,
    );
  });

  it('states the csr gap as fact only when the render gap confirms it', () => {
    const r = withW('full', [csr(0.38)], { renderGap: { verdict: 'gap' } });
    expect(ungradedWarnings(r)[0].text).toBe(
      'The raw HTML holds about 38% of the rendered text, so AI crawlers that don’t run JavaScript see only part of the content.',
    );
  });

  it.each([undefined, 'not-measured', 'crawler-blocked'])(
    'hedges the csr gap when the render gap verdict is %s',
    (verdict) => {
      const r = withW('full', [csr(0.38)], verdict ? { renderGap: { verdict } } : {});
      const text = ungradedWarnings(r)[0].text;
      expect(text).toContain('may see only part of the content');
      expect(text).not.toContain('JavaScript see only part');
    },
  );

  it('states the csr gap as fact when a crawler fetch showed the gap (crawler-differs)', () => {
    const r = withW('full', [csr(0.38)], { renderGap: { verdict: 'crawler-differs' } });
    expect(ungradedWarnings(r)[0].text).toContain('JavaScript see only part of the content');
  });

  it('is not shown when the graded content row already flags the gap', () => {
    const base = fixture('full');
    expect(base.categories['Content fidelity'].flag).toBe('csr-gap');
    const r = {
      ...base,
      warnings: [csr(0.38), robots(['OAI-SearchBot'])],
      renderGap: { verdict: 'gap' },
    };
    expect(ungradedWarnings(r).map((w) => w.id)).toEqual(['search-crawlers-blocked']);
  });

  it('is shown when the graded row is absent or not flagged', () => {
    const base = fixture('full');
    const w = { warnings: [csr(0.38)], renderGap: { verdict: 'gap' } };
    expect(ungradedWarnings({ ...unflagged(base), ...w })).toHaveLength(1);
    const { categories, ...noRows } = base;
    void categories;
    expect(ungradedWarnings({ ...noRows, ...w })).toHaveLength(1);
  });

  it.each(['no-gap', 'served-to-crawler'])(
    'drops the csr gap when the render gap verdict is %s',
    (verdict) => {
      expect(ungradedWarnings(withW('full', [csr(0.38)], { renderGap: { verdict } }))).toEqual([]);
    },
  );

  it('drops the csr gap when the render is unreliable', () => {
    expect(
      ungradedWarnings(withW('ungraded', [csr(0.1)], { renderGap: { verdict: 'gap' } })),
    ).toEqual([]);
  });

  it('rounds the share down, as the scanner does', () => {
    const g = { renderGap: { verdict: 'gap' } };
    expect(ungradedWarnings(withW('full', [csr(0.399)], g))[0].text).toContain('about 39%');
    expect(ungradedWarnings(withW('full', [csr(0.389)], g))[0].text).toContain('about 38%');
    expect(ungradedWarnings(withW('full', [csr(0.29)], g))[0].text).toContain('about 29%');
    expect(ungradedWarnings(withW('full', [csr(0.009)], g))[0].text).toContain('less than 1%');
    expect(ungradedWarnings(withW('full', [csr(0.4)], g))).toEqual([]);
  });

  it('gives an empty list for missing, empty or malformed warnings', () => {
    for (const w of [undefined, null, [], 'x', {}, [null, 3, 'a'], [{ id: 'csr-gap' }]]) {
      expect(ungradedWarnings(withW('full', w))).toEqual([]);
    }
    expect(ungradedWarnings(null)).toEqual([]);
    expect(ungradedWarnings(withW('full', [robots([])]))).toEqual([]);
    expect(ungradedWarnings(withW('full', [robots('OAI-SearchBot')]))).toEqual([]);
  });

  it('ignores unknown ids, other kinds and odd crawler names, and repeats', () => {
    const r = withW('full', [
      { id: 'something-new', kind: 'ungraded', detail: {} },
      { ...robots(['OAI-SearchBot']), kind: 'graded' },
      robots(['<b>x</b>', 'PerplexityBot']),
      robots(['MistralAI-Index']),
    ]);
    const out = ungradedWarnings(r);
    expect(out).toHaveLength(1);
    expect(out[0].text).toContain(': PerplexityBot.');
  });

  it('does not change the grade, score or rows', () => {
    const base = fixture('full');
    const a = formatAiread(base);
    const b = formatAiread({
      ...base,
      warnings: [robots(['OAI-SearchBot']), csr(0.1)],
      renderGap: { verdict: 'gap' },
    });
    expect({ ...b, warnings: [] }).toEqual({ ...a, warnings: [] });
  });
});
