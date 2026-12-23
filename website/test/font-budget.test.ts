// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// font-budget.test.ts — guards the two font decisions that keep the mobile
// Lighthouse score and the layout stable:
//
//   1. The self-hosted Archivo subset stays small. It is preloaded on every page,
//      so its bytes sit on the critical path of the largest contentful paint.
//      The budget is the shipped size plus 10%; a regenerated subset that grows
//      past it (a wider character set, a restored weight range, an extra
//      layout feature) has to be a deliberate decision, made here.
//   2. The web fonts are build assets (src/assets/fonts/), so the build serves
//      them from hashed /_astro/ URLs that are cached for a year. The preloads
//      in the page head and the @font-face rules must name the same file, or
//      the browser fetches each font twice.
//   3. global.css carries metric-matched fallback faces for Archivo and
//      JetBrains Mono, and the font stacks name them right after the web font, so the
//      swap from the local fallback to the web font does not shift text.

import { existsSync, readdirSync, readFileSync, statSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { describe, it, expect } from 'vitest';

const path = (rel: string) => fileURLToPath(new URL(rel, import.meta.url));
const css = readFileSync(path('../src/styles/global.css'), 'utf8');

// 53,732 and 13,472 bytes shipped, times 1.1. Together the two preloads are
// 67 KB; the three files they replaced were 72 KB.
const SANS_BUDGET_BYTES = 59_105;
const MONO_BUDGET_BYTES = 14_819;

function fontFace(family: string): string {
  const faces = css.match(/@font-face\s*\{[^}]*\}/g) ?? [];
  const face = faces.find((f) => new RegExp(`font-family:\\s*'${family}'`).test(f));
  expect(face, `@font-face for '${family}' in global.css`).toBeDefined();
  return face as string;
}

describe('font subset budget', () => {
  it('the Archivo woff2 stays under budget', () => {
    const size = statSync(path('../src/assets/fonts/archivo-variable-subset.woff2')).size;
    expect(size).toBeLessThanOrEqual(SANS_BUDGET_BYTES);
  });

  it('the JetBrains Mono woff2 stays under budget', () => {
    const size = statSync(path('../src/assets/fonts/jetbrains-mono-variable-subset.woff2')).size;
    expect(size).toBeLessThanOrEqual(MONO_BUDGET_BYTES);
  });

  // The second Archivo file (other Latin letters and signs) is not preloaded
  // and carries its own unicode-range, so a page without them never asks.
  it('both Archivo faces are limited by unicode-range', () => {
    const faces = (css.match(/@font-face\s*\{[^}]*\}/g) ?? []).filter((f) =>
      /font-family:\s*'Archivo';/.test(f),
    );
    expect(faces.length).toBe(2);
    for (const face of faces) expect(face).toMatch(/unicode-range:/);
  });
});

const CSS_FILE = path('../src/styles/global.css');
const HEAD_FILE = path('../src/layouts/parts/HeadMeta.astro');
const FONTS_DIR = path('../src/assets/fonts');

// The file each web-font @font-face loads, resolved the way the build does.
function faceFiles(): string[] {
  const faces = (css.match(/@font-face\s*\{[^}]*\}/g) ?? []).filter((f) => /url\(/.test(f));
  return faces.map((f) => {
    const url = f.match(/url\('([^']+)'\)/)?.[1];
    expect(url, f).toBeDefined();
    return resolve(dirname(CSS_FILE), url as string);
  });
}

describe('hashed font URLs', () => {
  const head = readFileSync(HEAD_FILE, 'utf8');
  // Each preload's href is an imported asset URL: `href={name}` with
  // `import name from '<file>?url'`.
  const preloads = [...head.matchAll(/<link\s+rel="preload"([^>]*)\/>/g)]
    .map((m) => m[1])
    .filter((attrs) => /as="font"/.test(attrs));

  it('every @font-face loads a build asset, not a file under public/', () => {
    const files = faceFiles();
    expect(files.length).toBe(3);
    for (const file of files) {
      expect(dirname(file)).toBe(FONTS_DIR);
      expect(existsSync(file), file).toBe(true);
    }
  });

  it('every font preload names a file an @font-face loads, with crossorigin', () => {
    expect(preloads.length).toBe(2);
    const faces = faceFiles();
    for (const attrs of preloads) {
      expect(attrs).toMatch(/\scrossorigin(\s|$)/);
      expect(attrs).toContain('type="font/woff2"');
      const name = attrs.match(/href=\{(\w+)\}/)?.[1];
      expect(name, `preload href is an imported URL: ${attrs}`).toBeDefined();
      const spec = head.match(new RegExp(`import\\s+${name}\\s+from\\s+'([^']+)\\?url';`))?.[1];
      expect(spec, `import of ${name}`).toBeDefined();
      expect(faces).toContain(resolve(dirname(HEAD_FILE), spec as string));
    }
  });

  // The preloaded pair is a deliberate choice: swapping a file (say the
  // second Archivo file for the first) keeps the URLs matched but preloads the wrong face.
  it('the preloads are Archivo and JetBrains Mono, exactly', () => {
    const files = preloads.map((attrs) => {
      const name = attrs.match(/href=\{(\w+)\}/)?.[1];
      const spec = head.match(new RegExp(`import\\s+${name}\\s+from\\s+'([^']+)\\?url';`))?.[1];
      return resolve(dirname(HEAD_FILE), spec as string).slice(FONTS_DIR.length + 1);
    });
    expect(files.sort()).toEqual([
      'archivo-variable-subset.woff2',
      'jetbrains-mono-variable-subset.woff2',
    ]);
  });

  // After a build (CI's unit job runs without one, so this skips there): the
  // page and the stylesheet name the same hashed URLs, and nothing asks for
  // the old unhashed /fonts/ paths. Not the home page: that one carries its
  // styles in the HTML (scripts/inline-home-css.mjs).
  const distIndex = path('../dist/client/pricing/index.html');
  it.skipIf(!existsSync(distIndex))('the built page preloads the URLs its stylesheet loads', () => {
    const html = readFileSync(distIndex, 'utf8');
    const hrefs = [...html.matchAll(/<link rel="preload" href="([^"]+)" as="font"[^>]*>/g)].map(
      (m) => m[1],
    );
    expect(hrefs.length).toBe(2);
    const sheets = [...html.matchAll(/<link rel="stylesheet" href="([^"]+\.css)"/g)].map((m) =>
      readFileSync(path(`../dist/client${m[1]}`), 'utf8'),
    );
    const urls = new Set(
      sheets.flatMap((s) => [...s.matchAll(/url\(([^)]+\.woff2)\)/g)].map((m) => m[1])),
    );
    expect(urls.size).toBe(3);
    for (const url of [...hrefs, ...urls]) {
      expect(url).toMatch(/^\/_astro\/[\w-]+\.[\w-]{8}\.woff2$/);
      expect(existsSync(path(`../dist/client${url}`)), url).toBe(true);
    }
    for (const href of hrefs) expect(urls).toContain(href);
    expect(html + sheets.join('')).not.toMatch(/\/fonts\/[\w-]+\.woff2/);
  });
});

