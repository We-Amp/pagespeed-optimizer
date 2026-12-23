// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
import { existsSync, readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { inlineStylesheets } from '../scripts/inline-home-css.mjs';

const link = (name: string) => `<link rel="stylesheet" href="/_astro/${name}.css">`;

describe('inlineStylesheets', () => {
  it('replaces the links in place and in order, and prefetches the files after load', () => {
    const css: Record<string, string> = {
      '/_astro/a.css': "a::after{content:'$&'}",
      '/_astro/b.css': 'b{color:red}',
    };
    const html = `<head>${link('a')}<meta>${link('b')}</head><body></body>`;
    const out = inlineStylesheets(html, (href: string) => css[href]);
    expect(out).toContain(
      `<head><style data-href="/_astro/a.css">a::after{content:'$&'}</style><meta>` +
        '<style data-href="/_astro/b.css">b{color:red}</style></head>',
    );
    expect(out).toContain('of ["/_astro/a.css","/_astro/b.css"])');
    expect(out.endsWith('</script></body>')).toBe(true);
  });

  it('fails when there is nothing to inline, or the CSS would end the element', () => {
    expect(() => inlineStylesheets('<head></head>', () => '')).toThrow('no stylesheet');
    expect(() => inlineStylesheets(link('a'), () => '</style>')).toThrow('cannot be inlined');
  });
});

const home = new URL('../dist/client/index.html', import.meta.url);
describe.skipIf(!existsSync(home))('the built home page', () => {
  it('has no stylesheet to wait for', () => {
    expect(readFileSync(home, 'utf8')).not.toMatch(/<link[^>]+rel="stylesheet"/);
  });
});
