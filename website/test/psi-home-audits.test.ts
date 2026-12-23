// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The home page names the audits the server fixes by itself, each one once. The
// list comes from the mapping; this pins what the rule leaves in, so a change
// in the mapping is seen before it changes the first claim visitors read.

import { describe, expect, it } from 'vitest';
import { PSI_HOME_AUDITS, psiAuditName, psiServerFix } from '../src/data/psi-mps-mapping';

describe('audits named on the home page', () => {
  it('are the five the hub marks "Auto-fix", without repeats', () => {
    expect(PSI_HOME_AUDITS.every((m) => psiServerFix(m) === 'full')).toBe(true);
    const names = PSI_HOME_AUDITS.map((m) => psiAuditName(m));
    expect(new Set(names).size).toBe(names.length);
    expect(names.sort()).toEqual([
      'Efficiently encode images',
      'Minify CSS',
      'Minify JavaScript',
      'Serve images in next-gen formats',
      'Serve static assets with an efficient cache policy',
    ]);
  });
});