describe('metric-matched font fallbacks', () => {
  for (const family of [
    'Archivo Fallback',
    'Archivo Fallback Roboto',
    'JetBrains Mono Fallback',
    'JetBrains Mono Fallback Liberation',
  ]) {
    it(`${family} carries size-adjust and the vertical metric overrides`, () => {
      const face = fontFace(family);
      expect(face).toMatch(/src:\s*local\(/);
      for (const descriptor of [
        'size-adjust',
        'ascent-override',
        'descent-override',
        'line-gap-override',
      ]) {
        expect(face, descriptor).toMatch(new RegExp(`${descriptor}:\\s*\\d+(\\.\\d+)?%`));
      }
    });
  }

  it('the fallbacks cover macOS, Windows, Linux and Android system fonts', () => {
    const sources = (family: string) => fontFace(family).match(/local\('([^']+)'\)/g) ?? [];
    const sans = [...sources('Archivo Fallback'), ...sources('Archivo Fallback Roboto')].join(' ');
    for (const local of ['Arial', 'Helvetica', 'Liberation Sans', 'Roboto']) {
      expect(sans).toContain(`local('${local}')`);
    }
    const mono = [
      ...sources('JetBrains Mono Fallback'),
      ...sources('JetBrains Mono Fallback Liberation'),
    ].join(' ');
    for (const local of ['Menlo', 'DejaVu Sans Mono', 'Liberation Mono', 'Droid Sans Mono']) {
      expect(mono).toContain(`local('${local}')`);
    }
  });

  it('the font stacks name the fallbacks right after their web font', () => {
    expect(css).toMatch(
      /--font-sans:\s*'Archivo',\s*'Archivo Fallback',\s*'Archivo Fallback Roboto',/,
    );
    expect(css).toMatch(
      /--font-mono:\s*'JetBrains Mono',\s*'JetBrains Mono Fallback',\s*'JetBrains Mono Fallback Liberation',/,
    );
  });

  it('the font licences ship next to the fonts', () => {
    for (const [file, holder] of [
      ['Archivo-OFL.txt', 'The Archivo Project Authors'],
      ['JetBrains-Mono-OFL.txt', 'The JetBrains Mono Project Authors'],
    ]) {
      const license = readFileSync(path(`../public/fonts/${file}`), 'utf8');
      expect(license).toContain(holder);
      expect(license).toContain('SIL OPEN FONT LICENSE Version 1.1');
    }
  });
});

// The mono face is one variable file, 400 to 600. The site uses its two ends;
// the class lists may not pair font-mono with font-medium, a third weight.
describe('JetBrains Mono weights', () => {
  it('global.css declares one face, 400 to 600', () => {
    const faces = (css.match(/@font-face\s*\{[^}]*\}/g) ?? []).filter((f) =>
      /font-family:\s*'JetBrains Mono'/.test(f),
    );
    const weights = faces.map((f) => f.match(/font-weight:\s*([\d ]+);/)?.[1]);
    expect(weights).toEqual(['400 600']);
  });

  it('no class list pairs font-mono with font-medium', () => {
    const offenders: string[] = [];
    const walk = (dir: string) => {
      for (const entry of readdirSync(dir, { withFileTypes: true })) {
        const full = `${dir}/${entry.name}`;
        if (entry.isDirectory()) walk(full);
        else if (/\.(astro|ts|mjs)$/.test(entry.name)) {
          const text = readFileSync(full, 'utf8');
          for (const m of text.matchAll(/class(?:Name)?=["'`]([^"'`]*)["'`]/g)) {
            const classes = m[1].split(/\s+/);
            if (classes.includes('font-mono') && classes.includes('font-medium')) {
              offenders.push(`${full}: ${m[1]}`);
            }
          }
        }
      }
    };
    walk(path('../src'));
    expect(offenders).toEqual([]);
  });
});
