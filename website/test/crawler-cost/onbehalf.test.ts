// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { Aggregator, emptyAggregate } from '../../src/lib/crawler-cost/aggregate';
import { analyzeFiles } from '../../src/lib/crawler-cost/analyze';
import type { LineSource } from '../../src/lib/crawler-cost/analyze';
import {
  DEDUP_WINDOW_MS,
  MAX_PATH_KEY,
  MAX_TRACKED_PATHS,
  OnBehalfCollector,
  TOP_PATHS,
  cutSafe,
  displayPath,
  foldTimes,
  normalisePath,
  onBehalfTable,
} from '../../src/lib/crawler-cost/onbehalf';
import { formatSummary } from '../../src/lib/crawler-cost/summary';
import type { ParsedLine } from '../../src/lib/crawler-cost/types';

const fixtureText = readFileSync(
  new URL('../fixtures/crawler-cost/cc-onbehalf.log', import.meta.url),
  'utf8',
);
function src(name: string, text: string): LineSource {
  const blob = new Blob([text]);
  return { name, size: blob.size, stream: () => blob.stream() };
}
const T0 = Date.UTC(2026, 9, 10, 10, 0, 0);
const CHATGPT_USER = 'Mozilla/5.0 AppleWebKit/537.36; compatible; ChatGPT-User/1.0';
function line(over: Partial<ParsedLine>): ParsedLine {
  return {
    time: T0,
    method: 'GET',
    path: '/',
    query: '',
    status: 200,
    bytes: 100,
    referer: null,
    userAgent: null,
    ...over,
  };
}

describe('normalisePath', () => {
  it.each([
    ['/guide/', '/guide'],
    ['/guide', '/guide'],
    ['/guide//', '/guide'],
    ['//guide///intro//', '/guide/intro'],
    ['/guide/?a=1', '/guide'],
    ['/guide?a=1#top', '/guide'],
    ['/guide#top', '/guide'],
    ['/', '/'],
    ['//', '/'],
    ['/?q=1', '/'],
    ['https://example.com/guide/?a=1', '/guide'],
    ['http://example.com', '/'],
    ['/Guide/Intro.html', '/Guide/Intro.html'],
    ['/caf%C3%A9/', '/caf%C3%A9'],
    ['/a%2Fb/', '/a%2Fb'],
    ['/a/../b', '/a/../b'],
    ['/..', '/..'],
    ['/shop;jsessionid=ABC123', '/shop'],
    ['/a;v=1/b;jsessionid=x/', '/a/b'],
    ['/;jsessionid=x', '/'],
  ])('%s -> %s', (raw, want) => {
    expect(normalisePath(raw)).toBe(want);
  });

  it.each([['*'], [''], ['example.com:443'], ['garbage']])('%s is not a path', (raw) => {
    expect(normalisePath(raw)).toBeNull();
  });

  it('caps the key length without splitting a surrogate pair', () => {
    expect(normalisePath('/' + 'a'.repeat(5000))?.length).toBe(MAX_PATH_KEY);
    // A non-BMP character straddling the cut is dropped whole.
    const key = normalisePath('/' + 'a'.repeat(MAX_PATH_KEY - 2) + '\u{1F600}tail') ?? '';
    expect(key.length).toBe(MAX_PATH_KEY - 1);
    expect(key.at(-1)).toBe('a');
    expect(cutSafe('ab\u{1F600}', 3)).toBe('ab');
    expect(cutSafe('ab\u{1F600}', 4)).toBe('ab\u{1F600}');
  });

  it('displayPath cuts long paths with an ellipsis and keeps short ones', () => {
    expect(displayPath('/guide')).toBe('/guide');
    const long = '/' + 'x'.repeat(300);
    const shown = displayPath(long);
    expect(shown.length).toBe(121);
    expect(shown.endsWith('…')).toBe(true);
  });
});

