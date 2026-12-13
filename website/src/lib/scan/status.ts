// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Pure tile-status rules for the scan summary strip. A tile always carries a
// status word (never colour alone) and one value line.

import {
  aireadGate,
  GATE_WORD,
  GRADE_WORD,
  isUngraded,
  renderReason,
  type AireadGate,
} from './airead';

export type TileState = 'checking' | 'good' | 'needs-work' | 'poor' | 'clean' | 'flagged' | 'none';

export interface TileStatus {
  state: TileState;
  /** The status word shown on the tile. */
  word: string;
  /** The single value line; empty while checking or not measured. */
  value: string;
  /** On the AI readability tile: which verdict applies, when the result says. */
  gate?: AireadGate;
  /** On the AI readability tile: why the scan doubts its render, from the report. */
  reason?: string;
}

export const CHECKING: TileStatus = { state: 'checking', word: 'Checking…', value: '' };
export const NOT_MEASURED: TileStatus = { state: 'none', word: 'Not measured', value: '' };

// Mobile score decides (PSI convention); desktop when mobile is missing.
export function speedStatus(
  mobile: number | null | undefined,
  desktop: number | null | undefined,
): TileStatus {
  const m = typeof mobile === 'number' ? mobile : null;
  const d = typeof desktop === 'number' ? desktop : null;
  const basis = m ?? d;
  if (basis === null) return NOT_MEASURED;
  const state: TileState = basis >= 90 ? 'good' : basis >= 50 ? 'needs-work' : 'poor';
  const word = state === 'good' ? 'Good' : state === 'needs-work' ? 'Needs work' : 'Poor';
  const part = (label: string, v: number | null) => `${label} ${v === null ? '—' : v}`;
  return { state, word, value: `${part('Mobile', m)} · ${part('Desktop', d)}` };
}

interface ReportLike {
  grade?: string | null;
  score?: number | null;
  [lens: string]: unknown;
}

/** The tile value on a result without a grade. */
export const NO_GRADE = 'No grade';

export function aireadStatus(report: ReportLike | null | undefined): TileStatus {
  // A page the scan could not render reliably has rows but no grade.
  if (report && isUngraded(report as Parameters<typeof isUngraded>[0])) {
    const reason = renderReason(report as Parameters<typeof renderReason>[0]);
    return {
      state: GATE_STATE.unreliable,
      word: GATE_WORD.unreliable,
      value: NO_GRADE,
      gate: 'unreliable',
      ...(reason ? { reason } : {}),
    };
  }
  const grade = report?.grade;
  if (!report || typeof grade !== 'string' || typeof report.score !== 'number') {
    return NOT_MEASURED;
  }
  const value = `Grade ${grade} · ${report.score}/100`;
  // The word and the state come from the two things the page is about, so a
  // page whose text a crawler cannot get is never called readable whatever its
  // score. A result without a content reading falls back to the letter.
  const gate = aireadGate(report as Parameters<typeof aireadGate>[0]);
  if (gate) {
    const reason =
      gate === 'unreliable' ? renderReason(report as Parameters<typeof renderReason>[0]) : '';
    return {
      state: GATE_STATE[gate],
      word: GATE_WORD[gate],
      value,
      gate,
      ...(reason ? { reason } : {}),
    };
  }
  const state: TileState =
    grade === 'A' || grade === 'B' ? 'good' : grade === 'C' ? 'needs-work' : 'poor';
  return { state, word: GRADE_WORD[grade] ?? grade, value };
}

const GATE_STATE: Record<AireadGate, TileState> = {
  unreliable: 'needs-work',
  thin: 'poor',
  hidden: 'poor',
  partly: 'needs-work',
  blocked: 'needs-work',
  readable: 'good',
};

// The four Risk & SEO lenses, in panel order, and the verdict that counts as
// flagged for each.
export const RISK_LENSES = [
  { key: 'preConsentLeak', flagged: 'leaks' },
  { key: 'scriptInventory', flagged: 'attention' },
  { key: 'seoDefects', flagged: 'attention' },
  { key: 'responseExposure', flagged: 'attention' },
] as const;

interface LensLike {
  status?: string;
  verdict?: string;
}

/** A lens counts toward k only when it ran (status ok) and reached a verdict. */
export function lensMeasured(v: LensLike | null | undefined): boolean {
  return !!v && v.status === 'ok' && typeof v.verdict === 'string' && v.verdict !== 'unknown';
}

export function riskStatus(report: ReportLike | null | undefined): TileStatus {
  if (!report) return NOT_MEASURED;
  let k = 0;
  let n = 0;
  for (const lens of RISK_LENSES) {
    const v = report[lens.key] as LensLike | null | undefined;
    if (!lensMeasured(v)) continue;
    k += 1;
    if (v!.verdict === lens.flagged) n += 1;
  }
  if (k === 0) return NOT_MEASURED;
  return {
    state: n === 0 ? 'clean' : 'flagged',
    word: n === 0 ? 'Nothing flagged' : `${n} flagged`,
    value:
      n === 0
        ? `0 of ${k} checks flagged`
        : n === 1
          ? '1 check needs attention'
          : `${n} checks need attention`,
  };
}

