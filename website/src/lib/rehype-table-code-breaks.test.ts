// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { describe, expect, it } from 'vitest';
import rehypeTableCodeBreaks from './rehype-table-code-breaks.mjs';

const el = (tagName: string, ...children: any[]) => ({
  type: 'element',
  tagName,
  properties: {},
  children,
});
const text = (value: string) => ({ type: 'text', value });
const show = (n: any): string =>
  n.type === 'text' ? n.value : n.tagName === 'wbr' ? '|' : n.children.map(show).join('');
const run = (tree: any) => {
  rehypeTableCodeBreaks()(tree);
  return show(tree);
};

describe('rehypeTableCodeBreaks', () => {
  it('lets a long value in a cell wrap after punctuation, text unchanged', () => {
    const value = 'image/avif,image/webp,*/*;q=0.8';
    const shown = run(el('td', el('code', text(value))));
    expect(shown).toBe('image/|avif,|image/|webp,|*/|*;|q=|0.|8');
    expect(shown.replaceAll('|', '')).toBe(value);
  });

  it('leaves short values and code outside tables alone', () => {
    expect(run(el('td', el('code', text('image/avif'))))).toBe('image/avif');
    expect(run(el('p', el('code', text('/etc/nginx/modules-enabled/50-pagespeed.conf'))))).toBe(
      '/etc/nginx/modules-enabled/50-pagespeed.conf',
    );
  });
});
