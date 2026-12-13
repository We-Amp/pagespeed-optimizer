// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, expect, it } from 'vitest';
import { analyzeFiles } from '../../src/lib/crawler-cost/analyze';
import type { LineSource } from '../../src/lib/crawler-cost/analyze';
import {
  FEED_MAX_DAYS,
  addDays,
  dailyRow,
  parseFeed,
  series,
  summarize,
} from '../../src/lib/crawler-cost/daily';
import type { DailyRow } from '../../src/lib/crawler-cost/daily';

const fixtureUrl = new URL('../fixtures/crawler-cost/cc-nginx-combined.log', import.meta.url);
const fixture = readFileSync(fixtureUrl);
const src = (data: Uint8Array | string): LineSource => {
  const blob = new Blob([data as BlobPart]);
  return { name: 'access.log', size: blob.size, stream: () => blob.stream() };
};

const row = (date: string, requests: number, extra: Partial<DailyRow> = {}): DailyRow => ({
  date,
  requests: requests * 3,
  crawlerRequests: requests,
  crawlerBytes: requests * 1000,
  crawlerPageRequests: requests - 1,
  referredVisits: 1,
  crawlers: [
    { token: 'GPTBot', operator: 'OpenAI', kind: 'training', requests: requests - 1, bytes: 10 },
    { token: 'ClaudeBot', operator: 'Anthropic', kind: 'training', requests: 1, bytes: 5 },
  ],
  ...extra,
});

describe('dailyRow', () => {
  it('keeps totals and per-crawler counts, nothing from the lines', async () => {
    const agg = await analyzeFiles([src(fixture)]);
    const r = dailyRow(agg, '2026-10-10');
    expect(r).toMatchObject({
      date: '2026-10-10',
      requests: 8,
      crawlerRequests: 5,
      crawlerBytes: 33870,
      crawlerPageRequests: 3,
      referredVisits: 2,
    });
    expect(r.crawlers[0]).toEqual({
      token: 'GPTBot',
      operator: 'OpenAI',
      kind: 'training',
      requests: expect.any(Number),
      bytes: expect.any(Number),
    });
    // No paths, addresses, user agents or referrers survive.
    const json = JSON.stringify(r);
    expect(json).not.toMatch(/\d+\.\d+\.\d+\.\d+|https?:|Mozilla|"\//);
    expect(Object.keys(r).sort()).toEqual([
      'crawlerBytes',
      'crawlerPageRequests',
      'crawlerRequests',
      'crawlers',
      'date',
      'referredVisits',
      'requests',
    ]);
  });

  it('refuses a log from another day', async () => {
    const agg = await analyzeFiles([src(fixture)]);
    expect(() => dailyRow(agg, '2026-10-11')).toThrow(/not 2026-10-11/);
  });

  it('refuses input that is not a log', async () => {
    const agg = await analyzeFiles([src('hello\nworld\n')]);
    expect(() => dailyRow(agg, '2026-10-10')).toThrow(/did not parse/);
  });

  it('refuses a bad date', async () => {
    const agg = await analyzeFiles([src(fixture)]);
    expect(() => dailyRow(agg, '2026-13-40')).toThrow(/not a date/);
  });
});

describe('parseFeed', () => {
  const feed = (days: unknown[]) => ({
    schema: 1,
    generated: '2026-12-07T07:30:00Z',
    sites: 4,
    days,
  });
  it('accepts a feed and sorts its days', () => {
    const f = parseFeed(feed([row('2026-12-02', 5), row('2026-12-01', 4)]));
    expect(f?.days.map((d) => d.date)).toEqual(['2026-12-01', '2026-12-02']);
  });
  it('rejects anything malformed', () => {
    expect(parseFeed(null)).toBeNull();
    expect(parseFeed({ ...feed([row('2026-12-01', 4)]), schema: 2 })).toBeNull();
    expect(parseFeed(feed([]))).toBeNull();
    expect(parseFeed(feed([row('2026-12-01', 4), row('2026-12-01', 5)]))).toBeNull();
    expect(parseFeed(feed([{ ...row('2026-12-01', 4), crawlerRequests: -1 }]))).toBeNull();
    expect(parseFeed(feed([{ ...row('2026-12-01', 4), date: 'yesterday' }]))).toBeNull();
    const bad = row('2026-12-01', 4);
    bad.crawlers[0] = { ...bad.crawlers[0], kind: 'robot' as never };
    expect(parseFeed(feed([bad]))).toBeNull();
    const many = Array.from({ length: FEED_MAX_DAYS + 1 }, (_, i) =>
      row(addDays('2026-11-01', i), 3),
    );
    expect(parseFeed(feed(many))).toBeNull();
  });
});

describe('summarize and series', () => {
  const days = Array.from({ length: 30 }, (_, i) => row(addDays('2026-11-07', i), 10 + i));
  it('sums the last 7 and 30 calendar days', () => {
    const w7 = summarize(days, 7);
    expect(w7).toMatchObject({ span: 7, covered: 7, from: '2026-11-30', to: '2026-12-06' });
    expect(w7.crawlerRequests).toBe([33, 34, 35, 36, 37, 38, 39].reduce((a, b) => a + b));
    expect(w7.referredVisits).toBe(7);
    expect(w7.perVisit).toBe(Math.round((w7.crawlerRequests - 7) / 7));
    expect(w7.agentsSeen).toBe(2);
    expect(w7.top[0].token).toBe('GPTBot');
    const w30 = summarize(days, 30);
    expect(w30.covered).toBe(30);
    expect(w30.from).toBe('2026-11-07');
  });
  it('counts missing days as missing, not zero', () => {
    const gappy = [row('2026-12-01', 5), row('2026-12-06', 7)];
    expect(summarize(gappy, 7).covered).toBe(2);
    const s = series(gappy, 7);
    expect(s).toHaveLength(7);
    expect(s[0]).toEqual({ date: '2026-11-30', value: null });
    expect(s[1]).toEqual({ date: '2026-12-01', value: 5 });
    expect(s[6]).toEqual({ date: '2026-12-06', value: 7 });
  });
  it('reports no ratio without visits', () => {
    expect(summarize([row('2026-12-01', 5, { referredVisits: 0 })], 7).perVisit).toBeNull();
  });
});

describe('scripts/crawler-cost-daily.mjs', () => {
  const script = fileURLToPath(new URL('../../scripts/crawler-cost-daily.mjs', import.meta.url));
  it('prints the day as JSON', () => {
    const r = spawnSync(process.execPath, [script, '--date', '2026-10-10'], { input: fixture });
    expect(r.status).toBe(0);
    expect(JSON.parse(r.stdout.toString())).toMatchObject({ date: '2026-10-10', requests: 8 });
  });
  it('exits 1 for the wrong day and 2 without a date', () => {
    const wrong = spawnSync(process.execPath, [script, '--date', '2026-10-09'], { input: fixture });
    expect(wrong.status).toBe(1);
    expect(wrong.stdout.toString()).toBe('');
    expect(spawnSync(process.execPath, [script], { input: fixture }).status).toBe(2);
  });
});