const NEEDS_ATTENTION: ReadonlySet<TileState> = new Set(['needs-work', 'poor', 'flagged']);

export const UNREADABLE_LINE = 'We could read almost nothing on this page.';
/** The scan doubts its own render: no count or finding is stated from it. */
export const UNRELIABLE_LINE = 'We could not render this page reliably.';
/** The same, with the scan's own reason (plain text, shown through textContent). */
export function unreliableLine(reason: string): string {
  const r = reason.trim().replace(/[.;:,\s]+$/, '');
  // A reason that only says the render failed would repeat the line.
  return r && !/^the render failed\b/i.test(r)
    ? `We could not render this page reliably: ${r}.`
    : UNRELIABLE_LINE;
}
/** The answer to the page's question, when the result supports it. */
export const READABLE_HEADLINE = 'AI crawlers can read this page.';
const COUNT: Record<number, string> = { 1: 'one', 2: 'two', 3: 'three' };

/**
 * The line above the tiles. `improve` is how many next steps the result has:
 * with any, the line counts them and points at the list, so it never says
 * nothing needs attention above a list of things to do.
 */
export function healthLine(
  statuses: readonly TileStatus[],
  improve = 0,
  opts: { shown?: number; unreadable?: boolean } = {},
): string {
  const pending = statuses.filter((s) => s.state === 'checking').length;
  if (pending > 0) return `Checking ${pending} of 3 areas…`;
  // The scan doubts its render: whatever it measured may describe a block page.
  const unsure = statuses.find((s) => s.gate === 'unreliable');
  if (unsure) return unsure.reason ? unreliableLine(unsure.reason) : UNRELIABLE_LINE;
  // The scan read next to nothing: a count of things to improve would be about an empty page.
  if (opts.unreadable) return UNREADABLE_LINE;
  // A good result says so first; the count of steps follows it.
  const good = statuses.some((s) => s.gate === 'readable');
  if (good) {
    if (improve === 1) return `${READABLE_HEADLINE} 1 thing to improve: the step below.`;
    if (improve > 1 && improve > (opts.shown ?? improve)) {
      return `${READABLE_HEADLINE} ${improve} things to improve; the first ${COUNT[opts.shown ?? 0] ?? opts.shown} are below.`;
    }
    if (improve > 1)
      return `${READABLE_HEADLINE} ${improve} things to improve, in the steps below.`;
  }
  if (improve === 1) return '1 thing to improve. Start with the step below.';
  if (improve > 1 && improve > (opts.shown ?? improve)) {
    return `${improve} things to improve. The first ${COUNT[opts.shown ?? 0] ?? opts.shown} are below.`;
  }
  if (improve > 1) return `${improve} things to improve. Start with the steps below.`;
  const measured = statuses.filter((s) => s.state !== 'none');
  if (measured.length === 0) return 'We could not check this page.';
  const n = measured.filter((s) => NEEDS_ATTENTION.has(s.state)).length;
  if (good) {
    return n === 0
      ? `${READABLE_HEADLINE} Nothing else needs attention.`
      : `${READABLE_HEADLINE} See the other panels for what they flagged.`;
  }
  if (n === 0) {
    return measured.length === 1
      ? 'The one area checked needs no attention.'
      : `None of the ${measured.length} areas checked needs attention.`;
  }
  if (measured.length === 1) return 'The one area checked needs attention.';
  const k = measured.length;
  if (n === 1) return `1 of ${k} areas checked needs attention.`;
  return `${n} of ${k} areas checked need attention.`;
}

/**
 * The line above the result on the pages that answer one question (the AI
 * readability checker and its tool pages). It speaks about that result only;
 * Speed and Risk & SEO are secondary rows there and never change it.
 */
export function aireadHeadline(
  ai: TileStatus,
  improve = 0,
  opts: { shown?: number; unreadable?: boolean; fullResult?: boolean } = {},
): string {
  if (ai.state === 'checking') return 'Checking this page…';
  if (ai.state === 'none') return 'We could not check this page for AI readability.';
  if (improve === 0 && ai.gate === 'readable') return READABLE_HEADLINE;
  // A tool page keeps its next steps in the full result, not above it.
  if (opts.fullResult && improve > 0 && ai.gate !== 'unreliable' && !opts.unreadable) {
    const count = improve === 1 ? '1 thing to improve.' : `${improve} things to improve.`;
    return `${ai.gate === 'readable' ? `${READABLE_HEADLINE} ` : ''}${count} The full result is below.`;
  }
  return healthLine([ai], improve, opts);
}
