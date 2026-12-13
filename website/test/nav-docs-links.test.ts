// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// nav-docs-links.test.ts: the header Docs menu is built from the docs
// collection (src/lib/docs-nav.ts, docsMenuGroups), so it uses the sidebar's
// group names and order and can only link pages that exist. These tests pin
// that, and check the real collection: every page marked `menu: true` has a
// group, and every sidebar group has a place in the menu.

import { readdirSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { describe, it, expect } from 'vitest';
import { docsGroupId, docsMenuGroups, docsNavGroups, type DocsNavEntry } from '../src/lib/docs-nav';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');

const entry = (id: string, order: number, group: string, menu?: boolean): DocsNavEntry => ({
  id,
  data: { title: id, order, group, menu },
});

describe('docsMenuGroups', () => {
  const docs = [
    entry('getting-started', 1, 'Start here', true),
    entry('install-a', 2, 'Install', true),
    entry('install-b', 3, 'Install'),
    entry('install-c', 4, 'Install', true),
    entry('filter-selection', 5, 'Filters'),
    entry('image-filters', 6, 'Filters'),
    entry('deployment', 7, 'Operate'),
    entry('monitoring', 8, 'Operate'),
  ];
  const menu = docsMenuGroups(docs);

  it('keeps the sidebar groups, names and order', () => {
    expect(menu.map((g) => g.label)).toEqual(docsNavGroups(docs).map((g) => g.label));
  });

  it('lists the marked pages and counts the whole group', () => {
    const install = menu.find((g) => g.label === 'Install')!;
    expect(install.items.map((i) => i.key)).toEqual(['install-a', 'install-c']);
    expect(install.total).toBe(3);
    expect(install.id).toBe('install');
  });

  it('always lists the filter reference', () => {
    const filters = menu.find((g) => g.label === 'Filters')!;
    expect(filters.items.map((i) => i.href)).toEqual(['/docs/filters/']);
    expect(filters.total).toBe(3);
  });

  it('shows the first page of a group with no marked page', () => {
    const operate = menu.find((g) => g.label === 'Operate')!;
    expect(operate.items.map((i) => i.key)).toEqual(['deployment']);
  });

  it('builds hub anchors from group names', () => {
    expect(docsGroupId('Upgrade and migrate')).toBe('upgrade-and-migrate');
    expect(docsGroupId('Start here')).toBe('start-here');
  });
});

describe('docs marked for the header menu', () => {
  const dir = path.join(root, 'src/content/docs');
  const front = readdirSync(dir)
    .filter((f) => /\.mdx?$/.test(f))
    .map((f) => {
      const text = readFileSync(path.join(dir, f), 'utf8');
      const fm = text.split('\n---')[0];
      return {
        file: f,
        menu: /^menu: true$/m.test(fm),
        group: /^group: ['"]?(.+?)['"]?$/m.exec(fm)?.[1],
      };
    });

  it('finds marked pages', () => {
    expect(front.filter((d) => d.menu).length).toBeGreaterThanOrEqual(16);
  });

  for (const d of front.filter((x) => x.menu)) {
    it(`${d.file} has a group`, () => {
      expect(d.group).toBeTruthy();
    });
  }

  it('no group lists more than six pages in the menu', () => {
    const counts = new Map<string, number>();
    for (const d of front.filter((x) => x.menu)) {
      counts.set(d.group!, (counts.get(d.group!) ?? 0) + 1);
    }
    for (const [group, n] of counts) expect(n, group).toBeLessThanOrEqual(6);
  });
});
