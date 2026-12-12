// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * rehype plugin: the text of every h2, h3 and h4 that has an id becomes a
 * link to that heading, rendered into the HTML at build time.
 *
 *   <h2 id="roll-back"><a class="heading-link" href="#roll-back">Roll back</a></h2>
 *
 * The same markup comes from src/components/SectionHeading.astro on the
 * template pages, and `npm run check:content` (check-built-content.mjs, rule
 * heading-link) fails the build when a section heading in <main> lacks it.
 *
 * History, so the next change keeps all three properties:
 *
 *   - The "#" hint is CSS generated content (`.heading-link::after` in
 *     global.css), never a text node. An earlier permalink put a "#" inside
 *     the heading, and every copy, reader mode view, crawler text and
 *     Markdown copy of the page read "Roll back#".
 *   - The heading is named by its text, once. The permalink that followed
 *     was a separate, labelled link inside the heading, which needed extra
 *     markup so screen readers did not read the heading name twice. With the
 *     text inside the link there is one name and no extra markup.
 *   - The heading text itself is the link. The separate permalink was a
 *     small target that appeared only on hover, so readers who clicked the
 *     heading text got nothing and took the "#" for a broken link.
 *
 * Rendering it here instead of from a client script means the link is in the
 * HTML as served: it works without JavaScript and does not depend on a script
 * running after an optimizer has rewritten the page.
 *
 * Runs on every Markdown and MDX page (all content collections), after
 * rehypeHeadingIds (listed before this plugin in astro.config), so every
 * heading already has the id the page's table of contents links to.
 */

const LEVELS = new Set(['h2', 'h3', 'h4']);

/** The class of the link that wraps a heading's text. */
export const HEADING_LINK_CLASS = 'heading-link';

/** @param {import('hast').Nodes} node @param {(el: import('hast').Element) => void} fn */
function eachElement(node, fn) {
  if (node.type === 'element') fn(node);
  if ('children' in node) for (const c of node.children) eachElement(c, fn);
}

/** @param {import('hast').Nodes} node @returns {boolean} */
function hasLink(node) {
  if (node.type === 'element' && node.tagName === 'a') return true;
  return 'children' in node && node.children.some(hasLink);
}

/** @param {import('hast').Nodes} node @returns {boolean} */
function hasText(node) {
  if (node.type === 'text') return node.value.trim() !== '';
  return 'children' in node && node.children.some(hasText);
}

/**
 * Wrap one heading's content in a link to the heading. Exported for the unit
 * test. A heading without an id or text, or one that already holds a link
 * (an author-written link, or a second run), is left as written.
 * @param {import('hast').Element} h
 */
export function linkHeading(h) {
  const id = h.properties?.id;
  if (typeof id !== 'string' || id === '') return;
  if (!hasText(h) || hasLink(h)) return;
  h.children = [
    {
      type: 'element',
      tagName: 'a',
      properties: { className: [HEADING_LINK_CLASS], href: `#${id}` },
      children: h.children,
    },
  ];
}

export default function rehypeHeadingAnchors() {
  /** @param {import('hast').Root} tree */
  return (tree) => {
    eachElement(tree, (el) => {
      if (LEVELS.has(el.tagName)) linkHeading(el);
    });
  };
}
