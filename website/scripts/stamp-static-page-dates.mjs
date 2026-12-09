// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Give the hand-written article pages in `public/` (STATIC_INDEXABLE_PAGES)
 * machine-readable dates: `article:published_time` and
 * `article:modified_time`, after their `og:type=article` tag. The dates come
 * from git history of the source file by the same rules as every other page's
 * (see src/lib/git-date.ts and src/lib/page-dates.ts): published at the first
 * commit that added it, unless that is the site's import into this repository
 * or earlier (then unknown); modified at the last commit that touched it.
 * Commits with a `Lastmod: skip` line or listed in `.lastmod-ignore-revs` are skipped. When git cannot answer (no
 * git, an exported tree, a shallow clone) nothing is written; a build-time
 * "today" is never substituted. Run as part of `postbuild`.
 */

import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { STATIC_INDEXABLE_PAGES } from '../src/lib/static-html-pages.mjs';
import {
  LOG_FORMAT,
  SITE_IMPORT_COMMIT,
  clampPublished,
  firstCountedDate,
  knownPublished,
  lastCountedDate,
  parseLog,
  readIgnoreRevs,
} from '../src/lib/page-lastmod.mjs';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
// Commits treated as `Lastmod: skip` (.lastmod-ignore-revs), read once.
const IGNORE_REVS = readIgnoreRevs(ROOT);
const DIST = path.join(ROOT, 'dist', 'client');
const OG_ARTICLE = /<meta property="og:type" content="article">\n?/;

/** @param {string[]} args */
function git(args) {
  return execFileSync('git', args, {
    cwd: ROOT,
    encoding: 'utf8',
    stdio: ['ignore', 'pipe', 'ignore'],
    timeout: 10_000,
  }).trim();
}

function historyUsable() {
  try {
    return (
      git(['rev-parse', '--is-inside-work-tree']) === 'true' &&
      git(['rev-parse', '--is-shallow-repository']) !== 'true'
    );
  } catch {
    return false;
  }
}

function importDate() {
  try {
    const out = git(['show', '-s', '--format=%cs', `${SITE_IMPORT_COMMIT}^{commit}`]);
    return /^\d{4}-\d{2}-\d{2}$/.test(out) ? out : null;
  } catch {
    return null;
  }
}

/** @param {string} file @returns {{ published: string | null, modified: string | null }} */
function fileDates(file) {
  try {
    const modified = lastCountedDate(
      parseLog(git(['log', '--follow', LOG_FORMAT, '--', file]), IGNORE_REVS),
    );
    const first = firstCountedDate(
      parseLog(git(['log', '--follow', LOG_FORMAT, '--', file]), IGNORE_REVS),
    );
    return { published: clampPublished(knownPublished(first, importDate()), modified), modified };
  } catch (err) {
    if (/** @type {{ code?: string }} */ (err).code === 'ETIMEDOUT') {
      console.warn(`stamp-static-page-dates: git timed out for ${file}`);
    }
    return { published: null, modified: null };
  }
}

if (!historyUsable()) {
  console.log('stamp-static-page-dates: no usable git history, pages left undated');
} else {
  for (const route of STATIC_INDEXABLE_PAGES) {
    const rel = path.join(route.replace(/^\//, ''), 'index.html');
    const src = path.join(ROOT, 'public', rel);
    const out = path.join(DIST, rel);
    if (!existsSync(src) || !existsSync(out)) continue;
    const html = readFileSync(out, 'utf8');
    if (!OG_ARTICLE.test(html) || html.includes('article:published_time')) continue;
    const { published, modified } = fileDates(src);
    const tags = [
      published && `<meta property="article:published_time" content="${published}T00:00:00.000Z">`,
      modified && `<meta property="article:modified_time" content="${modified}T00:00:00.000Z">`,
    ].filter(Boolean);
    if (!tags.length) continue;
    writeFileSync(
      out,
      html.replace(OG_ARTICLE, (m) => `${m.trimEnd()}\n${tags.join('\n')}\n`),
    );
    console.log(`stamp-static-page-dates: ${route} ${published ?? '-'} .. ${modified ?? '-'}`);
  }
}
