// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// agent-files.mjs — the few things the generated agent files (public/llms.txt
// and public/llms-full.txt, written by scripts/generate-llms.mjs) cannot derive
// from the docs collection, the release manifests or product-facts.mjs: the
// summary and the about paragraphs that open both files, and the pages outside
// the docs collection that the index lists. Everything else in those files is
// generated; a page added to src/content/docs/ appears in them on the next build
// with nothing to edit here.
//
// {{TOKEN}} holes are filled from LLMS_TOKENS in product-facts.mjs; an unknown
// token fails the generator. Copy rules apply (website/CLAUDE.md): the product
// is mod_pagespeed, "worker" never "daemon", predecessor lines only as
// predecessors, and nothing about the Google relationship beyond the
// provenance sentence.

/** The blockquote under the H1: the one-paragraph summary of the llms.txt convention. */
export const SUMMARY =
  'Self-hosted web performance optimization for Apache, nginx and IIS: a native web-server module with a separate optimizer worker. {{LICENSE_CLAUSE_CAP}}. It also ships experimental features for AI crawlers and agents, off by default: a Markdown variant of each page at the same URL, Web Bot Auth crawler verification and RSL license capability tokens, all on your own server.';

/**
 * The paragraphs between the summary and the first link section. Plain
 * Markdown, no headings (the llms.txt convention reserves H2 for link lists).
 */
