// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// release-cadence.mjs: the release-cadence facts the "is it still maintained"
// page, the home proof strip and the support tiers state, computed from the
// version map so they move with every release.
// The newest row of VERSION_MAP is the current release; the oldest is 2.1.0,
// the first release of the converged product. test/release-cadence.test.ts
// pins the sentence to VERSION_MAP.

import { VERSION_MAP } from './version-map.mjs';

/** @param {string} iso a YYYY-MM-DD date */
export function longDate(iso) {
  return new Date(`${iso}T00:00:00Z`).toLocaleDateString('en-GB', {
    day: 'numeric',
    month: 'long',
    year: 'numeric',
    timeZone: 'UTC',
  });
}

/** @param {number} n */
export function ordinal(n) {
  const mod100 = n % 100;
  if (mod100 >= 11 && mod100 <= 13) return `${n}th`;
  const suffix = { 1: 'st', 2: 'nd', 3: 'rd' }[n % 10] ?? 'th';
  return `${n}${suffix}`;
}

const latest = VERSION_MAP[0];
const first = VERSION_MAP[VERSION_MAP.length - 1];

/** The current release ("2.11.0") and its date, written out ("5 December 2026"). */
export const LATEST_RELEASE = latest.release;
export const LATEST_RELEASE_DATE = longDate(latest.date);
/** The first converged release ("2.1.0") and its month ("September 2026"). */
export const FIRST_RELEASE = first.release;
export const FIRST_RELEASE_MONTH = new Date(`${first.date}T00:00:00Z`).toLocaleDateString('en-GB', {
  month: 'long',
  year: 'numeric',
  timeZone: 'UTC',
});
/** Number of releases from the first converged release up to the current one. */
export const RELEASE_COUNT = VERSION_MAP.length;
/** Date of the first converged release, written out ("17 September 2026"). */
export const FIRST_RELEASE_DATE = longDate(first.date);

/**
 * "The latest release is mod_pagespeed 2.11.0, published 5 December 2026,
 * the 14th release since 2.1.0 on 17 September 2026."
 */
export const RELEASE_CADENCE_SENTENCE = `The latest release is mod_pagespeed ${latest.release}, published ${longDate(latest.date)}, the ${ordinal(RELEASE_COUNT)} release since ${first.release} on ${FIRST_RELEASE_DATE}.`;
