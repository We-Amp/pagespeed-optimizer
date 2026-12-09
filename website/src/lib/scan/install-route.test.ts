// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { INSTALL_ROUTES, installRouteFor, serverFromToken } from './install-route';

const fixture = (name: string) =>
  JSON.parse(
    readFileSync(
      new URL(`../../../tests/fixtures/scan/report-${name}.json`, import.meta.url),
      'utf8',
    ),
  ).report;

const evidence = (...ids: string[]) => ({
  platform: {
    status: 'ok',
    kind: 'unknown',
    originControl: 'unknown',
    evidence: ids.map((id) => ({ signal: 'header', id })),
  },
});
const tells = (...t: Array<[string, string]>) => ({
  responseExposure: { tells: t.map(([product, source]) => ({ product, source, version: null })) },
});
const route = (report: unknown) => installRouteFor(report as Record<string, unknown>).id;

describe('installRouteFor', () => {
  it('routes by the platform lens server evidence id', () => {
    expect(route(evidence('server-nginx'))).toBe('nginx');
    expect(route(evidence('server-apache'))).toBe('apache');
    expect(route(evidence('server-iis'))).toBe('iis');
    expect(route(evidence('SERVER-NGINX'))).toBe('nginx');
    expect(route(evidence('asset-host-x', 'server-apache'))).toBe('apache');
  });

  it('keeps the download button for servers it has no page for', () => {
    for (const id of ['server-litespeed', 'server-caddy', 'server-envoy', 'server-pepyaka']) {
      expect(route(evidence(id))).toBe('download');
    }
  });

  it('reads the server tells and the delivery token when the platform lens has none', () => {
    expect(route(tells(['nginx', 'server']))).toBe('nginx');
    expect(route(tells(['microsoft-iis', 'server']))).toBe('iis');
    expect(route({ responseExposure: { delivery: { cdn: null, server: 'Apache' } } })).toBe(
      'apache',
    );
    expect(route({ seoDefects: { delivery: { cdn: 'fastly', server: 'nginx' } } })).toBe('nginx');
    // A CDN in front names only itself.
    expect(route({ seoDefects: { delivery: { cdn: 'cloudflare', server: 'cloudflare' } } })).toBe(
      'download',
    );
    // A tell that came from another header is not a server.
    expect(route(tells(['apache', 'x-powered-by']))).toBe('download');
  });

  it('takes ASP.NET headers as IIS, after any server signal', () => {
    expect(route(tells(['asp.net', 'x-powered-by'], ['asp.net', 'x-aspnet-version']))).toBe('iis');
    expect(route(tells(['asp.net-mvc', 'x-aspnetmvc-version']))).toBe('iis');
    expect(route(tells(['ASP.NET', 'x-powered-by']))).toBe('iis');
    // Only the scanner's whole tokens count, never a prefix.
    expect(route(tells(['asp.net.example.com', 'x-powered-by']))).toBe('download');
    expect(route(tells(['asp.netcore', 'x-powered-by']))).toBe('download');
    expect(route({ ...tells(['asp.net', 'x-powered-by']), ...evidence('server-nginx') })).toBe(
      'nginx',
    );
  });

  it('sends a WordPress site to the WordPress page, whatever server it runs on', () => {
    expect(
      route({
        ...evidence('server-nginx'),
        ...tells(['nginx', 'server'], ['wordpress', 'meta-generator']),
      }),
    ).toBe('wordpress');
  });

  it("keeps the download button on a hosted platform: its server is not the owner's", () => {
    expect(route({ ...evidence('server-nginx'), platform: { originControl: 'none' } })).toBe(
      'download',
    );
    expect(
      route({
        ...tells(['nginx', 'server']),
        platform: { id: 'shopify-hydrogen', originControl: 'limited' },
      }),
    ).toBe('download');
    expect(
      route({
        ...tells(['wordpress', 'meta-generator']),
        platform: { id: 'wordpress-com', originControl: 'none' },
      }),
    ).toBe('download');
  });

  it('falls back to the download page on anything it cannot read', () => {
    for (const r of [
      null,
      undefined,
      {},
      { platform: null },
      { platform: { evidence: 'server-nginx' } },
      { platform: { evidence: [null, 5, { id: 7 }] } },
      { responseExposure: { tells: [{ product: null, source: 'server' }] } },
      evidence('server-'),
    ]) {
      expect(route(r)).toBe('download');
    }
  });

  it('routes the fixtures', () => {
    expect(route(fixture('full'))).toBe('apache');
    expect(route(fixture('hosted'))).toBe('download');
  });

  it('labels each button like the destination page and says why it goes there', () => {
    expect(INSTALL_ROUTES.nginx).toEqual({
      id: 'nginx',
      href: '/nginx/#install',
      label: 'Install the nginx module',
      reason: 'Your site answers as nginx, so this goes to the nginx install steps.',
    });
    expect(INSTALL_ROUTES.apache.label).toBe('Install the Apache module');
    expect(INSTALL_ROUTES.iis.label).toBe('Install on IIS');
    expect(INSTALL_ROUTES.iis.reason).toBe(
      'Your site answers as IIS, so this goes to the IIS install steps.',
    );
    expect(INSTALL_ROUTES.wordpress.label).toBe('Install the WordPress plugin');
    expect(INSTALL_ROUTES.wordpress.reason).toBe(
      'Your page carries a WordPress generator tag, so this goes to the WordPress plugin steps.',
    );
    expect(INSTALL_ROUTES.download).toMatchObject({ href: '/download/#install', reason: '' });
    for (const r of Object.values(INSTALL_ROUTES)) {
      expect(r.label.split(/\s+/).length).toBeLessThanOrEqual(5);
      if (r.id !== 'download') expect(r.reason).not.toBe('');
    }
  });
});

describe('serverFromToken', () => {
  it('matches by substring, case-insensitively, and never on a bare letter run', () => {
    expect(serverFromToken('nginx/1.27.0')).toBe('nginx');
    expect(serverFromToken('Apache/2.4.62 (Debian)')).toBe('apache');
    expect(serverFromToken('Microsoft-IIS/10.0')).toBe('iis');
    expect(serverFromToken('IIS')).toBe('iis');
    expect(serverFromToken('openresty')).toBe(null);
    expect(serverFromToken('LiteSpeed')).toBe(null);
    expect(serverFromToken('Kestrel')).toBe(null);
    expect(serverFromToken('hiissy')).toBe(null);
    expect(serverFromToken(42)).toBe(null);
  });
});
