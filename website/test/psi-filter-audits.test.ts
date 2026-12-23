// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// psi-filter-audits.test.ts: the filter -> Lighthouse audit index behind the
// "Lighthouse audits this filter addresses" block on /docs/filters/<name>/
// (src/data/psi-filter-audits.ts) agrees with the audit map it is built from
// (src/data/psi-mps-mapping.ts), and its list of hub rows agrees with the
// rows /pagespeed-insights/ renders.

import { existsSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, it, expect } from 'vitest';
import {
  PSI_MPS_MAPPING,
  PSI_HUB_ROW_AUDIT_IDS,
  getMappingByAuditId,
  psiHubAnchor,
  psiHubHref,
  type AuditMapping,
  psiServerFix,
} from '../src/data/psi-mps-mapping';
import { auditsByFilter, auditsForFilter } from '../src/data/psi-filter-audits';
import { loadFilterTopics } from '../src/lib/filter-topics.mjs';

const index = auditsByFilter();
// Entries an insight names as its earlier audit ID: the hub shows one row for
// both, and the index folds the earlier entry into the insight.
const foldedInto = new Map(
  PSI_MPS_MAPPING.filter((m) => m.earlierAuditId).map((m) => [m.earlierAuditId!, m]),
);
// The ids /pagespeed-insights/ gives its table rows, from the same data.
const hubIds = new Set(PSI_HUB_ROW_AUDIT_IDS.map((id) => psiHubAnchor(getMappingByAuditId(id)!)));

describe('auditsByFilter', () => {
  it('gives every filter an audit names the audit, with its coverage', () => {
    for (const m of PSI_MPS_MAPPING) {
      if (m.coverage === 'none') continue;
      const insight = foldedInto.get(m.auditId);
      for (const f of m.filters) {
        if (insight) {
          // Folded: the filter gets the insight instead, at least as covered.
          const hit = (index.get(f) ?? []).find((a) => a.auditId === insight.auditId);
          expect(hit, `${f} -> ${insight.auditId} (for ${m.auditId})`).toBeDefined();
          expect((index.get(f) ?? []).some((a) => a.auditId === m.auditId)).toBe(false);
          if (psiServerFix(m) === 'full') expect(hit!.coverage).toBe('full');
          continue;
        }
        const hit = (index.get(f) ?? []).find((a) => a.auditId === m.auditId);
        expect(hit, `${f} -> ${m.auditId}`).toBeDefined();
        expect(hit!.coverage).toBe(psiServerFix(m));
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
    expect(f1[0]).toMatchObject({ name: 'Full one', others: ['f2'] });
    expect(f1[1]).toMatchObject({ name: 'Partial one', others: [] });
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

describe('links to /pagespeed-insights/', () => {
  it('uses the hub row anchor for hub rows and the bare page otherwise', () => {
    expect(psiHubHref('render-blocking-insight')).toBe(
      '/pagespeed-insights/#render-blocking-resources',
    );
    expect(psiHubHref('modern-image-formats')).toBe('/pagespeed-insights/#modern-image-formats');
    expect(psiHubHref('total-blocking-time')).toBe('/pagespeed-insights/');
  });

  it('emits only fragments the hub renders as row ids', () => {
    let withFragment = 0;
    for (const audits of index.values()) {
      for (const a of audits) {
        const [path, frag] = a.href.split('#');
        expect(path).toBe('/pagespeed-insights/');
        if (frag === undefined) continue;
        withFragment++;
        expect(hubIds.has(frag), `${a.auditId} -> #${frag}`).toBe(true);
      }
    }
    expect(withFragment).toBeGreaterThan(0);
  });

  it('the hub builds its rows and their ids from the shared list and anchor rule', () => {
    const src = readFileSync(
      fileURLToPath(new URL('../src/pages/pagespeed-insights.astro', import.meta.url)),
      'utf8',
    );
    expect(src).toMatch(/const featuredAuditIds = PSI_HUB_ROW_AUDIT_IDS;/);
    expect(src).toMatch(/const anchorFor = psiHubAnchor;/);
    expect(src).toMatch(/<tr id=\{anchorFor\(m\)\}/);
  });

  const DIST = fileURLToPath(new URL('../dist/client', import.meta.url));
  it.skipIf(!existsSync(`${DIST}/pagespeed-insights/index.html`))(
    'every built filter page links only to ids the built hub has (after a build)',
    () => {
      const hub = readFileSync(`${DIST}/pagespeed-insights/index.html`, 'utf8');
      const ids = new Set([...hub.matchAll(/\sid="([^"]+)"/g)].map((m) => m[1]));
      for (const id of hubIds) expect(ids.has(id), `hub id ${id}`).toBe(true);
      let checked = 0;
      for (const name of index.keys()) {
        const html = readFileSync(`${DIST}/docs/filters/${name}/index.html`, 'utf8');
        for (const m of html.matchAll(/href="\/pagespeed-insights\/#([^"]+)"/g)) {
          expect(ids.has(m[1]), `${name} -> #${m[1]}`).toBe(true);
          checked++;
        }
      }
      expect(checked).toBeGreaterThan(0);
    },
  );
});