export const ABOUT = `We-Amp B.V. develops {{PRODUCT_NAME}}, the converged continuation of the open-source mod_pagespeed project, originally developed at Google. It automatically optimizes web content (images, CSS, JavaScript, HTML): a native in-process module for Apache and nginx serves and rewrites pages, and a separate optimizer worker does its work in a separate process. Both optimize images, CSS and JavaScript in the background and serve the original until the optimized variant is cached. It keeps the configuration directives and filter names of the classic module: most directives carry over, https://modpagespeed.com/docs/upgrade/ lists the exceptions, and no application code changes are required. The current {{PRODUCT_NAME}} converges the {{V1_LINE}} module line (renumbered from {{V1_RENUMBERED_FROM}}, the forward-semver successor to the last upstream release, {{LAST_UPSTREAM_VERSION}}) with the ModPageSpeed {{V2_LINE}} line, which continues as the optimizer worker; both predecessor lines upgrade to it in place.

Heritage: mod_pagespeed, the open-source optimization core this product continues, powers {{BUILTWITH_SITES}} live sites (per BuiltWith, {{BUILTWITH_AS_OF}}; {{BUILTWITH_HISTORICAL}} across its history). Those sites run the open-source module.

What it does:

- Image optimization in the optimizer worker: WebP, AVIF and SVG transcoding, viewport-aware resizing, learned per-format quality prediction with SSIMULACRA2 verification, content-aware classification, up to {{MAX_VARIANTS}} variants per image ({{RASTER_VARIANTS}} raster plus one SVG)
- CSS optimization: minification, critical-CSS extraction and non-blocking stylesheet loading; in the Docker and Helm reverse proxy the last two need browser analysis, off by default
- JavaScript optimization: safe minification, no AST transforms; optional script deferral based on browser analysis
- HTML optimization, by the optimizer worker behind the reverse proxy: critical CSS injection (needs browser analysis, off by default), 103 Early Hints in the Docker nginx image, lazy-loading attributes, LCP image preload, preconnect hints; optional image dimensions. In Apache, nginx and IIS the module has its own filters for critical CSS, lazy loading and image dimensions, off by default
- Variant-aware caching keyed on a 32-bit capability mask (image format, viewport, pixel density, Save-Data, transfer encoding), served from the shared, memory-mapped Cyclone Cache; zero-copy serving is opt-in in the module
- The module's classic filter set: CSS and JavaScript combining, image spriting, in-place resource optimization, domain mapping, and the built-in admin console
- Rule packs: declarative rules for canonicals, titles, descriptions, hreflang and JSON-LD, applied in the HTML stream, report mode first; the edge-SEO pack is free

For AI crawlers and agents (every item experimental and off by default; each is turned on with its own setting):

- Markdown for agents: a request that prefers \`text/markdown\` gets a Markdown variant of the page at the same URL, produced by the optimizer worker; browsers and search engines keep getting HTML, and the response varies on \`Accept\`
- HTML cache: Apache, nginx and IIS store anonymous, shareable pages and, with the optimizer worker, answer agent requests from that store; report-only mode counts and logs before anything is served
- Web Bot Auth: verifies the RFC 9421 signatures AI crawlers attach and labels each request; observe-only, never blocks; runs in the nginx or Apache module, or the Docker reverse proxy
- RSL license capability tokens: validates \`Authorization: License\` tokens and answers 401, 402 or pass; runs in the nginx module or the Docker reverse proxy; on nginx, a \`content-signal\` header can be sent with the Markdown variant
- modpagespeed.com uses Markdown for agents on itself: a request for one of its pages that prefers \`text/markdown\` gets Markdown at the same URL. Every page answers from the first request, and is also served at its URL with a \`.md\` suffix (\`/pricing/\` at \`/pricing.md\`, the home page at \`/index.md\`). Its robots.txt states a Content Signals policy

{{PRODUCT_NAME}} is {{LICENSE_CLAUSE}}: free to install and run, in development and in production, with free signed packages. The software and its signed packages are the same for everyone, and security fixes reach every user at the same time.

- Questions: the public Google Groups {{MOD_GROUP_URL}} and {{NGX_GROUP_URL}}. Bugs: {{ISSUES_URL}}
- Paid support: write to {{SUPPORT_EMAIL}}. An agent-readiness audit of a site is available at the same address.
- No bandwidth fees, no per-request charges, no feature gates; the software itself costs nothing.

Every documentation page and every filter reference page below is also served as Markdown at its URL with a \`.md\` suffix (for example https://modpagespeed.com/docs/getting-started.md and https://modpagespeed.com/docs/filters/rewrite_images.md; the filters table is https://modpagespeed.com/docs/filters.md), and https://modpagespeed.com/llms-full.txt carries this index followed by the full text of every one of those pages. Every blog post is served as Markdown the same way (https://modpagespeed.com/blog/<slug>.md) and is listed in the Blog section below, but its text is not in llms-full.txt: the posts are dated commentary, so fetch one when you need it.

We-Amp B.V., The Netherlands (founded {{COMPANY_FOUNDED_YEAR}}, KvK {{COMPANY_KVK}}); {{SUPPORT_EMAIL}} for paid support; {{COMMERCIAL_EMAIL}} for partnerships and consulting; security@modpagespeed.com for vulnerability reports only. License: {{LICENSE_NAME}}; the LICENSE, NOTICE and THIRD-PARTY-NOTICES files ship with every distribution. mod_pagespeed is an open-source project originally developed at Google. {{PRODUCT_NAME}} is developed by We-Amp B.V. and is not affiliated with or endorsed by Google.`;

/**
 * The filters table is a page of its own (src/pages/docs/filters.astro), not a
 * collection entry; the index lists it with the Reference group, as the docs
 * hub does.
 */
export const FILTERS_PAGE = {
  path: '/docs/filters/',
  title: 'PageSpeed filters reference',
  description:
    'The image, CSS, JavaScript, HTML, and caching filters, what each one does, and which run by default.',
};

/**
 * Pages outside the docs collection, by index section. Paths are
 * site-relative; the generator makes them absolute. Keep each description to
 * one line, in the voice of the page it points at.
 * @type {Array<{ section: string, items: Array<{ path: string, title: string, description: string }> }>}
 */
