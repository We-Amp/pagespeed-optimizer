// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// One day of the crawler cost meter, reduced to aggregates that are safe to
// publish: counts per crawler name and totals, never addresses, paths, user
// agents as logged, or referrers. scripts/crawler-cost-daily.mjs builds a row
// from a day's access log; the /ai-agent-traffic/ page reads a feed of rows
// and sums the last 7 and 30 days.
import type { Aggregate, CrawlerKind } from './types';

export const FEED_SCHEMA = 1;
export const FEED_MAX_DAYS = 31;

export interface DailyCrawler {
  token: string;
  operator: string;
  kind: CrawlerKind;
  requests: number;
  bytes: number;
}

export interface DailyRow {
  date: string; // YYYY-MM-DD, UTC
  requests: number; // all parsed lines
  crawlerRequests: number;
  crawlerBytes: number;
  crawlerPageRequests: number;
  referredVisits: number;
  crawlers: DailyCrawler[]; // every crawler seen that day, requests descending
}

export interface DailyFeed {
  schema: number;
  generated: string; // ISO 8601
  sites: number;
  days: DailyRow[]; // ascending by date, at most FEED_MAX_DAYS
}

const DATE_RE = /^\d{4}-\d{2}-\d{2}$/;
const DAY_MS = 86_400_000;

export function isDate(s: unknown): s is string {
  return typeof s === 'string' && DATE_RE.test(s) && !Number.isNaN(Date.parse(`${s}T00:00:00Z`));
}

/**
 * Reduce a meter aggregate to one day's row. Throws when the log does not
 * look like one complete day of a combined log: no parsed lines, a file the
 * meter gave up on, or lines more than `slackMs` outside the day.
 */
export function dailyRow(agg: Aggregate, date: string, slackMs = 10 * 60_000): DailyRow {
  if (!isDate(date)) throw new Error(`not a date: ${date}`);
  const file = agg.files[0];
  if (!file || file.error)
    throw new Error(`the log could not be read: ${file?.error ?? 'no input'}`);
  if (file.givenUp || file.lines === 0) throw new Error('the log did not parse as an access log');
  if (file.format !== 'combined') throw new Error(`expected a combined log, got ${file.format}`);
  const start = Date.parse(`${date}T00:00:00Z`);
  if (agg.firstTime === null || agg.lastTime === null)
    throw new Error('no timestamps parsed in the log');
  if (agg.firstTime < start - slackMs || agg.lastTime >= start + DAY_MS + slackMs)
    throw new Error(
      `the log covers ${new Date(agg.firstTime).toISOString()} to ${new Date(agg.lastTime).toISOString()}, not ${date}`,
    );
  return {
    date,
    requests: agg.requests,
    crawlerRequests: agg.crawlerRequests,
    crawlerBytes: agg.crawlerBytes,
    crawlerPageRequests: agg.crawlerPageRequests,
    referredVisits: agg.referredPageRequests,
    crawlers: agg.crawlers.map((c) => ({
      token: c.token,
      operator: c.operator,
      kind: c.kind,
      requests: c.requests,
      bytes: c.bytes,
    })),
  };
}

const count = (v: unknown): v is number => typeof v === 'number' && Number.isInteger(v) && v >= 0;
const text = (v: unknown): v is string => typeof v === 'string' && v.length > 0 && v.length <= 80;
const KINDS: readonly string[] = ['training', 'search', 'fetcher', 'other'];

function parseCrawler(v: unknown): DailyCrawler | null {
  if (typeof v !== 'object' || v === null) return null;
  const c = v as Record<string, unknown>;
  if (!text(c.token) || !text(c.operator) || typeof c.kind !== 'string') return null;
  if (!KINDS.includes(c.kind) || !count(c.requests) || !count(c.bytes)) return null;
  return {
    token: c.token,
    operator: c.operator,
    kind: c.kind as CrawlerKind,
    requests: c.requests,
    bytes: c.bytes,
  };
}

