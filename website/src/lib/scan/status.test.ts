// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, expect, it } from 'vitest';
import {
  CHECKING,
  NOT_MEASURED,
  NO_GRADE,
  READABLE_HEADLINE,
  UNRELIABLE_LINE,
  aireadHeadline,
  aireadStatus,
  healthLine,
  riskStatus,
  speedStatus,
} from './status';

const fixture = (name: string) =>
  JSON.parse(
    readFileSync(
      fileURLToPath(new URL(`../../../tests/fixtures/scan/report-${name}.json`, import.meta.url)),
      'utf8',
    ),
  ).report;

describe('speedStatus', () => {
  it('buckets on the mobile score', () => {
    expect(speedStatus(90, 40)).toMatchObject({ state: 'good', word: 'Good' });
    expect(speedStatus(89, 99).state).toBe('needs-work');
    expect(speedStatus(50, 99).state).toBe('needs-work');
    expect(speedStatus(49, 99)).toMatchObject({ state: 'poor', word: 'Poor' });
  });
  it('falls back to desktop and reports what it has', () => {
    expect(speedStatus(null, 95)).toMatchObject({ state: 'good', value: 'Mobile — · Desktop 95' });
    expect(speedStatus(72, 91).value).toBe('Mobile 72 · Desktop 91');
    expect(speedStatus(null, 40)).toMatchObject({ state: 'poor', value: 'Mobile — · Desktop 40' });
    expect(speedStatus(undefined, 50).state).toBe('needs-work');
    expect(speedStatus(null, null)).toEqual(NOT_MEASURED);
  });
});

describe('aireadStatus', () => {
  it('maps grades', () => {
    expect(aireadStatus({ grade: 'B', score: 81 })).toMatchObject({
      state: 'good',
      value: 'Grade B · 81/100',
    });
    expect(aireadStatus({ grade: 'C', score: 64 }).state).toBe('needs-work');
    expect(aireadStatus({ grade: 'F', score: 10 }).state).toBe('poor');
    expect(aireadStatus(null)).toEqual(NOT_MEASURED);
  });
});

describe('riskStatus', () => {
  it('counts flagged lenses among the measured ones', () => {
    const r = riskStatus({
      preConsentLeak: { status: 'ok', verdict: 'leaks' },
      scriptInventory: { status: 'ok', verdict: 'clean' },
      seoDefects: { status: 'ok', verdict: 'unknown' },
      responseExposure: { status: 'blocked' },
    });
    expect(r).toMatchObject({
      state: 'flagged',
      word: '1 flagged',
      value: '1 check needs attention',
    });
  });
  it('is clean when nothing is flagged and not measured when nothing is measured', () => {
    expect(riskStatus({ scriptInventory: { status: 'ok', verdict: 'clean' } }).state).toBe('clean');
    expect(riskStatus({ scriptInventory: { status: 'error' } })).toEqual(NOT_MEASURED);
  });
});

describe('riskStatus: k and n', () => {
  const ok = (verdict: string) => ({ status: 'ok', verdict });
  it('shrinks k when a lens is disabled or missing', () => {
    const r = riskStatus({
      preConsentLeak: ok('clean'),
      scriptInventory: { status: 'disabled', verdict: 'unknown' },
      seoDefects: ok('attention'),
    });
    expect(r.value).toBe('1 check needs attention');
  });
  it('excludes a verdict of unknown, a missing verdict and non-ok statuses from k', () => {
    const r = riskStatus({
      preConsentLeak: ok('unknown'),
      scriptInventory: { status: 'ok' },
      seoDefects: { status: 'blocked', verdict: 'attention' },
      responseExposure: ok('attention'),
    });
    expect(r).toMatchObject({
      state: 'flagged',
      word: '1 flagged',
      value: '1 check needs attention',
    });
  });
  it('is not measured when every lens is blocked, errored, disabled or unknown', () => {
    expect(
      riskStatus({
        preConsentLeak: { status: 'blocked', verdict: 'unknown' },
        scriptInventory: { status: 'error', reason: 'x' },
        seoDefects: { status: 'disabled', verdict: 'unknown' },
        responseExposure: ok('unknown'),
      }),
    ).toEqual(NOT_MEASURED);
    expect(riskStatus({})).toEqual(NOT_MEASURED);
  });
  it('counts n across all four lenses', () => {
    const r = riskStatus({
      preConsentLeak: ok('leaks'),
      scriptInventory: ok('attention'),
      seoDefects: ok('attention'),
      responseExposure: ok('clean'),
    });
    expect(r).toMatchObject({ word: '3 flagged', value: '3 checks need attention' });
  });
  it('treats a leaks verdict only as flagged for the pre-consent lens', () => {
    expect(riskStatus({ scriptInventory: ok('leaks') }).state).toBe('clean');
  });
});

