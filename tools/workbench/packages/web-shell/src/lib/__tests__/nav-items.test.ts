// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { describe, it, expect } from 'vitest';
import { navItems } from '../nav-items';

describe('navItems (left-nav config)', () => {
  it('does not expose nav entries for incomplete or removed console views', () => {
    // Logs exists as a route but is hidden from the left nav until its UX is
    // finalized. Waterfall and Visual Diff were removed.
    const hiddenLabels = ['Waterfall', 'Visual Diff', 'Logs'];
    const hiddenHrefs = ['/waterfall', '/diff', '/logs'];

    for (const label of hiddenLabels) {
      expect(
        navItems.find((item) => item.label === label),
        `nav entry "${label}" must not appear in the left nav`,
      ).toBeUndefined();
    }
    for (const href of hiddenHrefs) {
      expect(
        navItems.find((item) => item.href === href),
        `nav entry with href "${href}" must not appear in the left nav`,
      ).toBeUndefined();
    }
  });

  it('does not expose a License entry', () => {
    // The console has no license management view: the product is Apache-2.0 licensed
    // and the worker exposes no license endpoints. Guard against a stale
    // nav entry pointing at a route that no longer exists.
    expect(navItems.find((item) => item.label === 'License')).toBeUndefined();
    expect(navItems.find((item) => item.href === '/license')).toBeUndefined();
  });

  it('still exposes the core console entries', () => {
    const labels = navItems.map((item) => item.label);
    expect(labels).toContain('Dashboard');
    expect(labels).toContain('Configuration');
    expect(labels).toContain('URLs');
    expect(labels).toContain('Metrics');
    expect(labels).toContain('About');
  });
});
