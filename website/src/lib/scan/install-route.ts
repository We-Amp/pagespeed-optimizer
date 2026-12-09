// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Where the install button under a scan result goes. The scanner reports the
// web server it saw in three places: the platform lens's evidence ids
// (`server-nginx`, `server-apache`, `server-iis`, ...; only when no hosted
// platform was named), the response lens's version tells (`{ product:
// 'nginx', source: 'server' }`, a WordPress generator tag, an ASP.NET header)
// and the `delivery.server` token of the response and SEO lenses. Every
// value is matched case-insensitively and by substring, and anything that is
// not clearly nginx, Apache, IIS or WordPress keeps the generic download
// button. Pure.

export type InstallRouteId = 'nginx' | 'apache' | 'iis' | 'wordpress' | 'download';

export interface InstallRoute {
  id: InstallRouteId;
  href: string;
  /** The button label: the same words as the destination page's own install button. */
  label: string;
  /** Why the button goes there; empty for the generic download button. */
  reason: string;
}

const answersAs = (name: string) =>
  `Your site answers as ${name}, so this goes to the ${name} install steps.`;

export const INSTALL_ROUTES: Readonly<Record<InstallRouteId, InstallRoute>> = Object.freeze({
  nginx: {
    id: 'nginx',
    href: '/nginx/#install',
    label: 'Install the nginx module',
    reason: answersAs('nginx'),
  },
  apache: {
    id: 'apache',
    href: '/apache/#install',
    label: 'Install the Apache module',
    reason: answersAs('Apache'),
  },
  iis: { id: 'iis', href: '/iis/#install', label: 'Install on IIS', reason: answersAs('IIS') },
  wordpress: {
    id: 'wordpress',
    href: '/wordpress/#install',
    label: 'Install the WordPress plugin',
    reason:
      'Your page carries a WordPress generator tag, so this goes to the WordPress plugin steps.',
  },
  download: { id: 'download', href: '/download/#install', label: 'Download & run', reason: '' },
});

type Report = Record<string, unknown> | null | undefined;
type Server = 'nginx' | 'apache' | 'iis';

const str = (v: unknown): string => (typeof v === 'string' ? v.trim().toLowerCase() : '');
const obj = (v: unknown): Record<string, unknown> | null =>
  v && typeof v === 'object' && !Array.isArray(v) ? (v as Record<string, unknown>) : null;
const list = (v: unknown): Record<string, unknown>[] =>
  Array.isArray(v) ? v.map(obj).filter((x): x is Record<string, unknown> => x !== null) : [];

/** nginx, Apache or IIS by name; null for anything else (LiteSpeed, Caddy, a CDN). */
export function serverFromToken(value: unknown): Server | null {
  const v = str(value);
  if (!v) return null;
  if (v.includes('nginx')) return 'nginx';
  if (v.includes('apache')) return 'apache';
  if (v.includes('microsoft-iis') || /(^|[^a-z])iis([^a-z]|$)/.test(v)) return 'iis';
  return null;
}

// The scanner's fixed product tokens for the ASP.NET headers (X-Powered-By,
// X-AspNet-Version, X-AspNetMvc-Version). Matched whole, never as a prefix.
const ASPNET_PRODUCTS: ReadonlySet<string> = new Set(['asp.net', 'asp.net-mvc']);

function tellsOf(report: Report): Record<string, unknown>[] {
  return list(obj(report?.responseExposure)?.tells);
}

function isWordPress(report: Report): boolean {
  return tellsOf(report).some((t) => str(t.product).includes('wordpress'));
}

function serverOf(report: Report): Server | null {
  // 1. The platform lens: an evidence id `server-<name>`.
  for (const e of list(obj(report?.platform)?.evidence)) {
    const id = str(e.id);
    if (id.startsWith('server-')) {
      const s = serverFromToken(id.slice('server-'.length));
      if (s) return s;
    }
  }
  // 2. The response lens's version tells read from the `server` header.
  for (const t of tellsOf(report)) {
    if (str(t.source) !== 'server') continue;
    const s = serverFromToken(t.product);
    if (s) return s;
  }
  // 3. The delivery token of the response and SEO lenses.
  for (const lens of [report?.responseExposure, report?.seoDefects]) {
    const s = serverFromToken(obj(obj(lens)?.delivery)?.server);
    if (s) return s;
  }
  // 4. ASP.NET headers: IIS sends them; nothing else on the list does.
  if (tellsOf(report).some((t) => ASPNET_PRODUCTS.has(str(t.product)))) return 'iis';
  return null;
}

/** The install button for this result: by WordPress first, then by web server. */
export function installRouteFor(report: Report): InstallRoute {
  if (!report || typeof report !== 'object') return INSTALL_ROUTES.download;
  // On a hosted platform the server header is the platform's, not the owner's.
  const control = str(obj(report.platform)?.originControl);
  if (control === 'none' || control === 'limited') return INSTALL_ROUTES.download;
  if (isWordPress(report)) return INSTALL_ROUTES.wordpress;
  const server = serverOf(report);
  return server ? INSTALL_ROUTES[server] : INSTALL_ROUTES.download;
}
