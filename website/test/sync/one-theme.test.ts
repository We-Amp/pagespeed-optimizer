// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// one-theme.test.ts: the site has one light theme, and its tokens live in one
// place, the @theme block of src/styles/global.css. Fails when a second theme
// comes back (a .dark block, a dark: utility, a prefers-color-scheme rule), or
// when a colour that has to be written out elsewhere (the browser bar, the web
// app manifest, the code theme) stops matching its token. Also computes the
// contrast of the text and control tokens on every ground they are used on.

import { readdirSync, readFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { describe, it, expect } from 'vitest';
import { codeTheme } from '../../src/lib/code-theme.mjs';

const ROOT = resolve(__dirname, '../..');
const read = (p: string) => readFileSync(join(ROOT, p), 'utf8');
const css = read('src/styles/global.css');

function token(name: string): string {
  const value = css.match(new RegExp(`--color-${name}:\\s*(#[0-9a-f]{6});`))?.[1];
  expect(value, `--color-${name} in global.css`).toBeDefined();
  return value as string;
}

function sources(dir: string): string[] {
  return readdirSync(join(ROOT, dir), { recursive: true, withFileTypes: true })
    .filter((e) => e.isFile() && /\.(astro|css|ts|mjs)$/.test(e.name))
    .filter((e) => !e.parentPath.includes('/content'))
    .map((e) => join(e.parentPath, e.name));
}

function luminance(hex: string): number {
  const [r, g, b] = [1, 3, 5].map((i) => {
    const c = parseInt(hex.slice(i, i + 2), 16) / 255;
    return c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4;
  });
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}
function contrast(a: string, b: string): number {
  const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x);
  return (hi + 0.05) / (lo + 0.05);
}

describe('one light theme', () => {
  it('no source file styles a second theme', () => {
    const offenders = sources('src').filter((file) => {
      const text = readFileSync(file, 'utf8');
      return /["'\s`]dark:[a-z[]|\.dark\b|prefers-color-scheme/.test(text);
    });
    expect(offenders).toEqual([]);
  });

  it('declares a light colour scheme and paints the browser bar in the brand colour', () => {
    const head = read('src/layouts/parts/HeadMeta.astro');
    expect(head).toMatch(/<meta name="color-scheme" content="light"/);
    expect(head).toContain(`<meta name="theme-color" content="${token('brand')}"`);
    expect(JSON.parse(read('public/manifest.json')).theme_color).toBe(token('brand'));
  });

  it('the manifest names the icons with the version the page head uses', () => {
    const version = /ICON_VERSION = '([^']+)'/.exec(read('src/data/og-image.ts'))![1];
    const icons: { src: string }[] = JSON.parse(read('public/manifest.json')).icons;
    for (const { src } of icons) expect(src.split('?')[1], src).toBe(version);
  });

  it('the code theme uses the ink and secondary text tokens', () => {
    const colours = JSON.stringify(codeTheme.settings).match(/#[0-9a-f]{6}/g);
    expect([...new Set(colours)].sort()).toEqual([token('text-body'), token('text-muted')].sort());
  });

  it('text is at least 4.5:1 on every ground it is used on', () => {
    const grounds = ['bg-primary', 'bg-secondary', 'bg-recessed'];
    for (const text of ['text-body', 'text-muted', 'text-annotation', 'success', 'accent']) {
      for (const ground of grounds) {
        const c = contrast(token(text), token(ground));
        expect(c, `${text} on ${ground}`).toBeGreaterThanOrEqual(4.5);
      }
    }
    for (const text of ['text-body', 'on-brand-muted']) {
      expect(contrast(token(text), token('brand')), `${text} on brand`).toBeGreaterThanOrEqual(4.5);
    }
  });

  it('a control border is at least 3:1 on every ground', () => {
    for (const ground of ['bg-primary', 'bg-secondary', 'bg-recessed', 'brand']) {
      expect(contrast(token('control-border'), token(ground)), ground).toBeGreaterThanOrEqual(3);
    }
  });
});
