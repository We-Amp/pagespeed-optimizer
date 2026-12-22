// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import type { StatsResponse } from '@pagespeed/api-client';

export interface ServeSavingsSummary {
  /** Sum of origin bytes across all content types (uncompressed). */
  originalBytes: number;
  /** Sum of served (optimized) bytes across all content types (uncompressed). */
  optimizedBytes: number;
  /** Bandwidth saved, clamped to >= 0. Never negative in the headline. */
  savedBytes: number;
  /** Reduction percent, clamped to >= 0 and rounded. */
  savedPercent: number;
  /** Total serve hits across all content types. */
  hits: number;
  /**
   * True when served bytes exceed origin bytes (optimized > original), e.g.
   * when critical-CSS inlining trades payload bytes for render latency. The
   * headline clamps to 0, but callers can surface this honestly instead of
   * implying perfect savings.
   */
  hasRegression: boolean;
}

const EMPTY: ServeSavingsSummary = {
  originalBytes: 0,
  optimizedBytes: 0,
  savedBytes: 0,
  savedPercent: 0,
  hits: 0,
  hasRegression: false,
};

/**
 * Summarize serve-time bandwidth savings from the shared-mmap counters.
 *
 * Net savings is sum(original) - sum(optimized) across content types. Because
 * some optimizations (notably critical-CSS inlining) deliberately add bytes to
 * the served HTML, this delta can go slightly negative. The headline figures
 * (`savedBytes`, `savedPercent`) are clamped to >= 0 so the console never shows
 * a negative "bandwidth saved", matching the Savings page; `hasRegression`
 * preserves the honest signal.
 */
export function summarizeServeSavings(
  ss: StatsResponse['serve_savings'] | undefined,
): ServeSavingsSummary {
  if (!ss) return EMPTY;

  const entries = [ss.html, ss.css, ss.js, ss.image];
  let originalBytes = 0;
  let optimizedBytes = 0;
  let hits = 0;
  for (const e of entries) {
    if (!e) continue;
    originalBytes += e.original_bytes ?? 0;
    optimizedBytes += e.optimized_bytes ?? 0;
    hits += e.hits ?? 0;
  }

  const delta = originalBytes - optimizedBytes;
  const savedBytes = Math.max(0, delta);
  const savedPercent =
    originalBytes > 0 ? Math.max(0, Math.round((delta / originalBytes) * 100)) : 0;

  return {
    originalBytes,
    optimizedBytes,
    savedBytes,
    savedPercent,
    hits,
    hasRegression: optimizedBytes > originalBytes,
  };
}

/** The largest time a JavaScript Date can hold (epoch ms). */
const MAX_DATE_MS = 8.64e15;

function validTime(v: unknown): v is number {
  return typeof v === 'number' && v > 0 && v <= MAX_DATE_MS;
}

function age(ms: number): string {
  const minutes = Math.floor(ms / 60_000);
  if (minutes < 1) return 'just now';
  if (minutes < 60) return `${minutes} min ago`;
  const hours = Math.floor(minutes / 60);
  if (hours < 24) return `${hours} h ago`;
  return `${Math.floor(hours / 24)} d ago`;
}

function localMinute(ms: number): string {
  const d = new Date(ms);
  const pad = (n: number) => String(n).padStart(2, '0');
  return (
    `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ` +
    `${pad(d.getHours())}:${pad(d.getMinutes())}`
  );
}

/**
 * Since when the serve savings count, in local time: "since 2026-12-15 07:41
 * (8 d ago)". An optimizer before 2.14 reports no `counters_since_ms` and
 * starts these counters again with every start, so there it is "since the
 * optimizer started", with that time when it is known.
 */
export function serveSavingsSince(
  stats:
    | Pick<StatsResponse, 'counters_since_ms' | 'started_at_ms'>
    | null
    | undefined,
  now: number = Date.now(),
): string {
  const since = stats?.counters_since_ms;
  if (validTime(since)) {
    return `since ${localMinute(since)} (${age(now - since)})`;
  }
  const started = stats?.started_at_ms;
  if (validTime(started)) {
    return `since the optimizer started, ${localMinute(started)} (${age(now - started)})`;
  }
  return 'since the optimizer started';
}
