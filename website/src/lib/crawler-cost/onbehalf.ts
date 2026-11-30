// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// "Pages fetched on a person's behalf": which pages the fetcher-kind agents
// (an assistant fetching a page live to answer someone) asked for, by
// operator, next to the visits AI assistants sent to the same pages. The
// Aggregator feeds this from the classification it already does; nothing here
// parses or classifies. Paths are kept for the page to show and never go into
// the copied summary or an analytics event.
//
// Rules, also stated on the page:
// - A path is normalised before it is counted or shown: query string and
//   fragment dropped, an absolute-form target reduced to its path, runs of
//   slashes collapsed, trailing slashes dropped (the root stays "/").
// - Repeat fetches: for one operator and one normalised path, a fetch within
//   DEDUP_WINDOW_MS of the last counted fetch is folded into it. The window is
//   anchored on the counted fetch and measured in both directions, so rotated
//   files dropped in any order give the same answer for well-separated
//   fetches. A line without a timestamp always counts.
// - At most maxPaths distinct paths are tracked so memory stays bounded on any
//   log; fetches and visits on further new paths are counted in the totals only
//   (and those fetches are not folded).
import type { OnBehalfReport, OnBehalfRow } from './types';

export const DEDUP_WINDOW_MS = 60_000;
export const TOP_PATHS = 25;
export const MAX_TRACKED_PATHS = 10_000;
/** Longest normalised path kept as a key; longer ones are cut. */
export const MAX_PATH_KEY = 512;
/** Longest path shown in a table cell before an ellipsis. */
export const MAX_PATH_SHOWN = 120;

export function normalisePath(raw: string): string {
  let p = raw;
  const cut = p.search(/[?#]/);
  if (cut >= 0) p = p.slice(0, cut);
  const abs = /^[a-z][a-z0-9+.-]*:\/\/[^/]*/i.exec(p);
  if (abs) p = p.slice(abs[0].length);
  p = p.replace(/\/{2,}/g, '/');
  if (p.length > 1 && p.endsWith('/')) p = p.replace(/\/+$/, '');
  if (p === '') p = '/';
  return p.length > MAX_PATH_KEY ? p.slice(0, MAX_PATH_KEY) : p;
}

export function displayPath(path: string): string {
  return path.length > MAX_PATH_SHOWN ? path.slice(0, MAX_PATH_SHOWN) + '…' : path;
}

export function emptyOnBehalf(): OnBehalfReport {
  return {
    rows: [],
    operators: [],
    fetches: 0,
    rawFetches: 0,
    visits: 0,
    paths: 0,
    more: { paths: 0, fetches: 0, visits: 0 },
    untracked: { fetches: 0, visits: 0 },
  };
}

interface PathState {
  fetches: number;
  rawFetches: number;
  visits: number;
  byOperator: Map<string, number>;
  // Per operator: time of the last counted fetch (the window's anchor).
  anchors: Map<string, number>;
}

export class OnBehalfCollector {
  private readonly paths = new Map<string, PathState>();
  private readonly ops = new Map<string, number>();
  private untrackedFetches = 0;
  private untrackedVisits = 0;
  private rawFetches = 0;
  private visits = 0;

  constructor(private readonly maxPaths: number = MAX_TRACKED_PATHS) {}

  private state(rawPath: string): PathState | null {
    const key = normalisePath(rawPath);
    let s = this.paths.get(key);
    if (!s) {
      if (this.paths.size >= this.maxPaths) return null;
      s = { fetches: 0, rawFetches: 0, visits: 0, byOperator: new Map(), anchors: new Map() };
      this.paths.set(key, s);
    }
    return s;
  }

  addFetch(rawPath: string, operator: string, time: number | null): void {
    this.rawFetches += 1;
    const s = this.state(rawPath);
    if (!s) {
      this.untrackedFetches += 1;
      this.ops.set(operator, (this.ops.get(operator) ?? 0) + 1);
      return;
    }
    s.rawFetches += 1;
    if (time !== null) {
      const anchor = s.anchors.get(operator);
      if (anchor !== undefined && Math.abs(time - anchor) < DEDUP_WINDOW_MS) return;
      s.anchors.set(operator, time);
    }
    s.fetches += 1;
    s.byOperator.set(operator, (s.byOperator.get(operator) ?? 0) + 1);
    this.ops.set(operator, (this.ops.get(operator) ?? 0) + 1);
  }

  addVisit(rawPath: string): void {
    this.visits += 1;
    const s = this.state(rawPath);
    if (!s) this.untrackedVisits += 1;
    else s.visits += 1;
  }

  result(top: number = TOP_PATHS): OnBehalfReport {
    const all: OnBehalfRow[] = [];
    let fetches = this.untrackedFetches;
    for (const [path, s] of this.paths) {
      fetches += s.fetches;
      all.push({
        path,
        fetches: s.fetches,
        rawFetches: s.rawFetches,
        byOperator: Object.fromEntries(s.byOperator),
        visits: s.visits,
      });
    }
    all.sort(
      (x, y) =>
        y.fetches - x.fetches ||
        y.visits - x.visits ||
        (x.path < y.path ? -1 : x.path > y.path ? 1 : 0),
    );
    const rest = all.slice(top);
    return {
      rows: all.slice(0, top),
      operators: [...this.ops]
        .map(([operator, n]) => ({ operator, fetches: n }))
        .sort((x, y) => y.fetches - x.fetches || x.operator.localeCompare(y.operator)),
      fetches,
      rawFetches: this.rawFetches,
      visits: this.visits,
      paths: all.length,
      more: {
        paths: rest.length,
        fetches: rest.reduce((n, r) => n + r.fetches, 0),
        visits: rest.reduce((n, r) => n + r.visits, 0),
      },
      untracked: { fetches: this.untrackedFetches, visits: this.untrackedVisits },
    };
  }
}

export interface OnBehalfTableRow {
  path: string;
  cells: number[]; // folded fetches per column operator
  other: number; // folded fetches by operators without a column
  fetches: number;
  visits: number;
}

/** Shapes the report for the page: the busiest operators get a column each. */
export function onBehalfTable(
  report: OnBehalfReport,
  maxColumns = 5,
): { columns: string[]; other: boolean; rows: OnBehalfTableRow[] } {
  const columns = report.operators.slice(0, maxColumns).map((o) => o.operator);
  const other = report.operators.length > maxColumns;
  const rows = report.rows.map((r) => {
    const cells = columns.map((op) => r.byOperator[op] ?? 0);
    const inColumns = cells.reduce((n, v) => n + v, 0);
    return {
      path: r.path,
      cells,
      other: r.fetches - inColumns,
      fetches: r.fetches,
      visits: r.visits,
    };
  });
  return { columns, other, rows };
}
