// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The home page names the audits the module covers in full, each one once. The
// list comes from the mapping; this pins what the rule leaves in, so a change
// in the mapping is seen before it changes the first claim visitors read.

import { describe, expect, it } from 'vitest';
import { PSI_HOME_AUDITS, psiAuditName } from '../src/data/psi-mps-mapping';

describe('audits named on the home page', () => {
  it('are the nine full-coverage audits, without repeats', () => {
    expect(PSI_HOME_AUDITS.every((m) => m.coverage === 'full')).toBe(true);
    const names = PSI_HOME_AUDITS.map((m) => psiAuditName(m));
    expect(new Set(names).size).toBe(names.length);
    expect(names.sort()).toEqual([
      'Defer offscreen images',
      'Efficiently encode images',
      'Eliminate render-blocking resources',
      'Image elements have explicit width and height',
      'Minify CSS',
      'Minify JavaScript',
      'Properly size images',
      'Serve images in next-gen formats',
      'Serve static assets with an efficient cache policy',
    ]);
  });
});