describe('OnBehalfCollector: repeat-fetch folding', () => {
  it('folds repeats by the same operator on the same path inside the window', () => {
    const c = new OnBehalfCollector();
    c.addFetch('/guide/', 'OpenAI', T0);
    c.addFetch('/guide', 'OpenAI', T0 + 20_000);
    c.addFetch('/guide/?x=1', 'OpenAI', T0 + DEDUP_WINDOW_MS - 1);
    const r = c.result();
    expect(r.fetches).toBe(1);
    expect(r.rawFetches).toBe(3);
    expect(r.rows[0]).toMatchObject({ path: '/guide', fetches: 1, byOperator: { OpenAI: 1 } });
  });

  it('counts again at the window edge, anchored on the counted fetch', () => {
    const c = new OnBehalfCollector();
    c.addFetch('/a', 'OpenAI', T0);
    c.addFetch('/a', 'OpenAI', T0 + 40_000); // folded, does not move the anchor
    c.addFetch('/a', 'OpenAI', T0 + DEDUP_WINDOW_MS); // counted
    c.addFetch('/a', 'OpenAI', T0 + DEDUP_WINDOW_MS + 30_000); // folded
    expect(c.result().fetches).toBe(2);
  });

  it('keeps operators and paths apart', () => {
    const c = new OnBehalfCollector();
    c.addFetch('/a', 'OpenAI', T0);
    c.addFetch('/a', 'Perplexity', T0);
    c.addFetch('/b', 'OpenAI', T0);
    const r = c.result();
    expect(r.fetches).toBe(3);
    expect(r.rows.find((x) => x.path === '/a')?.byOperator).toEqual({ OpenAI: 1, Perplexity: 1 });
  });

  it('counts every fetch that has no timestamp', () => {
    const c = new OnBehalfCollector();
    c.addFetch('/a', 'OpenAI', null);
    c.addFetch('/a', 'OpenAI', null);
    c.addFetch('/a', 'OpenAI', T0);
    expect(c.result().fetches).toBe(3);
  });

  it('gives the same count in every arrival order', () => {
    const permutations = (xs: number[]): number[][] =>
      xs.length <= 1
        ? [xs]
        : xs.flatMap((x, i) =>
            permutations([...xs.slice(0, i), ...xs.slice(i + 1)]).map((p) => [x, ...p]),
          );
    for (const [secs, want] of [
      [[0, 50, 100], 2],
      [[0, 500, 990, 1020, 2000], 4],
      [[0, 59, 60, 119, 120], 3],
    ] as Array<[number[], number]>) {
      for (const order of permutations(secs)) {
        const c = new OnBehalfCollector();
        for (const s of order) c.addFetch('/a', 'OpenAI', T0 + s * 1000);
        expect(c.result().fetches, order.join(',')).toBe(want);
      }
      expect(foldTimes(secs.map((x) => x * 1000))).toBe(want);
    }
  });
});

