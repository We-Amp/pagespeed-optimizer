// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Keep punctuation attached to the inline link or inline code it follows.
 *
 * The formatter puts every closing </a> on its own line and the sentence
 * punctuation after it on the next, so the HTML source holds
 * `</a>\n  .` and the page shows "Privacy policy ." with a gap, and the
 * underline running into it. The source cannot hold the adjacent form: the
 * formatter rewrites it on the next run. So the built pages are normalized
 * here, as part of `postbuild` and before the search index is built: the
 * whitespace between a link's end and a following . , ; : ) ! ? is removed, as
 * is trailing whitespace inside the link, which would be underlined.
 *
 * Inline <code> is rewritten the same way; the content of <pre>, <script>,
 * <style> and <textarea> is not.
 *
 * The same formatter puts a link's text on its own line, so most links hold
 * whitespace at both edges: `<a href="/x/">\n  PageSpeed Insights\n</a> run`.
 * The site builds with compressHTML off (see astro.config.mjs), so that
 * whitespace reaches the page, and where it is the first of its run it is
 * rendered inside the link: the underline runs past the last word. Whitespace
 * at the edges of an <a>, <code> or <strong> is therefore moved to just outside
 * the element, where it still separates the words but is not part of the
 * link, the code chip or the bold run. Nothing is removed, so a word gap is
 * never lost, and whitespace between words inside the element is untouched.
 */

import { readFileSync, writeFileSync, readdirSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const DIST = fileURLToPath(new URL('../dist/client', import.meta.url));

// ASCII whitespace only: a non-breaking space before punctuation is deliberate.
// The lookbehind makes a match start at the beginning of a whitespace run, so
// long runs stay linear.
const GAP = /(?<![ \t\n\r\f])[ \t\n\r\f]*<\/(a|code)>[ \t\n\r\f]+(?=[.,;:)!?])/g;

// The elements whose inner edges are normalized, and their start and end tags.
// Attribute values are quoted or bare, as in mark-code-untranslated.mjs, so a
// '>' inside a quoted value does not end the tag.
const INLINE = 'a|code|strong';
const WS = '[ \\t\\n\\r\\f]';
const START = `<(?:${INLINE})(?:${WS}+[^\\s"'=<>\`/]+(?:${WS}*=${WS}*(?:"[^"]*"|'[^']*'|[^\\s"'=<>\`]+))?)*${WS}*>`;
const END = `</(?:${INLINE})${WS}*>`;
// A run of start tags with only whitespace between them, then whitespace:
// all of it is at the leading edge of the innermost element.
const LEADING = new RegExp(`${START}(?:${WS}*${START})*${WS}*`, 'gi');
// Whitespace, then a run of end tags with only whitespace between them. The
// lookbehind makes a match start at the beginning of a whitespace run, so
// long runs stay linear, as in GAP.
const TRAILING = new RegExp(`(?<!${WS})${WS}*${END}(?:${WS}*${END})*`, 'gi');
const TAG = new RegExp(`(${START}|${END})`, 'i');

/** Split a match into its tags and its whitespace. @param {string} m */
const split = (m) => {
  const tags = [];
  const spaces = [];
  m.split(TAG).forEach((part, i) => (i % 2 ? tags : spaces).push(part));
  return { tags: tags.join(''), spaces: spaces.join('') };
};

/**
 * Move whitespace at the inner edges of <a>, <code> and <strong> to just
 * outside them, keeping every whitespace character. Text only: the caller
 * keeps literal regions out.
 * @param {string} text
 */
export function moveEdgeWhitespace(text) {
  return text
    .replace(LEADING, (m) => {
      const { tags, spaces } = split(m);
      return spaces + tags;
    })
    .replace(TRAILING, (m) => {
      const { tags, spaces } = split(m);
      return tags + spaces;
    });
}

const RAW_TEXT = ['pre', 'script', 'style', 'textarea'];

/** @param {string} c */
const isTagBoundary = (c) => c === '>' || c === '/' || c === ' ' || /[\t\n\r\f]/.test(c);

/** ASCII-only lowercasing, so indexes stay valid in the original string. */
const asciiLower = (/** @type {string} */ s) =>
  s.replace(/[A-Z]/g, (c) => String.fromCharCode(c.charCodeAt(0) + 32));

/**
 * End of the literal region that starts at `at`: a comment (up to --> or --!>)
 * or a raw-text element (through its closing tag). Returns -1 when `at` starts
 * neither. A region that is never closed runs to the end of the document.
 * Plain string scanning, no tag or comment regular expressions.
 * @param {string} html @param {string} lower @param {number} at
 */
function literalEnd(html, lower, at) {
  if (html.startsWith('<!--', at)) {
    const ends = [html.indexOf('-->', at + 4), html.indexOf('--!>', at + 4)].filter((i) => i >= 0);
    return ends.length
      ? Math.min(...ends) + (html[Math.min(...ends) + 2] === '>' ? 3 : 4)
      : html.length;
  }
  for (const name of RAW_TEXT) {
    if (!lower.startsWith(name, at + 1) || !isTagBoundary(html.charAt(at + 1 + name.length))) {
      continue;
    }
    const openEnd = html.indexOf('>', at);
    if (openEnd < 0) return html.length;
    for (
      let i = lower.indexOf(`</${name}`, openEnd);
      i >= 0;
      i = lower.indexOf(`</${name}`, i + 1)
    ) {
      if (isTagBoundary(html.charAt(i + 2 + name.length))) {
        const closeEnd = html.indexOf('>', i);
        return closeEnd < 0 ? html.length : closeEnd + 1;
      }
    }
    return html.length;
  }
  return -1;
}

/** @param {string} html */
export function attachLinkPunctuation(html) {
  const fix = (/** @type {string} */ text) => moveEdgeWhitespace(text).replace(GAP, '</$1>');
  const lower = asciiLower(html);
  let out = '';
  let pos = 0;
  for (let at = html.indexOf('<'); at >= 0; at = html.indexOf('<', at + 1)) {
    if (at < pos) continue;
    const end = literalEnd(html, lower, at);
    if (end < 0) continue;
    out += fix(html.slice(pos, at)) + html.slice(at, end);
    pos = end;
  }
  return out + fix(html.slice(pos));
}

/** @param {string} dir @returns {string[]} */
function htmlFiles(dir) {
  return readdirSync(dir, { withFileTypes: true }).flatMap((e) => {
    const p = path.join(dir, e.name);
    return e.isDirectory() ? htmlFiles(p) : p.endsWith('.html') ? [p] : [];
  });
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  if (!existsSync(DIST)) {
    console.error('attach-link-punctuation: no dist/client; run astro build first');
    process.exit(1);
  }
  let changed = 0;
  for (const file of htmlFiles(DIST)) {
    const before = readFileSync(file, 'utf8');
    const after = attachLinkPunctuation(before);
    if (after !== before) {
      writeFileSync(file, after);
      changed++;
    }
  }
  console.log(`attach-link-punctuation: normalized ${changed} pages`);
}
