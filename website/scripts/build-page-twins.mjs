// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Write the Markdown twin of every built page that advertises one and has no
 * twin route of its own.
 *
 * Each indexable page names its twin in <head> with
 * <link rel="alternate" type="text/markdown" href="...">. The docs, filter and
 * blog pages render theirs from their Markdown source (the .md.ts routes); the
 * other pages exist only as templates, so their twin is made here, after the
 * build, from the page's final HTML (src/lib/page-twin-markdown.mjs). The web
 * server answers a request for the page that asks for text/markdown with the
 * twin, so an agent gets Markdown on its first request.
 *
 * Runs in `postbuild` after the other HTML rewrites, so the twin is made from
 * the HTML that ships. A page that cannot be converted fails the build.
 */

import { readFileSync, writeFileSync, readdirSync, existsSync, mkdirSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { pageTwinMarkdown } from '../src/lib/page-twin-markdown.mjs';

const DIST = fileURLToPath(new URL('../dist/client', import.meta.url));

/**
 * The twin a built page advertises, or null.
 * @param {string} html
 */
export function advertisedTwin(html) {
  for (const tag of html.matchAll(/<link\b[^>]*>/gi)) {
    const t = tag[0];
    if (!/\brel="alternate"/i.test(t) || !/\btype="text\/markdown"/i.test(t)) continue;
    return t.match(/\bhref="([^"]+)"/i)?.[1] ?? null;
  }
  return null;
}

/** @param {string} dir @returns {string[]} */
function pages(dir) {
  /** @type {string[]} */
  const out = [];
  for (const e of readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) out.push(...pages(p));
    else if (e.name === 'index.html') out.push(p);
  }
  return out;
}

function main() {
  if (!existsSync(DIST)) {
    console.error(`build-page-twins: ${DIST} not found; run the build first`);
    process.exit(1);
  }
  let written = 0;
  let own = 0;
  for (const file of pages(DIST)) {
    const html = readFileSync(file, 'utf8');
    const twin = advertisedTwin(html);
    if (!twin) continue;
    if (!twin.startsWith('/') || twin.includes('..')) {
      throw new Error(`${file}: unexpected Markdown twin href ${twin}`);
    }
    const target = path.join(DIST, twin);
    if (existsSync(target)) {
      own++;
      continue;
    }
    const pathname = '/' + path.relative(DIST, path.dirname(file)).split(path.sep).join('/');
    const page = pathname === '/' ? '/' : `${pathname}/`;
    mkdirSync(path.dirname(target), { recursive: true });
    writeFileSync(target, pageTwinMarkdown(html, page));
    written++;
  }
  console.log(`build-page-twins: wrote ${written} Markdown twins (${own} pages render their own)`);
}

if (process.argv[1] && fileURLToPath(import.meta.url) === path.resolve(process.argv[1])) main();