describe('OnBehalfCollector: visits, order and caps', () => {
  it('joins visits to fetched paths on the normalised path and keeps visit-only paths', () => {
    const c = new OnBehalfCollector();
    c.addFetch('/guide/', 'OpenAI', T0);
    c.addVisit('/guide');
    c.addVisit('/guide/?utm_source=chatgpt.com');
    c.addVisit('/landing/');
    const r = c.result();
    expect(r.visits).toBe(3);
    expect(r.rows).toEqual([
      { path: '/guide', fetches: 1, rawFetches: 1, byOperator: { OpenAI: 1 }, visits: 2 },
      { path: '/landing', fetches: 0, rawFetches: 0, byOperator: {}, visits: 1 },
    ]);
  });

  it('orders by fetches, then visits, then path, and caps at the top N', () => {
    const c = new OnBehalfCollector();
    for (let i = 0; i < TOP_PATHS + 4; i++) c.addFetch(`/p${String(i).padStart(2, '0')}`, 'X', T0);
    c.addFetch('/hot', 'X', T0);
    c.addFetch('/hot', 'Y', T0);
    c.addVisit('/p03');
    c.addVisit('/visit-only');
    const r = c.result();
    expect(r.rows).toHaveLength(TOP_PATHS);
    expect(r.rows.slice(0, 3).map((x) => x.path)).toEqual(['/hot', '/p03', '/p00']);
    expect(r.paths).toBe(TOP_PATHS + 6);
    expect(r.more).toEqual({ paths: 6, fetches: 5, visits: 1 });
  });

  it('lists operators by fetches, most first', () => {
    const c = new OnBehalfCollector();
    c.addFetch('/a', 'B', T0);
    c.addFetch('/b', 'B', T0);
    c.addFetch('/a', 'A', T0);
    c.addFetch('/a', 'C', T0);
    c.addFetch('/b', 'C', T0);
    expect(c.result().operators).toEqual([
      { operator: 'B', fetches: 2 },
      { operator: 'C', fetches: 2 },
      { operator: 'A', fetches: 1 },
    ]);
  });

  it('pins the documented path limit', () => {
    expect(MAX_TRACKED_PATHS).toBe(10_000);
  });

  it('keeps a busy path when a burst of one-off paths arrives first', () => {
    const c = new OnBehalfCollector(8);
    for (let i = 0; i < 100; i++) c.addFetch(`/junk/${i}`, 'X', T0 + i * 1000);
    // Misra-Gries keeps any path with more than about N / (cap / 2) requests.
    for (let i = 0; i < 30; i++) c.addFetch('/real', 'OpenAI', T0 + i * 120_000);
    c.addVisit('/real');
    for (let i = 100; i < 200; i++) c.addFetch(`/junk/${i}`, 'X', T0 + i * 1000);
    const r = c.result();
    expect(r.rows[0]).toMatchObject({ path: '/real', fetches: 30, visits: 1 });
    expect(r.paths).toBeLessThanOrEqual(8);
    expect(r.approximate).toBe(true);
    expect(r.droppedPaths).toBeGreaterThan(0);
    // Dropped paths keep their folded fetches in the totals.
    expect(r.fetches).toBe(230);
    expect(r.rawFetches).toBe(230);
    expect(r.visits).toBe(1);
  });

  it('keeps a busy path when the one-off paths come before and after it', () => {
    const c = new OnBehalfCollector(8);
    for (let i = 0; i < 60; i++) c.addFetch('/real', 'OpenAI', T0 + i * 120_000);
    for (let i = 0; i < 300; i++) c.addFetch(`/junk/${i}`, 'X', null);
    expect(c.result().rows[0].path).toBe('/real');
  });

  it('counts fetches past the timestamp store without folding, and says so', () => {
    const c = new OnBehalfCollector(MAX_TRACKED_PATHS, 2);
    c.addFetch('/a', 'X', T0);
    c.addFetch('/a', 'X', T0 + 1000);
    c.addFetch('/a', 'X', T0 + 2000);
    const r = c.result();
    expect(r.fetches).toBe(2);
    expect(r.unfoldedFetches).toBe(1);
    expect(r.approximate).toBe(true);
  });

  it('leaves out targets that are not a path', () => {
    const c = new OnBehalfCollector();
    c.addFetch('*', 'X', T0);
    c.addVisit('*');
    const r = c.result();
    expect(r).toMatchObject({ rawFetches: 0, visits: 0, paths: 0 });
  });
});

describe('onBehalfTable', () => {
  it('gives the top operators their own columns and folds the rest into Other', () => {
    const c = new OnBehalfCollector();
    const ops = ['A', 'B', 'C', 'D', 'E', 'F', 'G'];
    ops.forEach((op, i) => {
      for (let k = 0; k <= ops.length - i; k++) c.addFetch(`/p${k}`, op, T0);
    });
    const t = onBehalfTable(c.result(), 5);
    expect(t.columns).toEqual(['A', 'B', 'C', 'D', 'E']);
    expect(t.other).toBe(true);
    const p0 = t.rows.find((r) => r.path === '/p0');
    expect(p0?.cells).toEqual([1, 1, 1, 1, 1]);
    expect(p0?.other).toBe(2);
    expect(p0?.fetches).toBe(7);
  });

  it('has no Other column when every operator fits', () => {
    const c = new OnBehalfCollector();
    c.addFetch('/a', 'A', T0);
    const t = onBehalfTable(c.result(), 5);
    expect(t.columns).toEqual(['A']);
    expect(t.other).toBe(false);
  });
});

describe('Aggregator feeds the view from the existing classification', () => {
  it('counts fetcher-kind page requests only; assets and other kinds stay out', () => {
    const ag = new Aggregator();
    ag.add(line({ path: '/guide/', userAgent: CHATGPT_USER }));
    ag.add(line({ path: '/app.js', userAgent: CHATGPT_USER }));
    ag.add(line({ path: '/guide/', userAgent: 'Mozilla/5.0 (compatible; GPTBot/1.2)' }));
    ag.add(line({ path: '/guide/', userAgent: 'Mozilla/5.0 Chrome/130', referer: null }));
    ag.add(
      line({ path: '/guide/', userAgent: 'Mozilla/5.0 Chrome/130', referer: 'https://claude.ai/' }),
    );
    const r = ag.result();
    expect(r.onBehalf.rawFetches).toBe(1);
    expect(r.onBehalf.visits).toBe(1);
    expect(r.onBehalf.visits).toBe(r.referredPageRequests);
    expect(r.onBehalf.rawFetches).toBe(r.fetcherPageRequests);
  });

  it('an empty aggregate carries an empty view', () => {
    expect(emptyAggregate().onBehalf).toMatchObject({ rows: [], fetches: 0, visits: 0 });
  });
});

