// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Two small readings of a scan report for the scan controller: the sentence
// a screen reader hears when the AI readability result arrives, and the
// csr_gap value of the ai-scan event. Both handle an ungraded report: the
// scanner returns grade and score null when the page could not be rendered
// reliably (render.reliable === false, with render.reason), and marks a
// category it could not measure with score null and flag 'not-measured'.

// eslint-disable-next-line @typescript-eslint/no-explicit-any
type Report = Record<string, any>;

/** True when the report carries no grade or no score. */
export const isUngraded = (report: Report): boolean =>
  report.grade == null || typeof report.score !== 'number';

/** The screen-reader sentence for a result that arrived. */
export function resultAnnouncement(report: Report): string {
  if (!isUngraded(report)) {
    return `AI readability ready: grade ${report.grade}, ${report.score} of 100.`;
  }
  return report.render?.reliable === false
    ? 'AI readability ready: no grade, the page could not be rendered reliably.'
    : 'AI readability ready: no grade for this page.';
}

/**
 * The csr_gap value of the ai-scan event: true when the scan found text that
 * needs JavaScript, 'not-measured' when it could not tell, false otherwise.
 */
export function csrGapValue(report: Report): boolean | 'not-measured' {
  const cf = report.categories?.['Content fidelity'];
  if (cf?.flag === 'not-measured' || (cf && cf.score === null)) return 'not-measured';
  return cf?.flag === 'csr-gap';
}
