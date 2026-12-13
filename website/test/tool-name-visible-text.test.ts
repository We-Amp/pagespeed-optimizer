// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// tool-name-visible-text.test.ts — the AI readability tool has one public
// name, "AI readability checker". The former name survives only as a JSON-LD
// alternateName on /ai-readability/, so no visible text on a built page may
// carry it. Runs after `npm run build` and skips itself otherwise (like
// anchor-gate.test.ts). Visible text here is the page HTML without <script>,
// <style> and <template> elements, tags and attributes. A link to the tool
// also carries the full name: "AI readability check" alone is not a link text.

import { readFileSync, readdirSync, existsSync, statSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { describe, it, expect } from 'vitest';

const WEBSITE_ROOT = fileURLToPath(new URL('..', import.meta.url));
const DIST = path.join(WEBSITE_ROOT, 'dist/client');
const RETIRED_NAME = /RenderPeek/i;

const BUILT = existsSync(DIST);
if (!BUILT) {
  console.warn(
    `[tool-name-visible-text] built output not found at ${DIST} — skipping. Run \`npm run build\` first.`,
  );
}

function pages(dir: string): string[] {
  const out: string[] = [];
  for (const name of readdirSync(dir)) {
    const full = path.join(dir, name);
    if (statSync(full).isDirectory()) {
      if (path.relative(DIST, full) !== '1.0') out.push(...pages(full));
    } else if (name.endsWith('.html')) out.push(full);
  }
  return out;
}

function visibleText(html: string): string {
  return html
    .replace(/<(script|style|template)\b[\s\S]*?<\/\1>/gi, ' ')
    .replace(/<!--[\s\S]*?-->/g, ' ')
    .replace(/<[^>]*>/g, ' ');
}

describe.skipIf(!BUILT)('built pages: the retired tool name is not visible', () => {
  it('no visible text names the retired tool name', () => {
    const offenders = pages(DIST)
      .filter((file) => RETIRED_NAME.test(visibleText(readFileSync(file, 'utf8'))))
      .map((file) => path.relative(DIST, file));
    expect(offenders).toEqual([]);
  });

  it('no link names the tool without the full name', () => {
    const SHORT_NAME_LINK = />\s*AI readability check(?!er)\b[^<]*<\/a>/i;
    const offenders = pages(DIST)
      .filter((file) => SHORT_NAME_LINK.test(readFileSync(file, 'utf8')))
      .map((file) => path.relative(DIST, file));
    expect(offenders).toEqual([]);
  });
});
