// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// psi-filter-audits.test.ts: the filter -> Lighthouse audit index behind the
// "Lighthouse audits this filter addresses" block on /docs/filters/<name>/
// (src/data/psi-filter-audits.ts) agrees with the audit map it is built from
// (src/data/psi-mps-mapping.ts), and its list of hub rows agrees with the
// rows /pagespeed-insights/ renders.

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, it, expect } from 'vitest';
import { PSI_MPS_MAPPING, type AuditMapping } from '../src/data/psi-mps-mapping';
import {
  auditsByFilter,
  auditsForFilter,
  auditHubHref,
  PSI_HUB_ROW_AUDIT_IDS,
} from '../src/data/psi-filter-audits';
import { loadFilterTopics } from '../src/lib/filter-topics.mjs';

const index = auditsByFilter();

describe('auditsByFilter', () => {
  it('gives every filter an audit names the audit, with its coverage', () => {
    for (const m of PSI_MPS_MAPPING) {
      if (m.coverage === 'none') continue;
      for (const f of m.filters) {
        const hit = (index.get(f) ?? []).find((a) => a.auditId === m.auditId);
        expect(hit, `${f} -> ${m.auditId}`).toBeDefined();
        expect(hit!.coverage).toBe(m.coverage);
        expect(hit!.others).toEqual([...new Set(m.filters)].filter((x) => x !== f));
      }
    }
  });

  it('claims nothing the map does not', () => {
    for (const [filter, audits] of index) {
      for (const a of audits) {
        const m = PSI_MPS_MAPPING.find((x) => x.auditId === a.auditId)!;
        expect(m.filters, `${filter} -> ${a.auditId}`).toContain(filter);
        expect(a.coverage).not.toBe('none');
      }
    }
  });

  it('leaves out audits with coverage none, even when they list a filter', () => {
    const fake: AuditMapping[] = [
      {
        auditId: 'a-none',
        auditTitle: 'Nothing',
        coverage: 'none',
        filters: ['f1'],
        confidence: 'high',
        explanation: '',
        availableIn: ['1.1'],
      },
    ];
    expect(auditsByFilter(fake).size).toBe(0);
  });

  it('lists each audit once per filter, full coverage before partial', () => {
    const fake: AuditMapping[] = [
      {
        auditId: 'p',
        auditTitle: 'Partial one',
        coverage: 'partial',
        filters: ['f1', 'f1'],
        confidence: 'high',
        explanation: '',
        availableIn: ['1.1'],
      },
      {
        auditId: 'x',
        auditTitle: 'Full one (legacy)',
        coverage: 'full',
        filters: ['f1', 'f2'],
        confidence: 'high',
        explanation: '',
        availableIn: ['1.1'],
      },
    ];
    const f1 = auditsByFilter(fake).get('f1')!;
    expect(f1.map((a) => a.auditId)).toEqual(['x', 'p']);
    expect(f1[0]).toMatchObject({ title: 'Full one', legacy: true, others: ['f2'] });
    expect(f1[1]).toMatchObject({ title: 'Partial one', legacy: false, others: [] });
    for (const audits of index.values()) {
      const ids = audits.map((a) => a.auditId);
      expect(new Set(ids).size).toBe(ids.length);
    }
  });

  it('renders nothing for a filter the map does not name', () => {
    expect(auditsForFilter('no_such_filter')).toEqual([]);
    const named = new Set(PSI_MPS_MAPPING.flatMap((m) => m.filters));
    const quiet = loadFilterTopics().filter((t) => !named.has(t.name));
    expect(quiet.length).toBeGreaterThan(0);
    for (const t of quiet) expect(auditsForFilter(t.name), t.name).toEqual([]);
  });

  it('names only filters that have a topic page', () => {
    const topics = new Set(loadFilterTopics().map((t) => t.name));
    for (const name of index.keys()) expect(topics.has(name), name).toBe(true);
  });
});

describe('auditHubHref', () => {
  it('links hub rows by their audit id and every other audit to the hub', () => {
    expect(auditHubHref('render-blocking-insight')).toBe(
      '/pagespeed-insights/#render-blocking-insight',
    );
    expect(auditHubHref('total-blocking-time')).toBe('/pagespeed-insights/');
  });

  it('lists exactly the audits /pagespeed-insights/ renders as table rows', () => {
    const src = readFileSync(
      fileURLToPath(new URL('../src/pages/pagespeed-insights.astro', import.meta.url)),
      'utf8',
    );
    const block = src.match(/const featuredAuditIds = \[([\s\S]*?)\];/);
    expect(block, 'featuredAuditIds in pagespeed-insights.astro').not.toBeNull();
    const ids = [...block![1].matchAll(/'([a-z0-9-]+)'/g)].map((m) => m[1]);
    expect([...PSI_HUB_ROW_AUDIT_IDS]).toEqual(ids);
    for (const id of ids)
      expect(
        PSI_MPS_MAPPING.some((m) => m.auditId === id),
        id,
      ).toBe(true);
  });
});
