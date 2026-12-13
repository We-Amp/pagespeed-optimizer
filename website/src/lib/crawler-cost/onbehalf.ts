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
//   fragment dropped, ";" path parameters dropped, an absolute-form target
//   reduced to its path, runs of slashes collapsed, trailing slashes dropped
//   (the root stays "/"). Targets that are not a path (such as "*" for
//   OPTIONS) are left out. Case, percent-encoding and dot segments are kept
//   as logged.
// - Repeat fetches: for one operator and one normalised path, the fetch times
//   are sorted and folded greedily: the earliest counts, every fetch less than
//   DEDUP_WINDOW_MS after it is folded into it, and the next fetch at or past
//   the window counts and starts a new window. Because the times are sorted
//   first, the result does not depend on the order of lines or files. A line
//   without a timestamp always counts. At most MAX_STORED_TIMES times are kept
//   in all; fetches past that are counted without folding.
// - At most maxPaths distinct paths are kept, chosen by a Misra-Gries summary
//   over fetches plus visits per path: when the table is full, every path's
//   weight drops by the median weight and the paths at zero are dropped. A
//   path with many requests stays; a burst of paths with one request each
//   (junk or a scan) cannot push it out. Once a path has been dropped, the
//   folded total and the per-path numbers are approximate, and the report
//   says so.
import type { OnBehalfReport, OnBehalfRow } from './types';

export const DEDUP_WINDOW_MS = 60_000;
export const TOP_PATHS = 25;
export const MAX_TRACKED_PATHS = 10_000;
/** Fetch timestamps kept for folding, across all paths and operators. */
export const MAX_STORED_TIMES = 1_000_000;
/** Longest normalised path kept as a key (UTF-16 code units); longer ones are cut. */
export const MAX_PATH_KEY = 512;
/** Longest path shown in a table cell before an ellipsis. */
export const MAX_PATH_SHOWN = 120;

/**
 * A copy of s that shares no memory with the text it was cut from. A path
 * parsed from the log is a slice of the decoded stream chunk, and V8 keeps the
 * whole chunk alive for as long as the slice lives; a key kept for the whole
 * analysis must not pin one chunk per path. Prepending a character makes a
 * new string that V8 flattens into a fresh copy before slicing it back.
 */
export function detach(s: string): string {
  return (' ' + s).slice(1);
}

/** Cuts a string to at most max code units without splitting a surrogate pair. */
export function cutSafe(s: string, max: number): string {
  if (s.length <= max) return s;
  let end = max;
  const c = s.charCodeAt(end - 1);
  if (c >= 0xd800 && c <= 0xdbff) end -= 1;
  return s.slice(0, end);
}