describe('healthLine', () => {
  const good = speedStatus(95, 95);
  const poor = speedStatus(20, 20);
  it('counts pending areas while checking', () => {
    expect(healthLine([CHECKING, good, CHECKING])).toBe('Checking 2 of 3 areas…');
  });
  it('summarises attention among measured areas', () => {
    expect(healthLine([good, good, good])).toBe('None of the 3 areas checked needs attention.');
    expect(healthLine([poor, good, NOT_MEASURED])).toBe('1 of 2 areas checked needs attention.');
    expect(healthLine([poor, NOT_MEASURED, NOT_MEASURED])).toBe(
      'The one area checked needs attention.',
    );
    expect(healthLine([poor, poor, good])).toBe('2 of 3 areas checked need attention.');
    expect(healthLine([poor, poor, NOT_MEASURED])).toBe('2 of 2 areas checked need attention.');
    expect(healthLine([poor, good, good])).toBe('1 of 3 areas checked needs attention.');
    expect(healthLine([poor, poor, poor])).toBe('3 of 3 areas checked need attention.');
    expect(healthLine([NOT_MEASURED, NOT_MEASURED, NOT_MEASURED])).toBe(
      'We could not check this page.',
    );
  });

  it('counts the next steps instead when the result has any', () => {
    expect(healthLine([good, good, good], 1)).toBe(
      '1 thing to improve. Start with the step below.',
    );
    expect(healthLine([poor, good, good], 3)).toBe(
      '3 things to improve. Start with the steps below.',
    );
    expect(healthLine([poor, poor, NOT_MEASURED], 5)).toBe(
      '5 things to improve. Start with the steps below.',
    );
    // More qualify than are listed: the line says which ones are shown.
    expect(healthLine([poor, good, good], 4, { shown: 3 })).toBe(
      '4 things to improve. The first three are below.',
    );
    expect(healthLine([poor, good, good], 3, { shown: 3 })).toBe(
      '3 things to improve. Start with the steps below.',
    );
    // A page the scan could read next to nothing of gets no count.
    expect(healthLine([poor, poor, NOT_MEASURED], 2, { shown: 2, unreadable: true })).toBe(
      'We could read almost nothing on this page.',
    );
    expect(healthLine([CHECKING, poor, poor], 2, { unreadable: true })).toBe(
      'Checking 1 of 3 areas…',
    );
    // Never "nothing needs attention" above a list of steps.
    expect(healthLine([good, good, good], 2)).not.toMatch(/needs attention|need attention/);
    // Without steps the sentence about the areas stays.
    expect(healthLine([good, good, good], 0)).toBe('None of the 3 areas checked needs attention.');
    // While a result is on its way the line still says so.
    expect(healthLine([CHECKING, good, good], 2)).toBe('Checking 1 of 3 areas…');
  });

  it('says so first when AI crawlers can read the page', () => {
    const readable = aireadStatus(fixture('clean'));
    expect(healthLine([good, readable, good], 0)).toBe(
      `${READABLE_HEADLINE} Nothing else needs attention.`,
    );
    expect(healthLine([poor, readable, good], 0)).toBe(
      `${READABLE_HEADLINE} See the other panels for what they flagged.`,
    );
    expect(healthLine([poor, readable, good], 1)).toBe(
      `${READABLE_HEADLINE} 1 thing to improve: the step below.`,
    );
    expect(healthLine([poor, readable, good], 2)).toBe(
      `${READABLE_HEADLINE} 2 things to improve, in the steps below.`,
    );
    expect(healthLine([poor, readable, good], 4, { shown: 3 })).toBe(
      `${READABLE_HEADLINE} 4 things to improve; the first three are below.`,
    );
    // A page whose text needs JavaScript gets no such line.
    expect(healthLine([good, aireadStatus(fixture('full')), good], 1)).not.toContain(
      READABLE_HEADLINE,
    );
  });

  it('states no finding when the scan doubts its render', () => {
    const unsure = aireadStatus(fixture('blocked'));
    expect(healthLine([poor, unsure, NOT_MEASURED], 2)).toBe(UNRELIABLE_LINE);
    expect(healthLine([poor, unsure, NOT_MEASURED], 2, { unreadable: true })).toBe(UNRELIABLE_LINE);
    expect(healthLine([CHECKING, unsure, NOT_MEASURED], 2)).toBe('Checking 1 of 3 areas…');
  });
});

