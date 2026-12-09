// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Social card URLs and their alt text. Production serves /og-* with
// `Cache-Control: public, max-age=86400`, and the social platforms keep their
// own copy of a card far longer, so a changed card needs a new URL to reach
// anyone: the query string. The default card's `v` is bumped by hand whenever
// scripts/generate-title-cards.mjs changes og-default.png; the list cards
// (src/lib/title-card-list.mjs, blog posts included) carry a hash of what
// they show, so a retitled card gets a new URL by itself.

import { WEBSITE } from './product-facts.mjs';
import { titleCards, cardVersion, DEFAULT_CARD } from '../lib/title-card-list.mjs';

export const OG_DEFAULT_IMAGE = '/og-default.png?v=4';
export const OG_DEFAULT_IMAGE_URL = `${WEBSITE}${OG_DEFAULT_IMAGE}`;
/** Alt text of the default card: the title it shows. */
export const OG_DEFAULT_ALT = DEFAULT_CARD.title;

type Card = ReturnType<typeof titleCards>[number];
let byName: Map<string, Card> | undefined;
function card(name: string): Card {
  byName ??= new Map(titleCards().map((c) => [c.name, c]));
  const c = byName.get(name);
  if (!c) throw new Error(`no title card named ${name} in src/lib/title-card-list.mjs`);
  return c;
}

// A page's own title card: `name` is its file under public/og-cards/ without
// ".png", as src/lib/title-card-list.mjs lists it ("docs/getting-started",
// "pages/alternatives-imgix"). ogCardPath goes to the page's ogImage prop,
// ogCardUrl to its JSON-LD `image`. Both end in ?v=<hash of the card>.
export const ogCardPath = (name: string) => `/og-cards/${name}.png?v=${cardVersion(card(name))}`;
export const ogCardUrl = (name: string) => `${WEBSITE}${ogCardPath(name)}`;
// A blog post's card as the blog index shows it: a 384x202 WebP that the
// generator makes from the card, under the same ?v= as the card.
export const OG_CARD_THUMB_SIZE = { width: 384, height: 202 } as const;
export const ogCardThumbPath = (name: string) =>
  `/og-cards/thumbs/${name}.webp?v=${cardVersion(card(name))}`;

/**
 * Alt text for an og:image path: the title the card shows when it is a listed
 * card or the default card, otherwise undefined (the page then supplies it).
 */
export function ogImageAlt(src: string): string | undefined {
  const pathname = src.replace(/^https?:\/\/[^/]+/, '').split('?')[0];
  if (pathname === '/og-default.png') return OG_DEFAULT_ALT;
  const m = /^\/og-cards\/(.+)\.png$/.exec(pathname);
  if (!m) return undefined;
  byName ??= new Map(titleCards().map((c) => [c.name, c]));
  return byName.get(m[1])?.title;
}
