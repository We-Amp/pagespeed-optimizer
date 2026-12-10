// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Site navigation data: the header menus and the footer link groups, with the
// analytics attributes their links carry. Rendered by
// src/layouts/parts/SiteHeader.astro and SiteFooter.astro.

// Primary nav (target IA): Docs (the docs sidebar's groups), the tools,
// the commercial offers and the product pages are four dropdowns; Blog and Contact are flat;
// "Download & run" is the one button. Support items are paid CTAs and carry
// the cta_commercial event with offer/surface/position properties (umami
// `data-umami-event-<prop>`); other items keep their existing event names.
// At most one "New" badge anywhere (UX-15) — it lives on the AI readability
// check in Tools.
export type UmamiProps = Record<string, string>;
export type NavChild = {
  href: string;
  label: string;
  subtitle: string;
  badge?: string;
  umamiEvent?: string;
  umamiProps?: UmamiProps;
  external?: boolean;
};
// The Docs menu: "Docs home", then one link per docs sidebar group (to its
// section on the docs hub), built from the docs collection by docsMenuGroups
// (src/lib/docs-nav.ts). Pages marked `menu: true` in their frontmatter are
// named in their group's subtitle.
export const docsHome = {
  href: '/docs/',
  label: 'Docs home',
  subtitle: 'All guides, by topic',
  umamiEvent: 'nav-docs',
};
const commercial = (offer: string, position: string): UmamiProps => ({
  offer,
  surface: 'nav',
  position,
});
// The header's own Pricing link, next to the search button on desktop
// widths, and the second row of the phone menu (position suffix _mobile).
// The Support menu lists the same page on desktop; the phone menu skips that
// item so Pricing is listed once there.
export const headerPricing = {
  href: '/pricing/',
  label: 'Pricing',
  umamiEvent: 'cta_commercial',
  umamiProps: commercial('pricing', 'header_pricing'),
};
export const navLinks: Array<{
  href?: string;
  label: string;
  badge?: string;
  umamiEvent?: string;
  docsMenu?: boolean;
  children?: NavChild[];
}> = [
  { label: 'Docs', docsMenu: true },
  {
    label: 'Tools',
    children: [
      {
        href: '/ai-readability/',
        label: 'AI readability checker',
        subtitle: 'What AI crawlers see on your page',
        badge: 'New',
        umamiEvent: 'nav-ai-readability',
      },
      {
        href: '/analyze/',
        label: 'PageSpeed analyzer',
        subtitle: 'Score any URL with PageSpeed Insights',
        umamiEvent: 'nav-analyze',
      },
      {
        href: '/ai-crawler-cost/',
        label: 'AI crawler cost',
        subtitle:
          'Estimate what AI crawlers cost your server, and how many visits AI assistants send back',
        umamiEvent: 'nav-crawler-cost',
      },
      {
        href: '/examples/',
        label: 'Examples',
        subtitle: 'Each filter, before and after',
      },
      {
        href: 'https://we-amp.com/pagespeed_global_admin/',
        label: 'Live admin console',
        subtitle: 'The real console on our own sites',
        umamiEvent: 'nav-live-console',
        external: true,
      },
      {
        href: '/calculator/',
        label: 'Savings calculator',
        subtitle: 'Estimate your bandwidth savings',
      },
      {
        href: '/demo/',
        label: 'Demo',
        subtitle: 'Before and after, on a live site',
      },
    ],
  },
  {
    label: 'Support',
    children: [
      {
        href: '/support/',
        label: 'Support plans',
        subtitle: 'Three tiers, from the engineers who build it',
        umamiEvent: 'cta_commercial',
        umamiProps: commercial('support', 'support_plans'),
      },
      {
        href: '/pricing/',
        label: 'Pricing',
        subtitle: 'Prices for the three support tiers',
        umamiEvent: 'cta_commercial',
        umamiProps: commercial('pricing', 'nav_support_pricing'),
      },
      {
        href: '/support/#hardened-builds',
        label: 'Signed artifacts',
        subtitle: 'What is signed today, and how to verify it',
        umamiEvent: 'cta_commercial',
        umamiProps: commercial('hardened', 'hardened_builds'),
      },
      {
        href: '/hosting-partners/',
        label: 'Hosting partners',
        subtitle: 'For providers running it across a fleet',
        umamiEvent: 'cta_commercial',
        umamiProps: commercial('hosting', 'hosting_partners'),
      },
      {
        href: 'https://we-amp.com/consulting/',
        label: 'Consulting',
        subtitle: 'Performance audits and engagements (we-amp.com)',
        umamiEvent: 'cta_commercial',
        umamiProps: commercial('consulting', 'consulting'),
        external: true,
      },
    ],
  },
  {
    label: 'Product',
    children: [
      {
        href: '/features/',
        label: 'Features',
        subtitle: 'The full feature set: images, CSS, caching',
        umamiEvent: 'nav-features',
      },
      {
        href: '/ai-agent-traffic/',
        label: 'AI agent traffic',
        subtitle: 'What crawlers and agents cost and need, and what runs on your server',
        umamiEvent: 'nav-agent-traffic',
      },
      {
        href: '/packs/',
        label: 'Rule packs',
        subtitle: 'Browse the rule and transform pack catalogue',
        umamiEvent: 'nav-packs',
      },
      {
        href: '/platform/',
        label: 'Platform',
        subtitle: 'Agents and packs: edge SEO, consent enforcement',
        umamiEvent: 'nav-platform',
      },
      {
        href: '/how-it-works/',
        label: 'How it works',
        subtitle: 'How a server-side optimizer works',
        umamiEvent: 'nav-how-it-works',
      },
      {
        href: '/alternatives/',
        label: 'Alternatives',
        subtitle: 'Head-to-head comparisons and migration paths',
      },
      {
        href: '/core-web-vitals/',
        label: 'Core Web Vitals',
        subtitle: 'What the metrics mean, and how we move them',
      },
    ],
  },
  { href: '/blog/', label: 'Blog' },
  { href: '/contact/', label: 'Contact', umamiEvent: 'nav-contact' },
];

