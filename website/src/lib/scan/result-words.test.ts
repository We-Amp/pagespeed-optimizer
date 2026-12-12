// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
import { describe, expect, it } from 'vitest';
import full from '../../../tests/fixtures/scan/report-full.json';
import { csrGapValue, isUngraded, resultAnnouncement } from './result-words';

// The shape the scanner returns when the page could not be rendered
// reliably: no grade, no score, Content fidelity not measured.
const ungraded = {
  grade: null,
  score: null,
  render: { reliable: false, reason: 'navigation-timeout' },
  categories: {
    'Content fidelity': {
      score: null,
      max: 30,
      measured: false,
      flag: 'not-measured',
      verdict: 'Not measured: the page could not be rendered reliably.',
    },
    'Token efficiency': { score: 8, max: 20 },
  },
};

describe('resultAnnouncement', () => {
  it('reads the grade and score of a graded report', () => {
    const r = full.report;
    expect(resultAnnouncement(r)).toBe(
      `AI readability ready: grade ${r.grade}, ${r.score} of 100.`,
    );
  });

  it('never says "null" for an ungraded report', () => {
    const text = resultAnnouncement(ungraded);
    expect(text).toBe('AI readability ready: no grade, the page could not be rendered reliably.');
    expect(text).not.toMatch(/null|undefined|of 100/);
    expect(isUngraded(ungraded)).toBe(true);
  });

  it('has a plain sentence for an ungraded report without a render reason', () => {
    expect(resultAnnouncement({ grade: null, score: null })).toBe(
      'AI readability ready: no grade for this page.',
    );
  });
});

describe('csrGapValue', () => {
  it('sends not-measured distinctly, not as no gap', () => {
    expect(csrGapValue(ungraded)).toBe('not-measured');
  });

  it('keeps true for a gap and false for none', () => {
    expect(csrGapValue({ categories: { 'Content fidelity': { score: 6, flag: 'csr-gap' } } })).toBe(
      true,
    );
    expect(csrGapValue({ categories: { 'Content fidelity': { score: 30 } } })).toBe(false);
    expect(csrGapValue({})).toBe(false);
  });
});