function parseRow(v: unknown): DailyRow | null {
  if (typeof v !== 'object' || v === null) return null;
  const r = v as Record<string, unknown>;
  if (!isDate(r.date)) return null;
  for (const k of [
    'requests',
    'crawlerRequests',
    'crawlerBytes',
    'crawlerPageRequests',
    'referredVisits',
  ])
    if (!count(r[k])) return null;
  if (!Array.isArray(r.crawlers)) return null;
  const crawlers: DailyCrawler[] = [];
  for (const c of r.crawlers) {
    const p = parseCrawler(c);
    if (!p) return null;
    crawlers.push(p);
  }
  return {
    date: r.date,
    requests: r.requests as number,
    crawlerRequests: r.crawlerRequests as number,
    crawlerBytes: r.crawlerBytes as number,
    crawlerPageRequests: r.crawlerPageRequests as number,
    referredVisits: r.referredVisits as number,
    crawlers,
  };
}

/** Validate a fetched feed. Returns null for anything that is not a usable feed. */
export function parseFeed(v: unknown): DailyFeed | null {
  if (typeof v !== 'object' || v === null) return null;
  const f = v as Record<string, unknown>;
  if (f.schema !== FEED_SCHEMA || typeof f.generated !== 'string' || !count(f.sites)) return null;
  if (!Array.isArray(f.days) || f.days.length === 0 || f.days.length > FEED_MAX_DAYS) return null;
  const days: DailyRow[] = [];
  for (const d of f.days) {
    const r = parseRow(d);
    if (!r) return null;
    days.push(r);
  }
  days.sort((a, b) => a.date.localeCompare(b.date));
  for (let i = 1; i < days.length; i++) if (days[i].date === days[i - 1].date) return null;
  return { schema: FEED_SCHEMA, generated: f.generated, sites: f.sites, days };
}

export interface WindowCrawler {
  token: string;
  operator: string;
  requests: number;
  bytes: number;
}

export interface WindowSummary {
  span: number; // calendar days asked for
  covered: number; // days in the window that have a row
  from: string;
  to: string;
  crawlerRequests: number;
  crawlerBytes: number;
  crawlerPageRequests: number;
  referredVisits: number;
  perVisit: number | null; // crawler page requests per referred visit; null with no visits
  agentsSeen: number;
  top: WindowCrawler[]; // requests descending, then token
}

export function addDays(date: string, n: number): string {
  return new Date(Date.parse(`${date}T00:00:00Z`) + n * DAY_MS).toISOString().slice(0, 10);
}

/** Sum the `span` calendar days ending on the feed's last day. */
export function summarize(days: DailyRow[], span: number, topN = 5): WindowSummary {
  if (days.length === 0) throw new Error('no days');
  const to = days[days.length - 1].date;
  const from = addDays(to, -(span - 1));
  const inside = days.filter((d) => d.date >= from && d.date <= to);
  const byToken = new Map<string, WindowCrawler>();
  const sum = { crawlerRequests: 0, crawlerBytes: 0, crawlerPageRequests: 0, referredVisits: 0 };
  for (const d of inside) {
    sum.crawlerRequests += d.crawlerRequests;
    sum.crawlerBytes += d.crawlerBytes;
    sum.crawlerPageRequests += d.crawlerPageRequests;
    sum.referredVisits += d.referredVisits;
    for (const c of d.crawlers) {
      const w = byToken.get(c.token) ?? {
        token: c.token,
        operator: c.operator,
        requests: 0,
        bytes: 0,
      };
      w.requests += c.requests;
      w.bytes += c.bytes;
      byToken.set(c.token, w);
    }
  }
  const all = [...byToken.values()].sort(
    (a, b) => b.requests - a.requests || a.token.localeCompare(b.token),
  );
  return {
    span,
    covered: inside.length,
    from,
    to,
    ...sum,
    perVisit:
      sum.referredVisits > 0 ? Math.round(sum.crawlerPageRequests / sum.referredVisits) : null,
    agentsSeen: all.length,
    top: all.slice(0, topN),
  };
}

/** The `span` calendar days ending on the last row, with null for a day without data. */
export function series(
  days: DailyRow[],
  span: number,
): Array<{ date: string; value: number | null }> {
  const to = days[days.length - 1].date;
  const byDate = new Map(days.map((d) => [d.date, d.crawlerRequests]));
  const out: Array<{ date: string; value: number | null }> = [];
  for (let i = span - 1; i >= 0; i--) {
    const date = addDays(to, -i);
    out.push({ date, value: byDate.get(date) ?? null });
  }
  return out;
}
