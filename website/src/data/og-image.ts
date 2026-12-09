// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The default social card, one URL for every og:image and JSON-LD `image`
// that uses it. Production serves /og-* as immutable for a year, so the query
// string is the only way a regenerated card reaches anyone: bump `v` whenever
// scripts/generate-title-cards.mjs changes og-default.png.

import { WEBSITE } from './product-facts.mjs';

export const OG_DEFAULT_IMAGE = '/og-default.png?v=4';
export const OG_DEFAULT_IMAGE_URL = `${WEBSITE}${OG_DEFAULT_IMAGE}`;

// A page's own title card: `name` is its file under public/og-cards/ without
// ".png", as scripts/lib/title-card-list.mjs lists it ("docs/getting-started",
// "pages/alternatives-imgix"). ogCardPath goes to the page's ogImage prop,
// ogCardUrl to its JSON-LD `image`.
export const ogCardPath = (name: string) => `/og-cards/${name}.png`;
export const ogCardUrl = (name: string) => `${WEBSITE}${ogCardPath(name)}`;