describe('the fixture log', () => {
  it('gives the golden view', async () => {
    const a = await analyzeFiles([src('cc-onbehalf.log', fixtureText)]);
    const ob = a.onBehalf;
    expect(ob.fetches).toBe(33);
    expect(ob.rawFetches).toBe(36);
    expect(ob.rawFetches).toBe(a.fetcherPageRequests);
    expect(ob.visits).toBe(4);
    expect(ob.visits).toBe(a.referredPageRequests);
    expect(ob.paths).toBe(31);
    expect(ob.operators).toEqual([
      { operator: 'Perplexity', fetches: 29 },
      { operator: 'OpenAI', fetches: 3 },
      { operator: 'Anthropic', fetches: 1 },
    ]);
    expect(ob.rows).toHaveLength(TOP_PATHS);
    expect(ob.rows[0]).toEqual({
      path: '/guide',
      fetches: 4,
      rawFetches: 6,
      byOperator: { OpenAI: 2, Perplexity: 1, Anthropic: 1 },
      visits: 2,
    });
    expect(ob.rows[1]).toEqual({
      path: '/pricing',
      fetches: 1,
      rawFetches: 2,
      byOperator: { OpenAI: 1 },
      visits: 1,
    });
    expect(ob.rows[2].path).toBe('/docs/p01');
    expect(ob.rows[24].path).toBe('/docs/p23');
    expect(ob.more).toEqual({ paths: 6, fetches: 5, visits: 1 });
    expect(ob.approximate).toBe(false);
    expect(ob.droppedPaths).toBe(0);
    for (const r of ob.rows) expect(r.path).not.toMatch(/[?#]/);
  });
});

describe('rotated files', () => {
  const at = (sec: number, path = '/guide/') => {
    const d = new Date(T0 + sec * 1000);
    const pad = (x: number) => String(x).padStart(2, '0');
    const ts = `${pad(d.getUTCDate())}/Oct/2026:${pad(d.getUTCHours())}:${pad(d.getUTCMinutes())}:${pad(d.getUTCSeconds())} +0000`;
    return `203.0.113.9 - - [${ts}] "GET ${path} HTTP/1.1" 200 100 "-" "${CHATGPT_USER}"\n`;
  };
  it('give the same view whichever file is dropped first', async () => {
    const a = [0, 500, 990, 0, 30].map((s, i) => at(s, i < 3 ? '/guide/' : '/b')).join('');
    const b = [1020, 2000, 50, 100].map((s, i) => at(s, i < 2 ? '/guide/' : '/b')).join('');
    const ab = await analyzeFiles([src('access.log.1', a), src('access.log', b)]);
    const ba = await analyzeFiles([src('access.log', b), src('access.log.1', a)]);
    expect(ab.onBehalf).toEqual(ba.onBehalf);
    expect(ab.onBehalf.rows.map((r) => [r.path, r.fetches])).toEqual([
      ['/guide', 4],
      ['/b', 2],
    ]);
  });
});

describe('the copied summary stays path-free and host-free', () => {
  it('is identical with and without the on-behalf data and names no fixture path', async () => {
    const a = await analyzeFiles([src('cc-onbehalf.log', fixtureText)]);
    const rates = { perGb: 0.09, perMillionRequests: 0, currency: 'USD' };
    const url = 'https://modpagespeed.com/ai-crawler-cost/';
    const withView = formatSummary(a, rates, url);
    const without = formatSummary({ ...a, onBehalf: emptyAggregate().onBehalf }, rates, url);
    expect(withView).toBe(without);
    const paths = new Set(
      [...fixtureText.matchAll(/"GET (\S+) HTTP/g)].flatMap((m) => [m[1], normalisePath(m[1])]),
    );
    const body = withView.replace(url, '');
    for (const p of paths) if (p !== '/') expect(body).not.toContain(p);
    expect(body).not.toMatch(/203\.0\.113|chatgpt\.com|perplexity\.ai|google\.com/);
  });
});
