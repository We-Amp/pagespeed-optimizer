// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// terms-support-targets.test.ts: the first-response targets on /terms/ are
// contract text for support subscriptions already sold. No other page sells or
// describes them any more, so the wording is pinned here, letter for letter:
// it changes only together with a new terms version.

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, it, expect } from 'vitest';

const TERMS_SRC = fileURLToPath(new URL('../../src/pages/terms.astro', import.meta.url));

const TARGETS = [
  'Standard support: First response within 2 business days. ',
  'Priority support: First response next business day; severity 1 (production down) within 8 business hours. ',
  'Enterprise: Severity 1 (production down) within 4 business hours; other severities per agreement.',
  'Response targets are first-response times. Support runs on CET business days, and business hours are CET.',
];

describe('/terms/ keeps the response targets of the subscriptions already sold', () => {
  const src = readFileSync(TERMS_SRC, 'utf8');

  it('states every target word for word', () => {
    for (const target of TARGETS) expect(src).toContain(`'${target}'`);
  });

  it('renders them in the "How support works" paragraph', () => {
    const start = src.indexOf('How support works.');
    expect(start).toBeGreaterThan(-1);
    const paragraph = src.slice(start, src.indexOf('</p>', start));
    expect(paragraph).toMatch(/\{SUPPORT_TARGETS\}\s+\{RESPONSE_TARGETS_LINE\}/);
  });
});
