#!/usr/bin/env node
// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Configuration-name drift check (npm run check:names).
 *
 * Fails when a blog post, docs page or how-it-works page names a module
 * directive, thin-module directive, worker flag or ASP.NET Core option that
 * the product does not have. The known names come from the generated
 * reference data in src/data/reference/ and the ASP.NET Core option classes;
 * the matcher and its rules are in scripts/lib/config-names.mjs.
 *
 * Intentional mentions of names that do not exist (migration tables, posts
 * about a removed feature, placeholders in syntax explanations) are listed in
 * scripts/config-names-allow.json, one entry per file and name, each with a
 * reason. An entry that no longer matches anything fails the check too, so
 * the list stays as small as the content allows.
 *
 * Needs no build: it reads the Markdown/MDX sources.
 */

import { readFileSync, readdirSync, statSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  checkSource,
  extractMentions,
  knownCounts,
  loadKnownNames,
  validateAllowlist,
} from './lib/config-names.mjs';

const WEBSITE_ROOT = fileURLToPath(new URL('..', import.meta.url));
const CONTENT_DIRS = ['src/content/blog', 'src/content/docs', 'src/content/how-it-works'];
const ALLOW_FILE = path.join(WEBSITE_ROOT, 'scripts/config-names-allow.json');

function walk(dir) {
  let out = [];
  for (const name of readdirSync(dir)) {
    const full = path.join(dir, name);
    if (statSync(full).isDirectory()) out = out.concat(walk(full));
    else if (/\.mdx?$/.test(name)) out.push(full);
  }
  return out;
}

const known = loadKnownNames(WEBSITE_ROOT);
const allow = JSON.parse(readFileSync(ALLOW_FILE, 'utf8')).entries;
const problems = validateAllowlist(allow);
const used = new Set();
const findings = [];
let files = 0;
let mentions = 0;
for (const dir of CONTENT_DIRS) {
  for (const abs of walk(path.join(WEBSITE_ROOT, dir)).sort()) {
    files++;
    const rel = path.relative(WEBSITE_ROOT, abs).split(path.sep).join('/');
    const src = readFileSync(abs, 'utf8');
    mentions += extractMentions(src, known).length;
    findings.push(...checkSource(rel, src, known, allow, used));
  }
}
const stale = allow.filter((e) => !used.has(e));

const counts = knownCounts(known);
const total = Object.values(counts).reduce((a, b) => a + b, 0);
console.log(
  `check:names: ${mentions} name mentions in ${files} files against ${total} known names ` +
    `(module directives ${counts.module}, thin-module directives ${counts.thin}, ` +
    `worker flags ${counts.flag}, ASP.NET options ${counts.aspnet}); ` +
    `${allow.length} allowlist entr${allow.length === 1 ? 'y' : 'ies'}`,
);

const label = {
  module: 'module directive',
  thin: 'thin-module directive',
  flag: 'worker flag',
  aspnet: 'ASP.NET option',
};
for (const f of findings) {
  console.error(`${f.file}:${f.line}: unknown ${label[f.kind]} "${f.name}" (${f.where})`);
}
for (const p of problems) console.error(`scripts/config-names-allow.json: ${p}`);
for (const e of stale) {
  console.error(
    `scripts/config-names-allow.json: stale entry (${e.file} ${e.kind} "${e.name}") matches nothing; remove it`,
  );
}
if (findings.length || problems.length || stale.length) {
  console.error(
    `check:names: ${findings.length} unknown name(s), ${problems.length} allowlist problem(s), ` +
      `${stale.length} stale allowlist entr${stale.length === 1 ? 'y' : 'ies'}. Fix the content, ` +
      'or, for an intentional historical mention, add an entry with a reason to ' +
      'scripts/config-names-allow.json.',
  );
  process.exit(1);
}
console.log('check:names: ok');
