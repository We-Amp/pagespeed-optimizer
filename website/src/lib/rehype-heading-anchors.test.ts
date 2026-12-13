// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { describe, expect, it } from 'vitest';
import type { Element, ElementContent, Root } from 'hast';
import rehypeHeadingAnchors from './rehype-heading-anchors.mjs';

const t = (value: string) => ({ type: 'text' as const, value });
const h = (
  tagName: string,
  properties: Element['properties'],
  children: ElementContent[],
): Element => ({
  type: 'element',
  tagName,
  properties,
  children,
});

function run(children: ElementContent[]): Root {
  const tree: Root = { type: 'root', children };
  (rehypeHeadingAnchors() as (tree: Root) => void)(tree);
  return tree;
}

function textOf(node: Root | Root['children'][number]): string {
  if (node.type === 'text') return node.value;
  return 'children' in node ? node.children.map(textOf).join('') : '';
}

const link = (id: string, children: ElementContent[]) =>
  h('a', { className: ['heading-link'], href: `#${id}` }, children);

describe('rehypeHeadingAnchors', () => {
  it('makes the heading text a link to the heading', () => {
    const heading = h('h2', { id: 'roll-back' }, [t('Roll back')]);
    run([heading]);
    expect(heading).toEqual(h('h2', { id: 'roll-back' }, [link('roll-back', [t('Roll back')])]));
  });

  it('leaves the heading text exactly as written: no "#", no extra name markup', () => {
    const heading = h('h3', { id: 'x' }, [t('Use '), h('code', {}, [t('pagespeed on')])]);
    run([heading]);
    expect(textOf(heading)).toBe('Use pagespeed on');
    expect(heading.properties).toEqual({ id: 'x' });
    expect(heading.children).toEqual([link('x', [t('Use '), h('code', {}, [t('pagespeed on')])])]);
  });

  it('covers h2 to h4 with an id, nested anywhere, and nothing else', () => {
    const tree = run([
      h('h1', { id: 'a' }, [t('A')]),
      h('h2', { id: 'b' }, [t('B')]),
      h('div', {}, [h('h3', { id: 'c' }, [t('C')])]),
      h('h4', { id: 'd' }, [t('D')]),
      h('h5', { id: 'e' }, [t('E')]),
      h('h2', {}, [t('No id')]),
      h('h2', { id: 'empty' }, [t('  ')]),
    ]);
    expect(JSON.stringify(tree).match(/heading-link/g)?.length).toBe(3);
  });

  it('runs on every Markdown page, whatever its collection', () => {
    // The plugin no longer looks at the file path: docs, how-it-works, blog
    // and release notes all get the same markup.
    const heading = h('h2', { id: 'b' }, [t('B')]);
    const tree: Root = { type: 'root', children: [heading] };
    (rehypeHeadingAnchors() as (tree: Root, file: { path: string }) => void)(tree, {
      path: '/site/src/content/blog/p.md',
    });
    expect(heading.children).toEqual([link('b', [t('B')])]);
  });

  it('leaves a heading that already holds a link alone, and is idempotent', () => {
    const authored = h('h2', { id: 'b' }, [t('See '), h('a', { href: '/x/' }, [t('x')])]);
    const before = structuredClone(authored);
    run([authored]);
    expect(authored).toEqual(before);

    const heading = h('h2', { id: 'c' }, [t('C')]);
    run([heading]);
    run([heading]);
    expect(heading.children).toEqual([link('c', [t('C')])]);
  });
});