export const SURFACES = [
  {
    section: 'Tools',
    items: [
      {
        path: '/demo/',
        title: 'Live demo',
        description:
          'Watch {{PRODUCT_NAME}} optimize real sites: measured CSS/JS minification and WebP/AVIF transcoding, with modeled load-time projections.',
      },
      {
        path: '/examples/',
        title: 'Examples',
        description:
          "Live before-and-after demos of the module's filters: the original and optimized page, the source diff and the measured result.",
      },
      {
        path: '/analyze/',
        title: 'Analyze a page',
        description:
          'Score any URL with PageSpeed Insights and see which findings the product addresses.',
      },
      {
        path: '/calculator/',
        title: 'Savings calculator',
        description:
          'Estimate bandwidth and cost savings from automatic image optimization, CSS/JS minification, and variant-aware caching.',
      },
      {
        path: '/how-it-works/',
        title: 'How it works',
        description:
          'How the module works inside: asynchronous rewriting, CSS parsing and the metadata cache.',
      },
      {
        path: '/packs/',
        title: 'Rule packs',
        description:
          'The rule-pack catalogue: rules the module runs at the origin, starting with the free edge SEO pack.',
      },
      {
        path: '/pagespeed-markers/',
        title: 'PageSpeed markers',
        description:
          'The response headers and URL markers that show the product is active on a page.',
      },
      {
        path: '/pagespeed-optimization/',
        title: 'PageSpeed optimization',
        description:
          'What PageSpeed optimization involves, by resource type: which optimizations a web server module applies automatically, the filter for each, and what stays in application code.',
      },
      {
        path: '/wordpress/speed/',
        title: 'Speed up a slow WordPress site',
        description:
          'Why WordPress is slow or unpredictable and how to fix it: server response time, page caching, PHP, plugins, images, CSS and JavaScript, and what mod_pagespeed does not fix.',
      },
    ],
  },
  {
    section: 'Guides',
    items: [
      {
        path: '/nginx/',
        title: 'PageSpeed for nginx',
        description:
          'The native nginx module (ngx_pagespeed port) from signed packages pinned to each distribution nginx: install, configure, migrate from ngx_pagespeed.',
      },
      {
        path: '/apache/',
        title: 'PageSpeed for Apache',
        description:
          'The Apache 2.4 module from signed packages: install, where pagespeed.conf lives, cPanel, and the move from mod-pagespeed-stable.',
      },
      {
        path: '/iis/',
        title: 'PageSpeed for IIS',
        description:
          'The native IIS module from a signed MSI: requirements, pagespeed.config, the optimizer service, and the move from IISpeed.',
      },
      {
        path: '/core-web-vitals/',
        title: 'Core Web Vitals',
        description:
          'What LCP, CLS and INP measure, what a server can fix for each, and the per-platform fix guides.',
      },
      {
        path: '/core-web-vitals/lcp/',
        title: 'Fix Largest Contentful Paint (LCP)',
        description:
          'LCP by phase: time to first byte, load delay, load duration and render delay, with the server-side and in-app fixes.',
      },
      {
        path: '/core-web-vitals/cls/',
        title: 'Fix Cumulative Layout Shift (CLS)',
        description:
          'Reserve space with image dimensions and critical CSS set by the server, then handle fonts, iframes and injected content.',
      },
      {
        path: '/core-web-vitals/inp/',
        title: 'Fix Interaction to Next Paint (INP)',
        description:
          'The three INP phases, the fixes that live in the application, and where a server optimizer cannot help.',
      },
      {
        path: '/pagespeed-insights/',
        title: 'Fix Lighthouse and PageSpeed Insights audits',
        description:
          'Which Lighthouse and PageSpeed Insights audits mod_pagespeed fixes on the server and which stay in your code.',
      },
      {
        path: '/self-hosted-image-optimization/',
        title: 'Self-hosted image optimization',
        description:
          'Resize, convert to WebP and AVIF, set dimensions and lazy-load images on your own server, with no per-transform fee.',
      },
      {
        path: '/how-it-works/async-rewriting/',
        title: 'How optimization stays off the request path',
        description:
          'How the module and the worker optimize images, CSS and JavaScript without adding latency to the request.',
      },
      {
        path: '/how-it-works/css-parsing/',
        title: 'How CSS minification and URL rewriting work',
        description:
          'Why mod_pagespeed parses CSS into a syntax tree to minify it, rewrite url() references and flatten @import safely.',
      },
      {
        path: '/how-it-works/metadata-cache/',
        title: 'How the metadata cache avoids re-optimizing',
        description:
          'The cache that maps each resource to its optimized result, so a page is not optimized again on every request.',
      },
      {
        path: '/psol/',
        title: 'PageSpeed Optimization Libraries (PSOL)',
        description:
          'What PSOL was, when its last open-source release shipped, and how the optimization core runs today.',
      },
      {
        path: '/aspnet-core-performance/',
        title: 'ASP.NET Core performance',
        description:
          'Server-side optimization for ASP.NET Core and IIS: image transcoding, critical CSS and minification, as NuGet middleware or the IIS module.',
      },
      {
        path: '/wordpress/',
        title: 'WordPress plugin',
        description:
          'The free WordPress plugin that marks anonymous pages cacheable so the server can cache full HTML, and purges that cache on publish.',
      },
    ],
  },
  {
    section: 'AI agents and crawlers',
    items: [
      {
        path: '/ai-agent-traffic/',
        title: 'AI crawler and agent traffic at your origin',
        description:
          'What training crawlers, answer engines and agentic browsers cost a server and need from it, and which experimental, off-by-default {{PRODUCT_NAME}} features address each.',
      },
      {
        path: '/platform/',
        title: 'Platform: agents and packs',
        description:
          'What {{PRODUCT_NAME}} runs in the HTML stream: the agent features with their status, the free edge-SEO pack, and the proposed packs.',
      },
      {
        path: '/ai-crawler-cost/',
        title: 'AI crawler cost meter',
        description:
          'Drop an access log and see requests, bytes and an estimated cost per AI crawler, and the visits AI assistants send back. Runs in your browser; nothing from the log is uploaded.',
      },
      {
        path: '/ai-readability/hosted-builders/',
        title: 'AI readability on Wix, Squarespace and Shopify',
        description:
          'What the owner of a site on a hosted builder can and cannot change so that AI crawlers can read its pages, with links to each vendor’s documentation. mod_pagespeed cannot be installed on a hosted builder.',
      },
      {
        path: '/ai-readability/robots-txt/',
        title: 'robots.txt checker for AI crawlers',
        description:
          'Reads the robots.txt of a site and lists, for each of 21 training, search and user-triggered AI crawlers, whether it may fetch the home page. Free, no signup.',
      },
      {
        path: '/ai-readability/llms-txt/',
        title: 'llms.txt checker',
        description:
          'Checks whether a site answers at /llms.txt with a success status and whether a page returns Markdown for Accept: text/markdown. It does not read or validate the file. Free, no signup.',
      },
      {
        path: '/ai-readability/json-ld/',
        title: 'JSON-LD checker for AI',
        description:
          'Shows which JSON-LD types on a page are in the HTML a crawler gets without JavaScript, which appear only after scripts run, and which blocks do not parse. Free, no signup.',
      },
      {
        path: '/ai-readability/markdown-negotiation/',
        title: 'Markdown for AI agents checker',
        description:
          'Asks a page for Markdown with Accept: text/markdown and shows the status, Content-Type, Vary and Link headers of the answer. Free, no signup.',
      },
      {
        path: '/ai-readability/',
        title: 'The free AI readability checker',
        description:
          'Paste a URL and see what an AI agent reads on your page: the readable content with and without JavaScript, markup bloat, and how well the page is described for machines. No signup.',
      },
    ],
  },
  {
    section: 'Compare',
    items: [
      {
        path: '/alternatives/',
        title: 'Alternatives and comparisons',
        description:
          'Structured comparisons for readers coming from mod_pagespeed, ngx_pagespeed, the Google PageSpeed module and IISpeed, and side-by-side comparisons with Cloudflare APO, Cloudinary, imgix, imgproxy, NitroPack, ShortPixel, Thumbor and WP Rocket.',
      },
      {
        path: '/alternatives/mod-pagespeed/',
        title: 'mod_pagespeed alternative',
        description:
          'The archived Google module gets no more fixes; how to move to the maintained module and optimizer worker.',
      },
      {
        path: '/alternatives/google-pagespeed-module/',
        title: 'The Google PageSpeed module',
        description:
          'What the original PageSpeed module was, its archived status, and where its maintained continuation runs.',
      },
      {
        path: '/alternatives/ngx-pagespeed/',
        title: 'ngx_pagespeed alternative',
        description:
          'ngx_pagespeed no longer builds on current nginx; the maintained nginx module takes the same directives.',
      },
      {
        path: '/alternatives/iispeed/',
        title: 'IISpeed successor',
        description:
          'IISpeed is end of life, with no new builds: critical fixes until the end of 2028 are delivered as the mod_pagespeed IIS module, starting with 2.14.0. ASP.NET Core apps use the NuGet package.',
      },
      {
        path: '/alternatives/cloudflare-apo/',
        title: 'mod_pagespeed vs Cloudflare APO',
        description:
          'Edge HTML caching for WordPress compared with optimization at your own origin on any stack.',
      },
      {
        path: '/alternatives/cloudinary/',
        title: 'mod_pagespeed vs Cloudinary',
        description:
          'A managed image service compared with self-hosted image, CSS, JavaScript and HTML optimization.',
      },
      {
        path: '/alternatives/imgix/',
        title: 'mod_pagespeed vs imgix',
        description:
          'An image CDN compared with a self-hosted optimizer for images, CSS, JavaScript and HTML.',
      },
      {
        path: '/alternatives/imgproxy/',
        title: 'mod_pagespeed vs imgproxy',
        description:
          'Two self-hosted tools: an image proxy compared with a full HTML optimization pipeline.',
      },
      {
        path: '/alternatives/nitropack/',
        title: 'mod_pagespeed vs NitroPack',
        description:
          'A managed optimization service compared with a self-hosted optimizer that keeps content on your origin.',
      },
      {
        path: '/alternatives/shortpixel/',
        title: 'mod_pagespeed vs ShortPixel',
        description:
          'An image optimization service compared with self-hosted optimization of images and the whole page.',
      },
      {
        path: '/alternatives/thumbor/',
        title: 'mod_pagespeed vs Thumbor',
        description:
          'An open-source image server compared with a pipeline that also optimizes CSS, JavaScript and HTML.',
      },
      {
        path: '/alternatives/wp-rocket/',
        title: 'mod_pagespeed vs WP Rocket',
        description:
          'A WordPress optimization plugin compared with optimization at the web server layer on any CMS.',
      },
    ],
  },
  {
    section: 'Download, pricing and support',
    items: [
      {
        path: '/download/',
        title: 'Download',
        description:
          'Signed apt/yum packages for Apache and nginx, Docker and Helm for Kubernetes, the ASP.NET Core middleware and the IIS module.',
      },
      {
        path: '/download/apt-yum/',
        title: 'The apt/yum repository',
        description:
          'The signed apt and yum repository for the Apache and nginx modules and the optimizer worker: one line sets it up.',
      },
      {
        path: '/features/',
        title: 'Features',
        description:
          'Self-hosted WebP/AVIF/SVG transcoding, critical CSS, and variant-aware caching: the full feature set.',
      },
      {
        path: '/support/',
        title: 'Support',
        description:
          'Where to get help: the Google Groups, GitHub issues, security reports and paid support by email. Also what is signed today and how to verify it.',
      },
      {
        path: '/pricing/',
        title: 'Pricing',
        description:
          'The software is free, on any number of servers. Where to get help, and the address for paid support.',
      },
      {
        path: '/license/',
        title: 'Software license',
        description:
          '{{PRODUCT_NAME}} is {{LICENSE_CLAUSE}}: free to install and run, in development and in production.',
      },
      {
        path: '/security/',
        title: 'Security',
        description:
          'Security policy: how to report a vulnerability, the threat model, supply-chain security and the safe harbor for researchers.',
      },
      {
        path: '/about/',
        title: 'About We-Amp',
        description:
          'The team and company behind mod_pagespeed, the project lineage, and how to get in touch.',
      },
      {
        path: '/contact/',
        title: 'Contact',
        description:
          'Setup help, paid support, the hosting partner program, consulting and IISpeed license transfers. Security disclosure has its own channel.',
      },
      {
        path: '/mod-pagespeed-still-maintained/',
        title: 'Is mod_pagespeed still maintained?',
        description:
          'Yes: who maintains it, what shipped, and how the archived open-source module and ngx_pagespeed move to the current product.',
      },
      {
        path: '/blog/',
        title: 'Blog',
        description:
          'Engineering posts and Core Web Vitals fix guides; each post keeps the version strings of its day.',
      },
      { path: '/terms/', title: 'Terms', description: 'Terms of service.' },
      {
        path: 'https://we-amp.com/privacy/',
        title: 'Privacy',
        description: 'The one privacy notice for every We-Amp website, this one included.',
      },
    ],
  },
  {
    section: 'Machine-readable',
    items: [
      {
        path: '/api/product.json',
        title: 'Product summary (JSON)',
        description:
          'Product, license, where to get help, image-format support per line and the related packages, as data.',
      },
      {
        path: '/llms-full.txt',
        title: 'llms-full.txt',
        description: 'This index followed by the full Markdown text of every documentation page.',
      },
      {
        path: '/.well-known/ai-plugin.json',
        title: 'AI plugin manifest',
        description: 'The model-facing description of the product.',
      },
      {
        path: '/recipes/README.md',
        title: 'Install recipes for coding agents',
        description:
          'One machine-first install recipe per server (nginx, Apache, cPanel, IIS, ASP.NET Core, Docker, Helm): prerequisites check, install, minimal configuration, a response-header verification and a rollback. The index defines the verification marker.',
      },
      {
        path: '/recipes/nginx.md',
        title: 'Recipe: nginx module',
        description:
          "The native nginx module from the signed package repository on the distribution's stock nginx; checks X-Page-Speed.",
      },
      {
        path: '/recipes/apache.md',
        title: 'Recipe: Apache module',
        description:
          'The native Apache module from the signed package repository, optimizer worker included; checks X-Mod-Pagespeed.',
      },
      {
        path: '/recipes/cpanel.md',
        title: 'Recipe: cPanel / EasyApache 4',
        description:
          'The signed ea-apache24-mod_pagespeed RPM on cPanel / WHM EasyApache 4 Apache, enabled in WHM; checks X-Mod-Pagespeed.',
      },
      {
        path: '/recipes/iis.md',
        title: 'Recipe: IIS module',
        description:
          'The signed MSI on Windows Server, checksum-verified, and a per-site pagespeed.config; checks X-Page-Speed.',
      },
      {
        path: '/recipes/aspnet-core.md',
        title: 'Recipe: ASP.NET Core middleware',
        description:
          'The WeAmp.PageSpeed.AspNetCore NuGet package, Program.cs and appsettings.json; checks X-PageSpeed.',
      },
      {
        path: '/recipes/docker.md',
        title: 'Recipe: Docker',
        description:
          'The nginx reverse proxy and the optimizer worker in containers in front of an origin; checks X-PageSpeed.',
      },
      {
        path: '/recipes/helm.md',
        title: 'Recipe: Helm',
        description: 'The pagespeed Helm chart in front of an origin Service; checks X-PageSpeed.',
      },
      {
        path: '/recipes/diagnose.md',
        title: 'Recipe: diagnose an installed module or worker',
        description:
          'Read-only checks of an installed module or optimizer worker: the response header, the health socket, API reads, admin pages and logs.',
      },
    ],
  },
];
