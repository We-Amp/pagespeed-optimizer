// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Sitemap `lastmod` for the routes that have no content-collection date: the
 * `.astro` pages under `src/pages/` and a few generated route families.
 *
 * Each route is dated by the last commit that touched the files it is built
 * from: the page file itself, plus the section or data files named in
 * `EXTRA_SOURCES` / `ROUTE_FAMILIES`. The shared layout and components are
 * deliberately not counted: a header change would otherwise re-date every URL
 * at once, which is the always-new signal crawlers learn to ignore.
 *
 * `dateOf(file)` returns YYYY-MM-DD or null (see `gitLastModified`). When it
 * answers null for every source of a route (a shallow clone, an exported tree,
 * no git), the route gets no entry and the sitemap omits its `lastmod`; a
 * build-time "today" is never substituted.
 */
import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { dirname, join, relative, sep } from 'node:path';

/**
 * The commit that imported the site into this repository (2026-09-17, "export
 * the modpagespeed.com site"). Every page that existed before then shows that
 * commit as its first one, which says when the history starts, not when the
 * page was published. A first-commit date on or before this commit's date is
 * therefore no publication date (`knownPublished`).
 */
export const SITE_IMPORT_COMMIT = '14649b7b6f32a7da69883e72476f3ba007bb57bf';

/**
 * A commit whose message carries this trailer (a line `Lastmod: skip`) does
 * not date anything: markup, structured data or refactors that do not change
 * what a page says. Its changes count as made by the commit before it.
 */
export const LASTMOD_SKIP = /^Lastmod:\s*skip\s*$/im;

/**
 * Already-merged commits that should have carried `Lastmod: skip` but did not
 * (a commit message cannot be changed after the merge). One full commit SHA
 * per line; `#` starts a comment. The file sits in the site root (`website/`);
 * every date reader treats a listed commit as if it had the trailer.
 */
export const IGNORE_REVS_FILE = '.lastmod-ignore-revs';

/**
 * @param {string} text contents of an ignore-revs file
 * @returns {Set<string>} the full SHAs it lists (lower case)
 */
