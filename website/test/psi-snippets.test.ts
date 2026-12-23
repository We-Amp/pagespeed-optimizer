// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// psi-snippets.test.ts: the nginx snippets of the audit map and of a page test.
// The nginx module from the packages and the one in the Docker images reject
// each other's directives, so a snippet may only hold lines its install type
// accepts, on top of a base block that equals the install guide.

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, expect, it } from 'vitest';
import { DOCKER_NGINX_BASE, PACKAGE_NGINX_BASE } from '../src/data/nginx-base-config';
import { PSI_MPS_MAPPING, getMappingByAuditId, psiServerFix } from '../src/data/psi-mps-mapping';
import { buildConfigSnippet, type AggregatedAudit } from '../src/lib/scan/psi';

const doc = (name: string) =>
  readFileSync(fileURLToPath(new URL(`../src/content/docs/${name}.md`, import.meta.url)), 'utf8');
const directives = (snippet: string) =>
  snippet
    .split('\n')
    .map((l) => l.trim())
    .filter((l) => l && !l.startsWith('#'));

const PACKAGE_LINE = /^pagespeed [A-Za-z]+( \S+)?;$/;
const DOCKER_LINE = /^(pagespeed on;|pagespeed_[a-z_]+ \S+;)/;

const item = (auditId: string): AggregatedAudit => ({
  mapping: getMappingByAuditId(auditId)!,
  overallSavingsMs: 0,
  overallSavingsBytes: 0,
  mobileScore: 0,
  desktopScore: 0,
});
const everything = PSI_MPS_MAPPING.map((m) => item(m.auditId));

describe('nginx base configuration', () => {
  it('the package form is the block of the getting started guide', () => {
    expect(doc('getting-started')).toContain('```nginx\n' + PACKAGE_NGINX_BASE + '\n```');
  });

  it('the Docker form is in the nginx.conf of the Docker guide', () => {
    const lines = directives(doc('installation-docker'));
    const at = lines.indexOf('pagespeed on;');
    const base = DOCKER_NGINX_BASE.split('\n');
    expect(lines.slice(at, at + base.length)).toEqual(base);
  });
});

describe('per-audit snippets', () => {
  it('the package form is one EnableFilters line', () => {
    const snippets = PSI_MPS_MAPPING.flatMap((m) => m.snippet11 ?? []);
    expect(snippets.length).toBeGreaterThan(0);
    for (const s of snippets) expect(s).toMatch(/^pagespeed EnableFilters [a-z_,]+;$/);
  });

  it('the Docker form is the base plus directives of that module', () => {
    const snippets = PSI_MPS_MAPPING.flatMap((m) => m.snippet20 ?? []);
    expect(snippets.length).toBeGreaterThan(0);
    for (const s of snippets) {
      expect(s.startsWith(DOCKER_NGINX_BASE)).toBe(true);
      for (const line of directives(s)) expect(line).toMatch(DOCKER_LINE);
    }
  });
});

describe('page test snippets', () => {
  it('the package form starts with its base and has no Docker directive', () => {
    const snippet = buildConfigSnippet(everything, '1.1');
    expect(snippet).toContain('# Package install');
    const lines = directives(snippet);
    expect(lines.slice(0, 4)).toEqual(PACKAGE_NGINX_BASE.split('\n'));
    for (const line of lines) expect(line).toMatch(PACKAGE_LINE);
  });

  it('the Docker form starts with its base and has no package directive', () => {
    const snippet = buildConfigSnippet(everything, '2.0');
    expect(snippet).toContain('# Docker image (pagespeed-nginx)');
    const lines = directives(snippet);
    expect(lines.slice(0, 2)).toEqual(DOCKER_NGINX_BASE.split('\n'));
    for (const line of lines) expect(line).toMatch(DOCKER_LINE);
    expect(lines.some((l) => l.startsWith('pagespeed_html_max_age '))).toBe(true);
  });

  it('names the worker variable only when an audit needs a transform that is off', () => {
    const variable = 'PAGESPEED_ENABLE_IMAGE_DIMENSIONS=true';
    expect(buildConfigSnippet([item('unsized-images')], '2.0')).toContain(variable);
    expect(buildConfigSnippet([item('unminified-css')], '2.0')).not.toContain(variable);
  });

  it('is empty when no flagged audit is one the product addresses', () => {
    const none = [item('unused-javascript')];
    expect(buildConfigSnippet(none, '1.1')).toBe('');
    expect(buildConfigSnippet(none, '2.0')).toBe('');
  });
});

describe('psiServerFix', () => {
  it('rates the audits that need a setting, a test or markup as partly', () => {
    const partly = PSI_MPS_MAPPING.filter(
      (m) => m.coverage === 'full' && psiServerFix(m) === 'partial',
    );
    expect(partly.map((m) => m.auditId).sort()).toEqual([
      'offscreen-images',
      'render-blocking-insight',
      'render-blocking-resources',
      'unsized-images',
      'uses-responsive-images',
    ]);
    // The table shows the reason, so every row that has one needs a caveat.
    for (const m of partly) {
      if (m.auditId !== 'render-blocking-resources') expect(m.caveats, m.auditId).toBeTruthy();
    }
  });
});
