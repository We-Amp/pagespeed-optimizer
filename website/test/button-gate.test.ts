// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// button-gate.test.ts: every button in the page markup goes through
// src/components/Button.astro. A link or button in an .astro file may not
// set a .btn-* class itself, and may not hand-roll a button look:
//   - a cyan fill: bg-interactive with text-on-accent (a focus: or hover:
//     variant, like the skip link's, is allowed);
//   - a cyan tint: bg-interactive/NN (a card, rounded-card, may be tinted);
//   - the 40px box: rounded-lg with h-10.
// Script and style blocks are not scanned: client code that builds markup at
// run time uses the .btn-* classes directly, and stylesheets may select them.
// The fixture cases below pin each rule, including the share-bar buttons the
// first version of this gate let through.

import { readdirSync, readFileSync, statSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { describe, it, expect } from 'vitest';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const srcDir = path.join(root, 'src');

function astroFiles(dir: string): string[] {
  return readdirSync(dir).flatMap((name) => {
    const p = path.join(dir, name);
    if (statSync(p).isDirectory()) return astroFiles(p);
    return p.endsWith('.astro') ? [p] : [];
  });
}

/** Start tags of <a> and <button> elements, outside <script> and <style>. */
function controlTags(source: string): { tag: string; line: number }[] {
  const markup = source.replace(/<(script|style)\b[\s\S]*?<\/\1>/g, (m) =>
    m.replace(/[^\n]/g, ' '),
  );
  const tags: { tag: string; line: number }[] = [];
  for (const m of markup.matchAll(/<(a|button)\b[^>]*>/g)) {
    tags.push({ tag: m[0], line: markup.slice(0, m.index).split('\n').length });
  }
  return tags;
}

/** Why a link or button start tag styles itself as a button, or null. */
function problem(tag: string): string | null {
  if (/\bbtn-(primary|secondary|ghost|inverse)\b/.test(tag)) {
    return 'sets a .btn-* class; use <Button variant=...>';
  }
  if (/[\s"'`]bg-interactive[\s"'`]/.test(tag) && /[\s"'`]text-on-accent\b/.test(tag)) {
    return 'hand-rolls a cyan button; use <Button>';
  }
  if (/[\s"'`]bg-interactive\/\d/.test(tag) && !/\brounded-card\b/.test(tag)) {
    return 'hand-rolls a tinted cyan button; use <Button>';
  }
  if (/[\s"'`]rounded-lg[\s"'`]/.test(tag) && /[\s"'`]h-10[\s"'`]/.test(tag)) {
    return 'hand-rolls a 40px button; use <Button>';
  }
  return null;
}

/** The problems found in one .astro source. */
function scan(source: string): string[] {
  return controlTags(source).flatMap(({ tag, line }) => {
    const p = problem(tag);
    return p ? [`${line}: ${p}`] : [];
  });
}

describe('button gate rules', () => {
  // The share bar's Copy link button and network links before they moved to
  // Button: a tinted fill in a 40px rounded-lg box.
  const shareCopy =
    '<button type="button" data-share-copy class="order-first inline-flex h-10 w-full items-center justify-center gap-2 rounded-lg border border-interactive/30 bg-interactive/10 px-4 text-sm font-medium text-interactive">';
  const shareLink =
    '<a href="https://example.com/" class="inline-flex h-10 w-10 items-center justify-center rounded-lg border border-border bg-interactive/10 text-text-body">';

  it('flags a .btn-* class set by hand', () => {
    expect(scan('<a href="/x/" class="btn-primary">Go</a>')).toEqual([
      '1: sets a .btn-* class; use <Button variant=...>',
    ]);
  });

  it('flags a cyan fill, but not a focus: or hover: one', () => {
    expect(
      scan('<a href="/x/" class="rounded-md bg-interactive px-4 py-2 text-on-accent">Go</a>'),
    ).toEqual(['1: hand-rolls a cyan button; use <Button>']);
    expect(
      scan('<a href="#main" class="sr-only focus:bg-interactive focus:text-on-accent">Skip</a>'),
    ).toEqual([]);
  });

  it('flags a tinted cyan fill, but not a tinted card', () => {
    expect(scan('<a href="/x/" class="rounded-md bg-interactive/10 px-4 py-2">Go</a>')).toEqual([
      '1: hand-rolls a tinted cyan button; use <Button>',
    ]);
    expect(scan('<button type="button" class="px-3 bg-interactive/20">Go</button>')).toEqual([
      '1: hand-rolls a tinted cyan button; use <Button>',
    ]);
    expect(
      scan('<a href="/x/" class="block rounded-card border bg-interactive/10 p-6">Card</a>'),
    ).toEqual([]);
    // The plain wash token is not a tint utility.
    expect(scan('<a href="/x/" class="rounded-md bg-interactive-wash px-2">Go</a>')).toEqual([]);
  });

  it('flags the 40px rounded-lg h-10 box, but not either class alone', () => {
    expect(
      scan('<button type="button" class="inline-flex h-10 rounded-lg border px-4">Go</button>'),
    ).toEqual(['1: hand-rolls a 40px button; use <Button>']);
    expect(scan('<a href="/x/" class="block rounded-lg border p-4">Card</a>')).toEqual([]);
    expect(scan('<a href="/x/" class="inline-flex h-10 w-10 rounded-full">o</a>')).toEqual([]);
    expect(scan('<div class="h-10 rounded-lg bg-interactive/10"></div>')).toEqual([]);
  });

  it('catches the old share-bar buttons', () => {
    expect(scan(shareCopy)).toEqual(['1: hand-rolls a tinted cyan button; use <Button>']);
    expect(scan(shareLink)).toEqual(['1: hand-rolls a tinted cyan button; use <Button>']);
    expect(scan(shareLink.replace(' bg-interactive/10', ''))).toEqual([
      '1: hand-rolls a 40px button; use <Button>',
    ]);
  });

  it('skips script and style blocks, and reports source lines', () => {
    const source = [
      '<script>',
      '  el.innerHTML = \'<a class="btn-primary">x</a>\';',
      '</script>',
      '<a href="/x/" class="h-10 rounded-lg">Go</a>',
    ].join('\n');
    expect(scan(source)).toEqual(['4: hand-rolls a 40px button; use <Button>']);
  });
});

describe('button gate', () => {
  const offenders: string[] = [];
  for (const file of astroFiles(srcDir)) {
    // Button itself, and QuickMessage, which cannot import it (see the
    // comment on its submit button).
    if (/[\\/](Button|QuickMessage)\.astro$/.test(file)) continue;
    for (const p of scan(readFileSync(file, 'utf8'))) {
      offenders.push(`${path.relative(root, file)}:${p}`);
    }
  }

  it('no link or button styles itself as a button', () => {
    expect(offenders).toEqual([]);
  });
});
