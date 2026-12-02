// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Give the hand-written article pages in `public/` (STATIC_INDEXABLE_PAGES)
 * machine-readable dates: `article:published_time` and
 * `article:modified_time`, after their `og:type=article` tag. The dates come
 * from git history of the source file, like every other page's (see
 * src/lib/page-dates.ts): published at the first commit that added it,
 * modified at the last commit that touched it. When git cannot answer (no git,
 * an exported tree, a shallow clone) nothing is written; a build-time "today"
 * is never substituted. Run as part of `postbuild`.
 */

import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { STATIC_INDEXABLE_PAGES } from '../src/lib/static-html-pages.mjs';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const DIST = path.join(ROOT, 'dist', 'client');
const OG_ARTICLE = /<meta property="og:type" content="article">\n?/;

/** @param {string[]} args */
function git(args) {
  return execFileSync('git', args, {
    cwd: ROOT,
    encoding: 'utf8',
    stdio: ['ignore', 'pipe', 'ignore'],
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

/** @param {string} file @returns {{ published: string | null, modified: string | null }} */
function fileDates(file) {
  const valid = (/** @type {string | undefined} */ d) =>
    d && /^\d{4}-\d{2}-\d{2}$/.test(d) ? d : null;
  try {
    const all = git(['log', '--follow', '--format=%cs', '--', file]).split('\n').filter(Boolean);
    const modified = valid(git(['log', '-1', '--format=%cs', '--', file]));
    let published = valid(all.at(-1));
    if (published && modified && published > modified) published = modified;
    return { published, modified };
  } catch {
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
