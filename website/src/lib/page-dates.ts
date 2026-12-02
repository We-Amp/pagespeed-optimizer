// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Machine-readable publication and modification dates for the article-shaped
 * pages that are not content-collection entries (the `.astro` pages and the
 * generated /examples/ and /core-web-vitals/ routes). Every date comes from
 * git history, by the same rules the sitemap's `lastmod` uses
 * (src/lib/page-lastmod.mjs), so a page and its sitemap entry agree. When git
 * cannot answer (a shallow clone, an exported tree) a date is null and the
 * page omits it; a build-time "today" is never substituted. A publication date
 * on or before the site's import into this repository is unknown, not the
 * import date, and is omitted the same way (`knownPublished`). Commits with a
 * `Lastmod: skip` line date nothing (see git-date.ts).
 *
 * Server-side only: runs inside `astro build` / `astro dev`.
 */
import { gitFileHistory, gitFirstCommitted, gitImportDate, gitLastModified } from './git-date';
import {
  clampPublished,
  examplePublishedDates,
  exampleLastmods,
  latestDate,
  staticPageDates,
} from './page-lastmod.mjs';

export interface PageDates {
  /** YYYY-MM-DD, or null when unknown. */
  published: string | null;
  /** YYYY-MM-DD, or null when unknown. */
  modified: string | null;
}

const siteRoot = process.cwd();

/** Dates of a static `.astro` page, by its route (e.g. `/psol/`). */
export function routeDates(route: string): PageDates {
  return staticPageDates(siteRoot, route, gitLastModified, gitFirstCommitted, gitImportDate());
}

/**
 * Dates of a generated route whose pages all render from the same template
 * and data files: published when the template was first committed (after the
 * import), modified
 * at the last commit to any of the sources.
 */
export function familyDates(template: string, ...data: string[]): PageDates {
  const modified = latestDate([template, ...data].map((f) => gitLastModified(f)));
  return { published: clampPublished(gitFirstCommitted(template), modified), modified };
}

let examplesCache: { published: Map<string, string>; modified: Map<string, string> } | null = null;

/**
 * Dates of an /examples/<slug>/ page: published when the slug entered the
 * examples catalog, modified by the same per-example rule as the sitemap.
 */
export function exampleDates(slug: string): PageDates {
  if (!examplesCache) {
    examplesCache = {
      published: examplePublishedDates(siteRoot, gitFileHistory, gitImportDate()),
      modified: new Map(
        [...exampleLastmods(siteRoot, gitLastModified, gitFileHistory)].map(([route, iso]) => [
          route,
          iso.slice(0, 10),
        ]),
      ),
    };
  }
  const fallback = familyDates(
    'src/pages/examples/[slug].astro',
    'src/data/examples.ts',
    'src/data/examples-data.json',
  );
  const modified = examplesCache.modified.get(`/examples/${slug}/`) ?? fallback.modified;
  const published = examplesCache.published.get(slug) ?? fallback.published;
  return { published: clampPublished(published, modified), modified };
}

/** The schema.org Article date fields for `dates` (absent when unknown). */
export function articleDateFields(dates: PageDates): {
  datePublished?: string;
  dateModified?: string;
} {
  return {
    ...(dates.published && { datePublished: dates.published }),
    ...(dates.modified && { dateModified: dates.modified }),
  };
}

/**
 * The BaseLayout props that render `og:type=article` with
 * `article:published_time` / `article:modified_time`.
 */
export function articleLayoutProps(dates: PageDates): {
  ogType: 'article';
  articlePublished?: Date;
  articleModified?: Date;
} {
  return {
    ogType: 'article',
    ...(dates.published && { articlePublished: new Date(`${dates.published}T00:00:00Z`) }),
    ...(dates.modified && { articleModified: new Date(`${dates.modified}T00:00:00Z`) }),
  };
}
