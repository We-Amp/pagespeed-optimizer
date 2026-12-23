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
import { PACKAGE_NGINX_BASE } from '../src/data/nginx-base-config';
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
const DOCKER_LINE = /^pagespeed_[a-z_]+ \S+;/;
// nginx rejects a second copy of these in the image's own server block.
const IN_IMAGE = /^pagespeed(_cache_path)? /;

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

  it('the nginx.conf of the Docker guide has the two lines the pages say it has', () => {
    const lines = directives(doc('installation-docker'));
    const at = lines.indexOf('pagespeed on;');
    expect(lines.slice(at, at + 2)).toEqual([
      'pagespeed on;',
      'pagespeed_cache_path /shared/cache.vol;',
    ]);
  });
});

describe('per-audit snippets', () => {
  it('the package form is one EnableFilters line', () => {
    const snippets = PSI_MPS_MAPPING.flatMap((m) => m.snippet11 ?? []);
    expect(snippets.length).toBeGreaterThan(0);
    for (const s of snippets) expect(s).toMatch(/^pagespeed EnableFilters [a-z_,]+;$/);
  });

  it('the Docker form is one added line, never one the image already has', () => {
    const snippets = PSI_MPS_MAPPING.flatMap((m) => m.snippet20 ?? []);
    expect(snippets.length).toBeGreaterThan(0);
    for (const s of snippets) {
      expect(s.split('\n')).toHaveLength(1);
      expect(s).toMatch(DOCKER_LINE);
      expect(s).not.toMatch(IN_IMAGE);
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

  it('the Docker form holds only added lines', () => {
    const snippet = buildConfigSnippet(everything, '2.0');
    expect(snippet).toContain('# Docker image (pagespeed-nginx)');
    const lines = directives(snippet);
    for (const line of lines) {
      expect(line).toMatch(DOCKER_LINE);
      expect(line).not.toMatch(IN_IMAGE);
    }
    expect(lines.some((l) => l.startsWith('pagespeed_html_max_age '))).toBe(true);
    expect(new Set(lines).size).toBe(lines.length);
  });

  it('says so when the Docker image needs no added line', () => {
    const snippet = buildConfigSnippet([item('unminified-css')], '2.0');
    expect(directives(snippet)).toEqual([]);
    expect(snippet).toContain('# Nothing to add to its nginx.conf');
  });

  it('does not call critical CSS a default of the Docker images', () => {
    const snippet = buildConfigSnippet([item('render-blocking-insight')], '2.0');
    expect(snippet).toContain('PAGESPEED_ENABLE_BROWSER_ANALYSIS=true');
    expect(snippet).toContain('/docs/browser-analysis/#sandbox');
    expect(buildConfigSnippet([item('unminified-css')], '2.0')).not.toMatch(/critical|async/);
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