export function parseIgnoreRevs(text) {
  /** @type {Set<string>} */
  const revs = new Set();
  for (const raw of text.split('\n')) {
    const line = raw.replace(/#.*/, '').trim();
    if (!line) continue;
    if (!/^[0-9a-f]{40}$/i.test(line)) {
      throw new Error(`${IGNORE_REVS_FILE}: not a full commit SHA: ${line}`);
    }
    revs.add(line.toLowerCase());
  }
  return revs;
}

/**
 * The ignore-revs list that applies to files under `dir`: the nearest
 * `IGNORE_REVS_FILE` in `dir` or a parent, stopping at the directory that
 * holds `.git`. Empty when there is none.
 * @param {string} dir absolute directory
 * @returns {Set<string>}
 */
export function readIgnoreRevs(dir) {
  for (let d = dir; ; d = dirname(d)) {
    const file = join(d, IGNORE_REVS_FILE);
    if (existsSync(file)) return parseIgnoreRevs(readFileSync(file, 'utf8'));
    if (existsSync(join(d, '.git')) || dirname(d) === d) return new Set();
  }
}

/** `git log` format read by `parseLog`. */
export const LOG_FORMAT = '--format=%H%x1f%cs%x1f%B%x1e';

/**
 * @param {string} out `git log` output in `LOG_FORMAT`
 * @param {Set<string>} [ignoreRevs] commits treated as `Lastmod: skip` (see `IGNORE_REVS_FILE`)
 * @returns {Array<{ sha: string, date: string, skip: boolean }>} newest first
 */
export function parseLog(out, ignoreRevs = new Set()) {
  return out
    .split('\x1e')
    .map((rec) => rec.replace(/^\s+/, ''))
    .filter(Boolean)
    .map((rec) => {
      const [sha, date, body = ''] = rec.split('\x1f');
      return { sha, date, skip: LASTMOD_SKIP.test(body) || ignoreRevs.has(sha) };
    })
    .filter((e) => /^\d{4}-\d{2}-\d{2}$/.test(e.date));
}

/**
 * The newest commit that counts (not `Lastmod: skip`).
 * @param {Array<{ date: string, skip: boolean }>} entries newest first
 * @returns {string | null}
 */
export function lastCountedDate(entries) {
  return entries.find((e) => !e.skip)?.date ?? null;
}

/**
 * The oldest commit that counts (not `Lastmod: skip`).
 * @param {Array<{ date: string, skip: boolean }>} entries newest first
 * @returns {string | null}
 */
export function firstCountedDate(entries) {
  return entries.findLast((e) => !e.skip)?.date ?? null;
}

/**
 * Each entry's effective date: its own, or for a `Lastmod: skip` commit the
 * date of the next older commit that counts (its own when there is none).
 * @template {{ date: string, skip: boolean }} T
 * @param {T[]} entries newest first
 * @returns {T[]}
 */
export function inheritSkippedDates(entries) {
  /** @type {string | null} */
  let older = null;
  const out = [...entries];
  for (let i = out.length - 1; i >= 0; i--) {
    if (out[i].skip) {
      if (older) out[i] = { ...out[i], date: older };
    } else {
      older = out[i].date;
    }
  }
  return out;
}

/**
 * A first-commit date as a publication date: null when it is on or before the
 * site's import into this repository (see `SITE_IMPORT_COMMIT`).
 * @param {string | null} first YYYY-MM-DD
 * @param {string | null} importDate YYYY-MM-DD, or null when the import commit is not in this history
 * @returns {string | null}
 */
export function knownPublished(first, importDate) {
  if (!first) return null;
  if (importDate && first <= importDate) return null;
  return first;
}

/** Extra files a static page is built from, keyed by route. */
export const EXTRA_SOURCES = {
  // The home page sections live in their own directory (one file per section).
  '/': ['src/components/home'],
};

/**
 * Generated route families: every route under `prefix` is dated from the
 * template and the data it renders.
 */
export const ROUTE_FAMILIES = [
  {
    prefix: '/examples/',
    sources: [
      'src/pages/examples/[slug].astro',
      'src/data/examples.ts',
      'src/data/examples-data.json',
    ],
  },
  {
    prefix: '/core-web-vitals/',
    sources: ['src/pages/core-web-vitals/[metric].astro', 'src/data/cwv-pillars.ts'],
  },
];

/**
 * Map a page file (relative to `src/pages`) to its URL path, or null when the
 * file is not a static `.astro` page (dynamic `[param]` routes, endpoints).
 * @param {string} rel e.g. `alternatives/index.astro`
 * @returns {string | null} e.g. `/alternatives/`
 */
export function routeForPageFile(rel) {
  const parts = rel.split(/[\\/]/);
  if (!rel.endsWith('.astro') || parts.some((p) => p.startsWith('['))) return null;
  const last = parts[parts.length - 1].replace(/\.astro$/, '');
  const segs = last === 'index' ? parts.slice(0, -1) : [...parts.slice(0, -1), last];
  return segs.length ? `/${segs.join('/')}/` : '/';
}

/**
 * @param {string} dir absolute directory
 * @returns {string[]} absolute file paths, recursively
 */
function walk(dir) {
  /** @type {string[]} */
  const out = [];
  for (const entry of readdirSync(dir, { withFileTypes: true })) {
    const p = join(dir, entry.name);
    if (entry.isDirectory()) out.push(...walk(p));
    else out.push(p);
  }
  return out;
}

/**
 * @param {Array<string | null>} dates YYYY-MM-DD strings or null
 * @returns {string | null} the latest date, or null when none is known
 */
export function latestDate(dates) {
  const known = dates.filter((d) => typeof d === 'string' && /^\d{4}-\d{2}-\d{2}$/.test(d));
  return known.length ? known.sort().at(-1) : null;
}

/**
 * Date every static page under `<siteRoot>/src/pages`.
 * @param {string} siteRoot absolute path of `website/`
 * @param {(file: string) => string | null} dateOf
 * @returns {Map<string, string>} URL path -> ISO timestamp, dated routes only
 */
export function staticPageLastmods(siteRoot, dateOf) {
  /** @type {Map<string, string>} */
  const map = new Map();
  const pagesDir = join(siteRoot, 'src', 'pages');
  let files = [];
  try {
    files = walk(pagesDir);
  } catch {
    return map;
  }
  for (const file of files) {
    const route = routeForPageFile(relative(pagesDir, file).split(sep).join('/'));
    if (!route) continue;
    const extra = EXTRA_SOURCES[/** @type {keyof typeof EXTRA_SOURCES} */ (route)] ?? [];
    const date = latestDate([dateOf(file), ...extra.map((f) => dateOf(join(siteRoot, f)))]);
    if (date) map.set(route, new Date(date).toISOString());
  }
  return map;
}

/**
 * The date of a generated route family's sources, keyed by its prefix.
 * @param {string} siteRoot
 * @param {(file: string) => string | null} dateOf
 * @returns {Array<{ prefix: string, iso: string }>}
 */
export function routeFamilyLastmods(siteRoot, dateOf) {
  /** @type {Array<{ prefix: string, iso: string }>} */
  const out = [];
  for (const { prefix, sources } of ROUTE_FAMILIES) {
    const date = latestDate(sources.map((f) => dateOf(join(siteRoot, f))));
    if (date) out.push({ prefix, iso: new Date(date).toISOString() });
  }
  return out;
}

/**
 * Per-record dates from a file's history: for each key, the date of the newest
 * version whose record differs from the version before it (or the oldest
 * version that has it). A commit that rewrites one record re-dates that record
 * only, which a whole-file date cannot do.
 * @param {Array<{ date: string, text: string }>} history newest first
 * @param {(text: string) => Map<string, string>} records key -> record text
 * @returns {Map<string, string>} key -> YYYY-MM-DD, for keys in the newest version
 */
export function recordDates(history, records) {
  /** @type {Map<string, string>} */
  const out = new Map();
  /** @param {string} text */
  const parse = (text) => {
    try {
      return records(text);
    } catch {
      return new Map();
    }
  };
  const versions = history.map((h) => ({ date: h.date, recs: parse(h.text) }));
  if (!versions.length) return out;
  for (const [key, rec] of versions[0].recs) {
    let i = 0;
    while (i + 1 < versions.length && versions[i + 1].recs.get(key) === rec) i++;
    out.set(key, versions[i].date);
  }
  return out;
}

/**
 * The records of examples-data.json: each example's measured capture.
 * @param {string} text
 */
export function exampleDataRecords(text) {
  const data = JSON.parse(text);
  return new Map(
    Object.entries(data.examples ?? {}).map(([slug, rec]) => [slug, JSON.stringify(rec)]),
  );
}

/**
 * The records of the examples.ts catalog: each `{ slug: '…', … }` entry's text.
 * @param {string} text
 */
export function exampleCatalogRecords(text) {
  /** @type {Map<string, string>} */
  const out = new Map();
  for (const m of text.matchAll(/^ {2}\{\n {4}slug: '([^']+)',[\s\S]*?^ {2}\},?$/gm)) {
    out.set(m[1], m[0]);
  }
  return out;
}

/**
 * `/examples/<slug>/` dates. Each page is dated from its own catalog entry and
 * its own capture, plus the page template; a commit that re-measures some
 * examples re-dates only those. A slug with no answer (no usable history) is
 * absent, and the route family's date from `ROUTE_FAMILIES` stays the
 * fallback.
 * @param {string} siteRoot absolute path of `website/`
 * @param {(file: string) => string | null} dateOf
 * @param {(file: string) => Array<{ date: string, text: string }> | null} historyOf
 * @returns {Map<string, string>} URL path -> ISO timestamp
 */
export function exampleLastmods(siteRoot, dateOf, historyOf) {
  /** @type {Map<string, string>} */
  const map = new Map();
  const dataHistory = historyOf(join(siteRoot, 'src/data/examples-data.json'));
  const catalogHistory = historyOf(join(siteRoot, 'src/data/examples.ts'));
  if (!dataHistory || !catalogHistory) return map;
  const data = recordDates(dataHistory, exampleDataRecords);
  const catalog = recordDates(catalogHistory, exampleCatalogRecords);
  const template = dateOf(join(siteRoot, 'src/pages/examples/[slug].astro'));
  for (const [slug, date] of catalog) {
    const latest = latestDate([date, data.get(slug) ?? null, template]);
    if (latest) map.set(`/examples/${slug}/`, new Date(latest).toISOString());
  }
  return map;
}

/**
 * The `src/pages` file a static route is built from (the inverse of
 * `routeForPageFile`), or null when the route has no static page file.
 * @param {string} siteRoot absolute path of `website/`
 * @param {string} route e.g. `/alternatives/imgix/`
 * @returns {string | null} absolute path of the page file
 */
export function pageFileForRoute(siteRoot, route) {
  const segs = route.replace(/^\/|\/$/g, '');
  const candidates = segs
    ? [
        join(siteRoot, 'src', 'pages', `${segs}.astro`),
        join(siteRoot, 'src', 'pages', segs, 'index.astro'),
      ]
    : [join(siteRoot, 'src', 'pages', 'index.astro')];
  return candidates.find((f) => existsSync(f)) ?? null;
}

/**
 * Publication and modification dates of a static page, both from git: the
 * page was published when its file was first committed (unknown when that is
 * on or before the site's import, see `knownPublished`), and modified when
 * the last commit that counts touched it (or the extra sources in `EXTRA_SOURCES`, the
 * same rule the sitemap's `lastmod` follows, so page and sitemap agree).
 * Either is null when git cannot answer (see `gitLastModified`).
 * @param {string} siteRoot absolute path of `website/`
 * @param {string} route e.g. `/psol/`
 * @param {(file: string) => string | null} dateOf last commit date
 * @param {(file: string) => string | null} firstDateOf first commit date
 * @param {string | null} [importDate] the import commit's date (`SITE_IMPORT_COMMIT`)
 * @returns {{ published: string | null, modified: string | null }}
 */
export function staticPageDates(siteRoot, route, dateOf, firstDateOf, importDate = null) {
  const file = pageFileForRoute(siteRoot, route);
  if (!file) return { published: null, modified: null };
  const extra = EXTRA_SOURCES[/** @type {keyof typeof EXTRA_SOURCES} */ (route)] ?? [];
  const modified = latestDate([dateOf(file), ...extra.map((f) => dateOf(join(siteRoot, f)))]);
  return {
    published: clampPublished(knownPublished(firstDateOf(file), importDate), modified),
    modified,
  };
}

/**
 * A published date never later than the modified date (a rename that git
 * cannot follow would otherwise date the page after its last change).
 * @param {string | null} published
 * @param {string | null} modified
 */
export function clampPublished(published, modified) {
  if (published && modified && published > modified) return modified;
  return published;
}

/**
 * Per-record first dates from a file's history: for each key in the newest
 * version, the date of the oldest version that has it.
 * @param {Array<{ date: string, text: string }>} history newest first
 * @param {(text: string) => Map<string, string>} records key -> record text
 * @returns {Map<string, string>} key -> YYYY-MM-DD
 */
export function recordFirstDates(history, records) {
  /** @type {Map<string, string>} */
  const out = new Map();
  /** @param {string} text */
  const parse = (text) => {
    try {
      return records(text);
    } catch {
      return new Map();
    }
  };
  const versions = history.map((h) => ({ date: h.date, recs: parse(h.text) }));
  if (!versions.length) return out;
  for (const key of versions[0].recs.keys()) {
    let first = versions[0].date;
    for (const v of versions) if (v.recs.has(key)) first = v.date;
    out.set(key, first);
  }
  return out;
}

/**
 * `/examples/<slug>/` publication dates: the date the slug first appeared in
 * the examples.ts catalog, absent when that is the site's import or earlier
 * (`knownPublished`) or when history is unavailable.
 * @param {string} siteRoot absolute path of `website/`
 * @param {(file: string) => Array<{ date: string, text: string }> | null} historyOf
 * @param {string | null} importDate the import commit's date (`SITE_IMPORT_COMMIT`)
 * @returns {Map<string, string>} slug -> YYYY-MM-DD
 */
export function examplePublishedDates(siteRoot, historyOf, importDate) {
  const catalogHistory = historyOf(join(siteRoot, 'src/data/examples.ts'));
  /** @type {Map<string, string>} */
  const out = new Map();
  if (!catalogHistory) return out;
  for (const [slug, date] of recordFirstDates(catalogHistory, exampleCatalogRecords)) {
    const published = knownPublished(date, importDate);
    if (published) out.set(slug, published);
  }
  return out;
}
