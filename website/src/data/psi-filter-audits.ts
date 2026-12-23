// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * The audit map read the other way round: for one filter, the PageSpeed
 * Insights (Lighthouse) audits it addresses. Derived from PSI_MPS_MAPPING
 * alone, so a filter topic page (/docs/filters/<name>/) never claims an
 * audit the map does not. Audits with coverage `none` are left out. Names and
 * links follow /pagespeed-insights/ through the helpers both pages import.
 */

import {
  PSI_MPS_MAPPING,
  psiAuditName,
  psiHubHref,
  psiLighthouse13Name,
  psiServerFix,
  type AuditMapping,
} from './psi-mps-mapping';

export interface FilterAudit {
  /** Lighthouse audit id, as in the map. */
  auditId: string;
  /** The name the hub shows for the audit. */
  name: string;
  /** The Lighthouse 13 name, where the hub shows one. */
  lighthouse13Name?: string;
  /** Lighthouse 13 removed the audit with no insight replacing it. */
  removedInLighthouse13: boolean;
  /** The audit's row on /pagespeed-insights/, or that page. */
  href: string;
  coverage: 'full' | 'partial';
  /** The other filters the map lists for the same audit, in map order. */
  others: string[];
}

/**
 * Filter name to the audits it addresses: full coverage first, then partial,
 * map order within. An entry for an earlier audit ID that an insight entry
 * names as its `earlierAuditId` is folded into that insight (the hub shows
 * one row for both), so a page does not list the same audit twice.
 */
export function auditsByFilter(
  mapping: readonly AuditMapping[] = PSI_MPS_MAPPING,
): Map<string, FilterAudit[]> {
  const folded = new Set(mapping.map((m) => m.earlierAuditId).filter(Boolean));
  const out = new Map<string, FilterAudit[]>();
  for (const coverage of ['full', 'partial'] as const) {
    for (const m of mapping) {
      if (psiServerFix(m) !== coverage || folded.has(m.auditId)) continue;
      const filters = [...new Set(m.filters)];
      for (const name of filters) {
        const list = out.get(name) ?? [];
        if (list.some((a) => a.auditId === m.auditId)) continue;
        list.push({
          auditId: m.auditId,
          name: psiAuditName(m),
          lighthouse13Name: psiLighthouse13Name(m),
          removedInLighthouse13: !!m.removedInLighthouse13,
          href: psiHubHref(m.auditId),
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
