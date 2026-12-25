// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// check-nginxorg-version.mjs — the installation guide names the nginx.org
// nginx version that the module's nginx.org packages are built for.
//
//   node scripts/check-nginxorg-version.mjs --module-src <mod_pagespeed checkout>
//       --release <vX.Y.Z> --tags <file with release tags, one per line>
//
// The version is the NGINXORG_VERSION default in tools/ci/release_nginx.sh of
// the module source at the pinned tag, or a later one that was published for
// the same module release (tag nginxorg-v<module>-ngx<nginx>[-r<n>]). Each form
// below must occur in docs/installation-module.md, and all must name the same
// version. Exits 1 with path:line for each wrong version, and when a form is
// gone (then update FORMS here). A guide that names an older published version
// than the newest gets a warning only: publishing a package must not fail
// website changes that have nothing to do with it.

import { readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const V = String.raw`(\d+\.\d+\.\d+)`;
const FORMS = [
  ['ngxX.Y.Z package version', new RegExp(`ngx${V}`, 'g')],
  ['nginx = 2:X.Y.Z requirement', new RegExp(String.raw`nginx = \d+:${V}`, 'g')],
  ['FROM nginx:X.Y.Z line', new RegExp(`^\\s*FROM\\s+nginx:${V}`, 'g')],
  ["nginx.org's stable nginx, X.Y.Z", new RegExp(`stable nginx, ${V}`, 'g')],
  [
    'nginx-module-pagespeed-nginxorg table row',
    new RegExp(String.raw`^\|[^|]*nginx-module-pagespeed-nginxorg[^|]*\|\s*${V}`, 'g'),
  ],
];

export function packagedVersion(lane) {
  const found = new Set(
    [...lane.matchAll(/NGINXORG_VERSION:-(\d+\.\d+\.\d+)\}/g)].map((m) => m[1]),
  );
  if (found.size !== 1) {
    throw new Error(
      `release_nginx.sh must have one NGINXORG_VERSION default, got '${[...found].join(' ')}'`,
    );
  }
  return [...found][0];
}

const byVersion = (a, b) => a.localeCompare(b, 'en', { numeric: true });

/** The versions packages exist for, oldest first. */
export function publishedVersions(packaged, release, tags) {
  const prefix = `nginxorg-${release}-ngx`;
  const rebuilt = tags
    .split(/\s+/)
    .filter((tag) => tag.startsWith(prefix))
    .map((tag) => tag.slice(prefix.length).replace(/-r\d+$/, ''))
    .filter((v) => /^\d+\.\d+\.\d+$/.test(v));
  return [...new Set([packaged, ...rebuilt])].sort(byVersion);
}

/** The version the guide has to name everywhere: its own, if published. */
export function expectedVersion(guide, published) {
  const named = guide.match(new RegExp(`stable nginx, ${V}`))?.[1];
  return published.includes(named) ? named : published.at(-1);
}

export function checkGuide(guide, want) {
  const problems = [];
  const lines = guide.split('\n');
  for (const [name, pattern] of FORMS) {
    let seen = 0;
    lines.forEach((line, i) => {
      for (const m of line.matchAll(pattern)) {
        seen++;
        if (m[1] !== want) {
          problems.push(`${i + 1}: ${name} names ${m[1]}, the packages are built for ${want}`);
        }
      }
    });
    if (seen === 0) problems.push(`1: no ${name} found`);
  }
  return problems;
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const arg = (name) => {
    const at = process.argv.indexOf(name);
    return at > 0 ? process.argv[at + 1] : undefined;
  };
  const src = arg('--module-src');
  const release = arg('--release');
  const tags = arg('--tags');
  if (!src || !release || !tags) {
    console.error(
      'usage: check-nginxorg-version.mjs --module-src <dir> --release <vX.Y.Z> --tags <file>',
    );
    process.exit(1);
  }
  const doc = 'src/content/docs/installation-module.md';
  const root = join(dirname(fileURLToPath(import.meta.url)), '..');
  const guide = readFileSync(join(root, doc), 'utf8');
  const packaged = packagedVersion(readFileSync(join(src, 'tools/ci/release_nginx.sh'), 'utf8'));
  const published = publishedVersions(packaged, release, readFileSync(tags, 'utf8'));
  const want = expectedVersion(guide, published);
  const problems = checkGuide(guide, want);
  for (const p of problems) console.error(`website/${doc}:${p}`);
  if (problems.length > 0) process.exit(1);
  if (want !== published.at(-1)) {
    console.log(
      `::warning file=website/${doc}::packages for nginx ${published.at(-1)} are published; the guide names ${want}`,
    );
  }
  console.log(`check-nginxorg-version: ok (nginx ${want})`);
}