// Spread helper: the umami property attributes for a link
// (`data-umami-event-offer`, `-surface`, `-position`). `positionSuffix`
// re-tags the same item where it renders elsewhere (the mobile menu).
export function umamiAttrs(props?: UmamiProps, positionSuffix = ''): Record<string, string> {
  if (!props) return {};
  return Object.fromEntries(
    Object.entries(props).map(([k, v]) => [
      `data-umami-event-${k}`,
      k === 'position' && positionSuffix ? `${v}${positionSuffix}` : v,
    ]),
  );
}

// Footer: five groups plus Legal. Tools holds the interactive tools; Guides
// holds the topic landing pages. Paid links carry cta_commercial
// with surface "footer"; links that already reported an event keep its name.
export type FooterLink = {
  href: string;
  label: string;
  umamiEvent?: string;
  umamiProps?: UmamiProps;
  external?: boolean;
};
const footerCommercial = (offer: string, position: string): UmamiProps => ({
  offer,
  surface: 'footer',
  position,
});
export const footerGroups: Array<{ title: string; links: FooterLink[] }> = [
  {
    title: 'Product',
    links: [
      { href: '/features/', label: 'Features' },
      { href: '/ai-agent-traffic/', label: 'AI agent traffic' },
      { href: '/download/', label: 'Download & install', umamiEvent: 'cta_footer_download' },
      { href: '/how-it-works/', label: 'How it works' },
      { href: '/packs/', label: 'Rule pack catalogue' },
      {
        href: '/platform/',
        label: 'Platform',
        umamiEvent: 'nav-platform-footer',
      },
      { href: '/docs/release-notes/', label: 'Release notes' },
      { href: '/security/', label: 'Security' },
      {
        href: '/mod-pagespeed-still-maintained/',
        label: 'Is it still maintained?',
        umamiEvent: 'nav-still-maintained-footer',
      },
      { href: '/docs/upgrade/', label: 'Upgrade' },
      { href: '/alternatives/', label: 'Alternatives' },
      { href: '/core-web-vitals/', label: 'Core Web Vitals' },
    ],
  },
  {
    title: 'Install and docs',
    links: [
      { href: '/docs/', label: 'Docs' },
      { href: '/docs/getting-started/', label: 'Getting started' },
      { href: '/apache/', label: 'PageSpeed for Apache' },
      { href: '/nginx/', label: 'PageSpeed for nginx' },
      { href: '/iis/', label: 'PageSpeed for IIS' },
      { href: '/download/apt-yum/', label: 'Apache and nginx packages' },
      { href: '/docs/migrate-from-ngx-pagespeed/', label: 'Migrate from ngx_pagespeed' },
      { href: '/docs/installation-docker/', label: 'Docker' },
      { href: '/docs/helm-deployment/', label: 'Helm' },
      { href: '/docs/cpanel/', label: 'cPanel' },
      { href: '/docs/install-iis/', label: 'IIS' },
      { href: '/docs/aspnet-getting-started/', label: 'ASP.NET Core' },
      { href: '/docs/configuration/', label: 'Configuration' },
      { href: '/docs/filters/', label: 'Filter reference' },
    ],
  },
  {
    title: 'Tools',
    links: [
      {
        href: '/ai-readability/',
        label: 'AI readability checker',
        umamiEvent: 'nav-ai-readability-footer',
      },
      { href: '/analyze/', label: 'PageSpeed analyzer', umamiEvent: 'nav-analyze-footer' },
      {
        href: '/ai-crawler-cost/',
        label: 'AI crawler cost',
        umamiEvent: 'nav-crawler-cost-footer',
      },
      { href: '/examples/', label: 'Examples' },
      {
        href: 'https://we-amp.com/pagespeed_global_admin/',
        label: 'Live admin console',
        umamiEvent: 'nav-live-console-footer',
        external: true,
      },
      { href: '/calculator/', label: 'Savings calculator' },
      { href: '/demo/', label: 'Demo' },
    ],
  },
  {
    title: 'Guides',
    links: [
      { href: '/pagespeed-optimization/', label: 'PageSpeed optimization' },
      { href: '/pagespeed-markers/', label: 'PageSpeed markers' },
      { href: '/pagespeed-insights/', label: 'PageSpeed Insights' },
      { href: '/wordpress/', label: 'WordPress caching' },
      { href: '/wordpress/speed/', label: 'WordPress speed' },
      { href: '/aspnet-core-performance/', label: 'ASP.NET Core performance' },
      { href: '/self-hosted-image-optimization/', label: 'Self-hosted image optimization' },
      { href: '/psol/', label: 'PSOL', umamiEvent: 'nav-psol-footer' },
    ],
  },
  {
    title: 'Support and company',
    links: [
      {
        href: '/support/',
        label: 'Support plans',
        umamiEvent: 'cta_commercial',
        umamiProps: footerCommercial('support', 'support_plans'),
      },
      {
        href: '/pricing/',
        label: 'Pricing',
        umamiEvent: 'cta_commercial',
        umamiProps: footerCommercial('support', 'pricing'),
      },
      {
        href: '/hosting-partners/',
        label: 'Hosting partners',
        umamiEvent: 'cta_commercial',
        umamiProps: footerCommercial('hosting', 'hosting_partners'),
      },
      {
        href: 'https://we-amp.com/consulting/',
        label: 'Consulting (we-amp.com)',
        umamiEvent: 'cta_commercial',
        umamiProps: footerCommercial('consulting', 'consulting'),
        external: true,
      },
      { href: '/contact/', label: 'Contact' },
      { href: '/about/', label: 'About' },
      { href: '/blog/', label: 'Blog' },
      {
        href: 'https://github.com/We-Amp/mod_pagespeed',
        label: 'Source on GitHub',
        external: true,
      },
    ],
  },
  {
    title: 'Legal',
    links: [
      { href: '/terms/', label: 'Terms' },
      { href: 'https://we-amp.com/privacy/', label: 'Privacy' },
      { href: '/license/', label: 'Source license' },
    ],
  },
];