describe('aireadStatus grades and gaps', () => {
  // A result without a content reading falls back to the letter, in the same word set.
  it.each([
    ['A', 'good', 'Readable'],
    ['B', 'good', 'Mostly readable'],
    ['C', 'needs-work', 'Partly readable'],
    ['D', 'poor', 'Mostly hidden'],
    ['F', 'poor', 'Not readable'],
  ])('grade %s is %s', (grade, state, word) => {
    expect(aireadStatus({ grade, score: 50 })).toMatchObject({ state, word });
  });
  // With a content reading the word follows the finding, not the letter.
  it.each([
    ['full', 'poor', 'Mostly hidden', 'hidden'],
    ['clean', 'good', 'Readable', 'readable'],
    ['blocked', 'needs-work', 'Unclear', 'unreliable'],
    ['sample-static', 'good', 'Readable', 'readable'],
  ])('the %s report is %s (%s)', (name, state, word, gate) => {
    expect(aireadStatus(fixture(name))).toMatchObject({ state, word, gate });
  });
  it('never calls a page readable when most of its text needs JavaScript, whatever the grade', () => {
    const r = fixture('full');
    expect(aireadStatus({ ...r, grade: 'B', score: 70 })).toMatchObject({
      state: 'poor',
      word: 'Mostly hidden',
    });
  });
  it('is not measured without a grade or a score', () => {
    expect(aireadStatus({ score: 50 })).toEqual(NOT_MEASURED);
    expect(aireadStatus({ grade: 'A' })).toEqual(NOT_MEASURED);
    expect(aireadStatus({})).toEqual(NOT_MEASURED);
  });
});

describe('the newer report shape', () => {
  it('marks an ungraded result Unclear with no grade and no score', () => {
    const t = aireadStatus(fixture('ungraded'));
    expect(t).toMatchObject({ state: 'needs-work', word: 'Unclear', value: NO_GRADE });
    expect(t.value).not.toMatch(/null|NaN|Grade/);
  });
  it('puts the render reason in the headline, with the plain line as the default', () => {
    const poor = speedStatus(20, 20);
    expect(healthLine([poor, aireadStatus(fixture('ungraded')), NOT_MEASURED], 2)).toBe(
      'We could not render this page reliably: HTTP 403; title "Access Denied".',
    );
    const noReason = fixture('ungraded');
    noReason.render.reason = '';
    expect(healthLine([poor, aireadStatus(noReason), NOT_MEASURED], 2)).toBe(UNRELIABLE_LINE);
    // A reason that only says the render failed is not repeated.
    const failed = fixture('ungraded');
    failed.render.reason = 'the render failed (render timeout)';
    expect(healthLine([poor, aireadStatus(failed), NOT_MEASURED], 2)).toBe(UNRELIABLE_LINE);
    // An older result has no reason to give.
    expect(healthLine([poor, aireadStatus(fixture('blocked')), NOT_MEASURED], 2)).toBe(
      UNRELIABLE_LINE,
    );
  });
  it('grades a newer result with a reliable render as before', () => {
    expect(aireadStatus(fixture('summary'))).toMatchObject({ value: 'Grade C · 64/100' });
  });
});

describe('aireadHeadline', () => {
  it('speaks only about the AI readability result', () => {
    expect(aireadHeadline(CHECKING)).toBe('Checking this page…');
    expect(aireadHeadline(NOT_MEASURED)).toBe('We could not check this page for AI readability.');
    expect(aireadHeadline({ state: 'good', word: 'Readable', value: '', gate: 'readable' })).toBe(
      'AI crawlers can read this page.',
    );
    expect(
      aireadHeadline({ state: 'poor', word: 'Mostly hidden', value: '' }, 2, { shown: 2 }),
    ).toBe('2 things to improve. Start with the steps below.');
  });

  it('points a tool page at the full result, not at steps it does not show', () => {
    const poor = { state: 'poor', word: 'Mostly hidden', value: '' } as const;
    expect(aireadHeadline(poor, 2, { shown: 2, fullResult: true })).toBe(
      '2 things to improve. The full result is below.',
    );
    expect(aireadHeadline(poor, 1, { fullResult: true })).toBe(
      '1 thing to improve. The full result is below.',
    );
  });
});
