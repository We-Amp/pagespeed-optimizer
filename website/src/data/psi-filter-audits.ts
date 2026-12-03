// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * The audit map read the other way round: for one filter, the PageSpeed
 * Insights (Lighthouse) audits it addresses. Derived from PSI_MPS_MAPPING
 * alone, so a filter topic page (/docs/filters/<name>/) never claims an
 * audit the map does not. Audits with coverage `none` are left out.
 */

import { PSI_MPS_MAPPING, type AuditMapping } from './psi-mps-mapping';

export interface FilterAudit {
  /** Lighthouse audit id, as in the map. */
  auditId: string;
  /** The audit's name without the map's "(legacy)" marker. */
  title: string;
  /** The map marks the audit as one older Lighthouse versions report. */
  legacy: boolean;
  coverage: 'full' | 'partial';
  /** The other filters the map lists for the same audit, in map order. */
  others: string[];
}

/**
 * The audits /pagespeed-insights/ shows as rows of its audit table (its
 * `featuredAuditIds`; test/psi-filter-audits.test.ts keeps the two lists
 * equal). Only these get a row anchor there; every other audit links to the
 * top of that page.
 */
export const PSI_HUB_ROW_AUDIT_IDS: readonly string[] = [
  'render-blocking-insight',
  'modern-image-formats',
  'uses-responsive-images',
  'uses-optimized-images',
  'cache-insight',
  'largest-contentful-paint',
  'total-byte-weight',
  'unminified-css',
  'unminified-javascript',
  'unsized-images',
  'cumulative-layout-shift',
  'offscreen-images',
  'unused-css-rules',
];

const LEGACY_SUFFIX = /\s*\(legacy\)$/;

/** Filter name to the audits it addresses: full coverage first, then partial, map order within. */
export function auditsByFilter(
  mapping: readonly AuditMapping[] = PSI_MPS_MAPPING,
): Map<string, FilterAudit[]> {
  const out = new Map<string, FilterAudit[]>();
  for (const coverage of ['full', 'partial'] as const) {
    for (const m of mapping) {
      if (m.coverage !== coverage) continue;
      const filters = [...new Set(m.filters)];
      for (const name of filters) {
        const list = out.get(name) ?? [];
        if (list.some((a) => a.auditId === m.auditId)) continue;
        list.push({
          auditId: m.auditId,
          title: m.auditTitle.replace(LEGACY_SUFFIX, ''),
          legacy: LEGACY_SUFFIX.test(m.auditTitle),
          coverage,
          others: filters.filter((f) => f !== name),
        });
        out.set(name, list);
      }
    }
  }
  return out;
}

const BY_FILTER = auditsByFilter();

/** The audits one filter addresses; empty when the map names it for none. */
export function auditsForFilter(name: string): FilterAudit[] {
  return BY_FILTER.get(name) ?? [];
}

/** Where an audit is explained: its row on /pagespeed-insights/, or the page itself. */
export function auditHubHref(auditId: string): string {
  return PSI_HUB_ROW_AUDIT_IDS.includes(auditId)
    ? `/pagespeed-insights/#${auditId}`
    : '/pagespeed-insights/';
}
