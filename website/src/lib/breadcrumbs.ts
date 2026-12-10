// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The breadcrumb trail of a page, from its URL path: Home, then one entry
// per path segment, the last one named by the page. One function feeds both
// the BreadcrumbList JSON-LD (layouts/parts/HeadMeta.astro) and the visible
// trail (components/Breadcrumb.astro), so the two cannot drift.

export interface BreadcrumbItem {
  name: string;
  /** Site-relative path with a trailing slash, e.g. "/docs/". */
  path: string;
}

const segmentNames: Record<string, string> = {
  features: 'Features',
  analyze: 'Analyze',
  pricing: 'Pricing',
  docs: 'Docs',
  blog: 'Blog',
  tag: 'Tags',
  demo: 'Demo',
  examples: 'Examples',
  calculator: 'Savings calculator',
  contact: 'Contact',
  license: 'License',
  terms: 'Terms',
  privacy: 'Privacy',
  security: 'Security',
  alternatives: 'Alternatives',
  'pagespeed-markers': 'PageSpeed markers',
  'how-it-works': 'How it works',
  'core-web-vitals': 'Core Web Vitals',
  download: 'Download',
  'aspnet-getting-started': 'ASP.NET getting started',
  'aspnet-configuration': 'ASP.NET configuration',
  platform: 'Platform',
  'ai-agent-traffic': 'AI agent traffic',
  'ai-crawler-cost': 'AI crawler cost',
  'ai-readability': 'AI readability checker',
  packs: 'Rule packs',
  consent: 'Consent enforcement at the origin',
  'edge-seo': 'Edge SEO at the origin',
  wordpress: 'WordPress',
};

// Fallback for a segment with no entry above: sentence case, with the
// acronyms the site's slugs use kept upper case ("ai-readability" becomes
// "AI readability", not "Ai Readability").
const segmentAcronyms = new Set(['ai', 'api', 'cls', 'css', 'iis', 'inp', 'js', 'lcp', 'ttfb']);
export function formatSegment(segment: string): string {
  if (segmentNames[segment]) return segmentNames[segment];
  return segment
    .split('-')
    .map((word, index) =>
      segmentAcronyms.has(word)
        ? word.toUpperCase()
        : index === 0
          ? word.charAt(0).toUpperCase() + word.slice(1)
          : word,
    )
    .join(' ');
}

/**
 * The trail for `pathname`. The last entry is named `leafName` when given,
 * else the page title without a trailing " — product" or " | site" suffix.
 * Segments in `skipSegments` are left out; every other entry keeps the URL of
 * its own full path, so an omitted segment never shifts a later one's URL.
 * A page at the site root has a trail of one (Home).
 */
export function breadcrumbTrail(
  pathname: string,
  title: string,
  leafName?: string,
  skipSegments: string[] = [],
): BreadcrumbItem[] {
  const segments = pathname
    .replace(/^\/|\/$/g, '')
    .split('/')
    .filter(Boolean);
  const items: BreadcrumbItem[] = [
    { name: 'Home', path: '/' },
    ...segments
      .map((segment, index) => ({
        segment,
        name: formatSegment(segment),
        path: '/' + segments.slice(0, index + 1).join('/') + '/',
      }))
      .filter(({ segment }) => !skipSegments.includes(segment))
      .map(({ name, path }) => ({ name, path })),
  ];
  if (items.length >= 2) {
    items[items.length - 1].name = leafName ?? title.replace(/\s+[—|]\s+[^—|]*$/, '').trim();
  }
  return items;
}
