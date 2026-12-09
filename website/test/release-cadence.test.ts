// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// release-cadence.test.ts: the release sentence on /mod-pagespeed-still-maintained/
// is computed from VERSION_MAP, never typed in by hand.

import { describe, expect, it } from 'vitest';
import { VERSION_MAP } from '../src/data/version-map.mjs';
import {
  FIRST_RELEASE,
  FIRST_RELEASE_DATE,
  FIRST_RELEASE_MONTH,
  LATEST_RELEASE,
  LATEST_RELEASE_DATE,
  RELEASE_CADENCE_SENTENCE,
  RELEASE_COUNT,
  longDate,
  ordinal,
} from '../src/data/release-cadence.mjs';

describe('release cadence', () => {
  it('counts every row of the version map', () => {
    expect(RELEASE_COUNT).toBe(VERSION_MAP.length);
  });

  it('names the newest row, its date, the count and the oldest row', () => {
    const latest = VERSION_MAP[0];
    const first = VERSION_MAP[VERSION_MAP.length - 1];
    expect(RELEASE_CADENCE_SENTENCE).toBe(
      `The latest release is mod_pagespeed ${latest.release}, published ${longDate(latest.date)}, the ${ordinal(VERSION_MAP.length)} release since ${first.release} on ${longDate(first.date)}.`,
    );
    expect(FIRST_RELEASE_DATE).toBe(longDate(first.date));
  });

  it('exposes the newest and oldest rows for the home proof strip and the tiers', () => {
    const latest = VERSION_MAP[0];
    const first = VERSION_MAP[VERSION_MAP.length - 1];
    expect(LATEST_RELEASE).toBe(latest.release);
    expect(LATEST_RELEASE_DATE).toBe(longDate(latest.date));
    expect(FIRST_RELEASE).toBe(first.release);
    expect(FIRST_RELEASE_MONTH).toBe(longDate(first.date).replace(/^\d+ /, ''));
  });

  it('writes dates and ordinals in plain English', () => {
    expect(longDate('2026-09-17')).toBe('17 September 2026');
    expect(longDate('2026-12-05')).toBe('5 December 2026');
    expect([1, 2, 3, 4, 11, 12, 13, 14, 21, 22, 23, 101, 111].map(ordinal)).toEqual([
      '1st',
      '2nd',
      '3rd',
      '4th',
      '11th',
      '12th',
      '13th',
      '14th',
      '21st',
      '22nd',
      '23rd',
      '101st',
      '111th',
    ]);
  });
});
