// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The one schema.org node for the product. Every page that describes the
// product builds it here, so its name, alternate names, version, platforms
// and publisher are the same everywhere:
//
//   productJsonLd(extra)  a top-level node (with @context) for a page's jsonLd
//   productNode(extra)    the same node without @context, for an @graph
//   productRef()          an `@id`-only reference, for every other page
//
// Only the home page emits the full node. Every other page refers to it by
// `@id` (productRef, productWebPageJsonLd), so the product is described once
// and Google validates one software-app node, not one per page.
//
// `extra` carries what a page says about the product in its own words (a
// description, an image, an offer URL, a feature list). It cannot change the
// identity fields (name, alternate names, version, operating systems,
// category, brand, publisher), which come from product-facts.mjs and the
// release manifest.
//
// Naming (owner ruling, 2026-10-20): the product is plain PRODUCT_DISPLAY_NAME,
// with no version. The version is the exact three-part release from the
// manifest, in `softwareVersion` only. The names people searched for earlier
// stay in `alternateName`, which is what keeps those queries resolving to this
// node.

import { getRelease } from '../lib/release';
import { offerJsonLd } from './offer-jsonld';
import { ORGANIZATION_REF, PRODUCT_BRAND } from './organization';
import {
  ASPNETCORE_RIDS,
  PKG_ASPNETCORE,
  PRODUCT_DISPLAY_NAME,
  WEBSITE,
} from './product-facts.mjs';

// The platforms it ships for, one list for the one node: the Apache and nginx
// packages on Linux, the IIS module and the ASP.NET Core packages on Windows,
// and macOS when the ASP.NET Core middleware ships a macOS runtime.
export const PRODUCT_OPERATING_SYSTEMS = [
  'Linux',
  'Windows',
  ...(ASPNETCORE_RIDS.some((rid: string) => rid.startsWith('osx-')) ? ['macOS'] : []),
];

export const PRODUCT_JSONLD_ID = `${WEBSITE}/#software`;

// Old and alternate names, in rough order of how often people search them.
// Google's own product names ("Google PageSpeed", "PageSpeed Insights") are
// deliberately absent: they are Google's, and /pagespeed-insights/ exists to
// tell them apart.
// The 2.0 line is not listed: it is a separate line with its own releases
// (releases-2.0), and it stays on the Brand (organization.ts) instead.
export const PRODUCT_ALTERNATE_NAMES = [
  // The major line, kept as an alternate name people search for.
  `${PRODUCT_DISPLAY_NAME} 2`,
  // The nginx module's historical name, still the most searched.
  'ngx_pagespeed',
  // The package names, and the ASP.NET Core middleware's NuGet package.
  'mod-pagespeed',
  'nginx-module-pagespeed',
  PKG_ASPNETCORE,
  // The Apache project's own name for it (Apache PageSpeed, the "PageSpeed
  // Module" of the archived docs), whose code this product continues.
  'PageSpeed module',
  // The camel spelling people search. Its line is exempted, by exact text,
  // in rule i of test/content-accuracy.test.ts.
  'ModPageSpeed',
];

// Where the product lives besides this site.
export const PRODUCT_SAME_AS = [
  'https://github.com/We-Amp/mod_pagespeed',
  'https://github.com/We-Amp/pagespeed-optimizer',
];

export async function productSoftwareVersion(): Promise<string> {
  return (await getRelease('2.1')).release.semver;
}

export async function productNode(extra: Record<string, unknown> = {}) {
  return {
    // Defaults a page may replace.
    url: `${WEBSITE}/`,
    downloadUrl: `${WEBSITE}/download/`,
    releaseNotes: `${WEBSITE}/docs/release-notes/`,
    sameAs: PRODUCT_SAME_AS,
    offers: offerJsonLd({ url: `${WEBSITE}/download/` }),
    ...extra,
    // Identity fields last, so a page cannot override them.
    '@type': ['Product', 'SoftwareApplication'],
    '@id': PRODUCT_JSONLD_ID,
    name: PRODUCT_DISPLAY_NAME,
    alternateName: PRODUCT_ALTERNATE_NAMES,
    softwareVersion: await productSoftwareVersion(),
    operatingSystem: PRODUCT_OPERATING_SYSTEMS,
    applicationCategory: 'DeveloperApplication',
    applicationSubCategory: 'Web performance optimization',
    license: 'https://www.apache.org/licenses/LICENSE-2.0',
    isAccessibleForFree: true,
    brand: PRODUCT_BRAND,
    publisher: ORGANIZATION_REF,
  };
}

export async function productJsonLd(extra: Record<string, unknown> = {}) {
  return { '@context': 'https://schema.org', ...(await productNode(extra)) };
}

// The reference form, for a TechArticle's `about`, a page's `mainEntity` and
// the like: the `@id` alone, which names the one full node on the home page.
// It deliberately carries no `@type` or other properties. A typed
// SoftwareApplication on every page is validated by Google as a software-app
// rich result in its own right, and fails it (no offers, no rating); a bare
// reference is not.
export async function productRef() {
  return { '@id': PRODUCT_JSONLD_ID };
}

// A page about the product that is not the product's own page (download,
// features, a landing page): a WebPage whose main entity is the product, by
// reference. The full product node lives on the home page only.
export async function productWebPageJsonLd(page: {
  url: string;
  name: string;
  description: string;
  image?: string;
}) {
  return {
    '@context': 'https://schema.org',
    '@type': 'WebPage',
    url: page.url,
    name: page.name,
    description: page.description,
    ...(page.image && { image: page.image }),
    mainEntity: await productRef(),
  };
}
