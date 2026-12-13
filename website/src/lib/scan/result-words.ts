// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Two small readings of a scan report for the scan controller: the sentence
// a screen reader hears when the AI readability result arrives, and the
// csr_gap value of the ai-scan event. Whether a result is ungraded (no grade
// because the page could not be rendered reliably) and the not-measured flag
// come from airead.ts, so there is one definition of each.

import { isUngraded, NOT_MEASURED_FLAG } from './airead';

// eslint-disable-next-line @typescript-eslint/no-explicit-any
type Report = Record<string, any>;

/** The screen-reader sentence for a result that arrived. */
export function resultAnnouncement(report: Report): string {
  if (isUngraded(report)) {
    return 'AI readability result ready: no grade, the page could not be rendered reliably.';
  }
  if (report.grade == null || typeof report.score !== 'number') {
    return 'AI readability result ready: no grade for this page.';
  }
  return `AI readability result ready: grade ${report.grade}, ${report.score} out of 100.`;
}

/**
 * The csr_gap value of the ai-scan event: true when the scan found text that
 * needs JavaScript, 'not-measured' when it could not tell, false otherwise.
 */
export function csrGapValue(report: Report): boolean | typeof NOT_MEASURED_FLAG {
  const cf = report.categories?.['Content fidelity'];
  if (cf?.flag === NOT_MEASURED_FLAG || (cf && cf.score === null)) return NOT_MEASURED_FLAG;
  return cf?.flag === 'csr-gap';
}
