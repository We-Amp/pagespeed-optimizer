// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// terms-version-sync.test.ts: /terms/ states its version twice, as the
// effective date written out and as "Version YYYY-MM-DD". The two must name the
// same day: the version is what a subscription was made under.

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, it, expect } from 'vitest';

const src = readFileSync(
  fileURLToPath(new URL('../../src/pages/terms.astro', import.meta.url)),
  'utf8',
);

describe('terms-of-service version', () => {
  it('the version stamp names the effective date', () => {
    const m = src.match(
      /Effective date: (\d{1,2} [A-Z][a-z]+ \d{4}) &middot; Version (\d{4}-\d{2}-\d{2})\b/,
    );
    expect(m, 'the effective-date line is missing or changed format').toBeTruthy();
    const written = new Date(`${m![2]}T00:00:00Z`).toLocaleDateString('en-GB', {
      day: 'numeric',
      month: 'long',
      year: 'numeric',
      timeZone: 'UTC',
    });
    expect(m![1]).toBe(written);
  });
});
