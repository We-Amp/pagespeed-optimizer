// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * rehype plugin: let a long code value in a table cell wrap at its punctuation.
 *
 * In a table, code keeps each word whole (global.css), so a value without
 * spaces, such as an Accept header or a path, makes its column as wide as the
 * value and pushes the next columns out of the table's box. A `<wbr>` after
 * `,` `/` `;` `=` and `.` gives such a value places to wrap. It adds no text, so
 * a copied value is unchanged. Short values are left alone.
 */

const LONGEST_WHOLE = 24;

/** @param {any} node */
const text = (node) =>
  node.type === 'text' ? node.value : (node.children ?? []).map(text).join('');

/** @param {any} node */
function addBreaks(node) {
  node.children = node.children.flatMap((/** @type {any} */ child) => {
    if (child.type !== 'text') {
      if (child.children) addBreaks(child);
      return [child];
    }
    return child.value
      .split(/(?<=[,/;=.])(?=[^\s,/;=.])/)
      .flatMap((/** @type {string} */ value, /** @type {number} */ i) => [
        ...(i ? [{ type: 'element', tagName: 'wbr', properties: {}, children: [] }] : []),
        { type: 'text', value },
      ]);
  });
}

export default function rehypeTableCodeBreaks() {
  return (/** @type {any} */ tree) => {
    const walk = (/** @type {any} */ node, /** @type {boolean} */ inCell) => {
      if (inCell && node.tagName === 'code') {
        const longest = Math.max(
          ...text(node)
            .split(/\s+/)
            .map((/** @type {string} */ w) => w.length),
        );
        if (longest > LONGEST_WHOLE) addBreaks(node);
        return;
      }
      const cell = inCell || node.tagName === 'td' || node.tagName === 'th';
      for (const child of node.children ?? []) walk(child, cell);
    };
    walk(tree, false);
  };
}