/** The normalised path, or null when the target is not a path at all. */
export function normalisePath(raw: string): string | null {
  let p = raw;
  const cut = p.search(/[?#]/);
  if (cut >= 0) p = p.slice(0, cut);
  const abs = /^[a-z][a-z0-9+.-]*:\/\/[^/]*/i.exec(p);
  if (abs) p = p.slice(abs[0].length) || '/';
  if (!p.startsWith('/')) return null;
  p = p.replace(/;[^/]*/g, '');
  p = p.replace(/\/{2,}/g, '/');
  if (p.length > 1 && p.endsWith('/')) p = p.replace(/\/+$/, '');
  if (p === '') p = '/';
  return cutSafe(p, MAX_PATH_KEY);
}

// C0 and C1 controls, and the bidirectional formatting characters that could
// reorder what a reader sees.
const UNSAFE_FOR_DISPLAY = /[\u0000-\u001f\u007f-\u009f؜‎‏‪-‮⁦-⁩]/g;

export function displayPath(path: string): string {
  const shown = path.replace(UNSAFE_FOR_DISPLAY, '�');
  return shown.length > MAX_PATH_SHOWN ? cutSafe(shown, MAX_PATH_SHOWN) + '…' : shown;
}

/** Greedy fold of fetch times: counts windows of DEDUP_WINDOW_MS from the earliest. */
export function foldTimes(times: readonly number[]): number {
  if (times.length === 0) return 0;
  const sorted = Float64Array.from(times).sort();
  let count = 1;
  let start = sorted[0];
  for (let i = 1; i < sorted.length; i++) {
    if (sorted[i] - start >= DEDUP_WINDOW_MS) {
      count += 1;
      start = sorted[i];
    }
  }
  return count;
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
    approximate: false,
    droppedPaths: 0,
    unfoldedFetches: 0,
  };
}

interface OperatorState {
  times: number[]; // timestamps still to fold
  counted: number; // fetches counted as they are: no timestamp, or past MAX_STORED_TIMES
}

interface PathState {
  weight: number; // Misra-Gries counter: fetches plus visits, less the drops
  rawFetches: number;
  visits: number;
  ops: Map<string, OperatorState>;
}

function foldedByOperator(s: PathState): Map<string, number> {
  const out = new Map<string, number>();
  for (const [op, o] of s.ops) out.set(op, foldTimes(o.times) + o.counted);
  return out;
}

export class OnBehalfCollector {
  private readonly paths = new Map<string, PathState>();
  private stored = 0;
  private rawFetches = 0;
  private visits = 0;
  private unfolded = 0;
  private droppedPaths = 0;
  // Folded fetches of dropped paths, per operator, so the totals keep them.
  private readonly droppedByOperator = new Map<string, number>();

  constructor(
    private readonly maxPaths: number = MAX_TRACKED_PATHS,
    private readonly maxStoredTimes: number = MAX_STORED_TIMES,
  ) {}

  private prune(): void {
    const weights = [...this.paths.values()].map((s) => s.weight).sort((x, y) => x - y);
    const median = weights[Math.floor((weights.length - 1) / 2)];
    for (const [key, s] of this.paths) {
      s.weight -= median;
      if (s.weight > 0) continue;
      for (const [op, n] of foldedByOperator(s))
        this.droppedByOperator.set(op, (this.droppedByOperator.get(op) ?? 0) + n);
      for (const o of s.ops.values()) this.stored -= o.times.length;
      this.paths.delete(key);
      this.droppedPaths += 1;
    }
  }

  private state(key: string): PathState {
    let s = this.paths.get(key);
    if (!s) {
      if (this.paths.size >= this.maxPaths) this.prune();
      s = { weight: 0, rawFetches: 0, visits: 0, ops: new Map() };
      // The operator names come from the agent table, not the log; the path
      // is the only log-derived string kept, so it is detached here.
      this.paths.set(detach(key), s);
    }
    s.weight += 1;
    return s;
  }

  addFetch(rawPath: string, operator: string, time: number | null): void {
    const key = normalisePath(rawPath);
    if (key === null) return;
    this.rawFetches += 1;
    const s = this.state(key);
    s.rawFetches += 1;
    let o = s.ops.get(operator);
    if (!o) {
      o = { times: [], counted: 0 };
      s.ops.set(operator, o);
    }
    if (time === null) {
      o.counted += 1;
    } else if (this.stored >= this.maxStoredTimes) {
      o.counted += 1;
      this.unfolded += 1;
    } else {
      o.times.push(time);
      this.stored += 1;
    }
  }

  addVisit(rawPath: string): void {
    const key = normalisePath(rawPath);
    if (key === null) return;
    this.visits += 1;
    this.state(key).visits += 1;
  }

  result(top: number = TOP_PATHS): OnBehalfReport {
    const all: OnBehalfRow[] = [];
    const ops = new Map(this.droppedByOperator);
    for (const [path, s] of this.paths) {
      const by = foldedByOperator(s);
      let fetches = 0;
      for (const [op, n] of by) {
        fetches += n;
        ops.set(op, (ops.get(op) ?? 0) + n);
      }
      all.push({
        path,
        fetches,
        rawFetches: s.rawFetches,
        byOperator: Object.fromEntries(by),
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
    const operators = [...ops]
      .map(([operator, n]) => ({ operator, fetches: n }))
      .sort((x, y) => y.fetches - x.fetches || x.operator.localeCompare(y.operator));
    return {
      rows: all.slice(0, top),
      operators,
      fetches: operators.reduce((n, o) => n + o.fetches, 0),
      rawFetches: this.rawFetches,
      visits: this.visits,
      paths: all.length,
      more: {
        paths: rest.length,
        fetches: rest.reduce((n, r) => n + r.fetches, 0),
        visits: rest.reduce((n, r) => n + r.visits, 0),
      },
      approximate: this.droppedPaths > 0 || this.unfolded > 0,
      droppedPaths: this.droppedPaths,
      unfoldedFetches: this.unfolded,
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
