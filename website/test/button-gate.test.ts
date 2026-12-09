// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// button-gate.test.ts: every button in the page markup goes through
// src/components/Button.astro. A link or button in an .astro file may not
// set a .btn-* class itself, and may not hand-roll a button look: a cyan
// fill (bg-interactive with text-on-accent), a cyan tint (bg-interactive/NN; a card, rounded-card, may be tinted)
// or the 40px rounded-lg h-10 box (for the fill, a focus: or hover: variant, like the
// skip link's, is allowed). Script and style blocks are not
// scanned: client code that builds markup at run time uses the .btn-* classes
// directly, and stylesheets may select them.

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

describe('button gate', () => {
  const offenders: string[] = [];
  for (const file of astroFiles(srcDir)) {
    // Button itself, and QuickMessage, which cannot import it (see the
    // comment on its submit button).
    if (/[\\/](Button|QuickMessage)\.astro$/.test(file)) continue;
    for (const { tag, line } of controlTags(readFileSync(file, 'utf8'))) {
      const rel = `${path.relative(root, file)}:${line}`;
      if (/\bbtn-(primary|secondary|ghost|inverse)\b/.test(tag)) {
        offenders.push(`${rel} sets a .btn-* class; use <Button variant=...>`);
      } else if (/[\s"'`]bg-interactive[\s"'`]/.test(tag) && /[\s"'`]text-on-accent\b/.test(tag)) {
        offenders.push(`${rel} hand-rolls a cyan button; use <Button>`);
      } else if (/[\s"'`]bg-interactive\/\d/.test(tag) && !/\brounded-card\b/.test(tag)) {
        offenders.push(`${rel} hand-rolls a tinted cyan button; use <Button>`);
      } else if (/[\s"'`]rounded-lg[\s"'`]/.test(tag) && /[\s"'`]h-10[\s"'`]/.test(tag)) {
        offenders.push(`${rel} hand-rolls a 40px button; use <Button>`);
      }
    }
  }

  it('no link or button styles itself as a button', () => {
    expect(offenders).toEqual([]);
  });
});
