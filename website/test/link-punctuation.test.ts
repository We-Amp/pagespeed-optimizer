// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// link-punctuation.test.ts — the formatter writes a closing </a> and the
// punctuation after it on separate lines, which renders as "Privacy policy ."
// with the underline running into the gap. scripts/attach-link-punctuation.mjs
// closes that gap in the built pages (postbuild). Two layers:
//
//   1. Unit (always runs): the normalizer joins the pieces, moves whitespace
//      at the inner edges of <a>, <code> and <strong> to just outside them
//      (where it would otherwise be underlined or padded into the chip), and
//      leaves literal blocks alone.
//   2. Built output (runs after `npm run build`, skips itself otherwise, like
//      meta-length-gate.test.ts): no page has </a>, whitespace, then . , ; : ) ! ?
//      and no page has whitespace at the inner edge of those elements outside
//      literal blocks.

import { readFileSync, readdirSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { describe, it, expect } from 'vitest';
import { attachLinkPunctuation } from '../scripts/attach-link-punctuation.mjs';
import { fastestRunMs } from './lib/fastest-run';

const DIST = fileURLToPath(new URL('../dist/client', import.meta.url));
const GAP = /<\/(?:a|code)>\s+[.,;:)!?]/;
// A start tag of <a> or <strong> followed by whitespace, or whitespace followed
// by their end tag; for <code>, only an edge run that holds a line break (a
// space-only edge inside code is code text and stays).
const EDGE = new RegExp(
  [
    `<(?:a|strong)(?=[\\s/>])(?:[^>"']|"[^"]*"|'[^']*')*>[ \\t\\n\\r\\f]`,
    `[ \\t\\n\\r\\f]<\\/(?:a|strong)>`,
    `<code(?=[\\s/>])(?:[^>"']|"[^"]*"|'[^']*')*>[ \\t\\n\\r\\f]*\\n`,
    `\\n[ \\t\\n\\r\\f]*<\\/code>`,
  ].join('|'),
  'i',
);
// Comments and the elements whose content is literal text. They are replaced
// by a NUL, not removed, so a comment between a start tag and whitespace
// (`<a><!-- prettier-ignore -->\n<span>`) is not read as an edge.
const LITERAL = /<!--[\s\S]*?--!?>|<(pre|script|style|textarea)\b[\s\S]*?<\/\1\s*>/gi;

function htmlFiles(dir: string): string[] {
  return readdirSync(dir, { withFileTypes: true }).flatMap((e) => {
    const p = path.join(dir, e.name);
    return e.isDirectory() ? htmlFiles(p) : p.endsWith('.html') ? [p] : [];
  });
}

describe('attachLinkPunctuation (unit)', () => {
  it('joins a link and the punctuation after it, inside and outside the link', () => {
    const out = attachLinkPunctuation('<p>See <a href="/p/">\n  Privacy policy\n</a>\n.\n</p>');
    expect(out).toBe('<p>See \n  <a href="/p/">Privacy policy</a>.\n</p>');
  });

  it('leaves words after a link and literal blocks alone', () => {
    const html = '<a href="/x/">x</a> and <pre><a>y</a>\n.</pre>';
    expect(attachLinkPunctuation(html)).toBe(html);
  });

  it('joins inline code and the punctuation after it', () => {
    expect(attachLinkPunctuation('<code>--flag</code>\n.')).toBe('<code>--flag</code>.');
  });

  it('leaves pre blocks with attributes, unclosed pre and spaced closers alone', () => {
    for (const html of [
      '<pre class="a b"><a>y</a>\n.</pre>',
      '<pre><a>y</a>\n.',
      '<script><a>y</a>\n.</script ><p>z</p>',
      '<pre><code>x</code>\n.</pre >',
      '<!-- a <style> mention --><a>y</a>.',
    ]) {
      expect(attachLinkPunctuation(html)).toBe(html);
    }
    expect(attachLinkPunctuation('<script>1</script ><a>y</a>\n.')).toBe(
      '<script>1</script ><a>y</a>.',
    );
  });

  it('does not let a tag named in a comment swallow the page', () => {
    expect(attachLinkPunctuation('<!-- <style> --><a>y</a>\n.')).toBe('<!-- <style> --><a>y</a>.');
  });

  it('ends a comment at --!> as well as -->', () => {
    const html = '<!-- <pre> --!><a>y</a>\n.';
    expect(attachLinkPunctuation(html)).toBe('<!-- <pre> --!><a>y</a>.');
    expect(attachLinkPunctuation('<!-- x --!><pre><a>y</a>\n.</pre>')).toBe(
      '<!-- x --!><pre><a>y</a>\n.</pre>',
    );
  });

  it('keeps a non-breaking space before punctuation', () => {
    const html = '<a href="/x/">x</a> .';
    expect(attachLinkPunctuation(html)).toBe(html);
  });

  it('handles a very long whitespace run quickly', () => {
    // Long enough that quadratic work takes far more than 500 ms, short enough
    // that the test then fails in seconds.
    const ws = ' '.repeat(60_000);
    const html = `<p>${ws}x</p>${ws}<a>y</a>${ws}.`;
    expect(fastestRunMs(() => attachLinkPunctuation(html), 500)).toBeLessThan(500);
    expect(attachLinkPunctuation(html).endsWith('<a>y</a>.')).toBe(true);
  });
});

describe('moveEdgeWhitespace via attachLinkPunctuation (unit)', () => {
  it('moves whitespace at the edges of a link to just outside it', () => {
    const html =
      '<p>Lab and \n  <a href="/p/" class="u">\n    PageSpeed Insights\n  </a> \n  run</p>';
    expect(attachLinkPunctuation(html)).toBe(
      '<p>Lab and \n  \n    <a href="/p/" class="u">PageSpeed Insights</a>\n   \n  run</p>',
    );
  });

  it('keeps the word gap when there is no whitespace outside the element', () => {
    expect(attachLinkPunctuation('x<a href="/y/"> y </a>z')).toBe('x <a href="/y/">y</a> z');
    expect(attachLinkPunctuation('<li><a href="/y/">y\n</a><a href="/z/">\nz</a></li>')).toBe(
      '<li><a href="/y/">y</a>\n\n<a href="/z/">z</a></li>',
    );
  });

  it('never touches whitespace between words inside the element', () => {
    const html = '<a href="/x/">two\n  words</a> and <code>a  b</code> and <strong>c d</strong>';
    expect(attachLinkPunctuation(html)).toBe(html);
  });

  it('handles inline code, strong and nested elements', () => {
    expect(attachLinkPunctuation('with\n<code class="c">\n  curl -sI x</code> it')).toBe(
      'with\n\n  <code class="c">curl -sI x</code> it',
    );
    expect(attachLinkPunctuation('<strong>strongly </strong>encouraged')).toBe(
      '<strong>strongly</strong> encouraged',
    );
    expect(attachLinkPunctuation('<a href="/x/"><code>\n x\n</code></a>z')).toBe(
      '\n <a href="/x/"><code>x</code></a>\nz',
    );
  });

  it('keeps a space-only edge inside inline code: it is part of the code', () => {
    for (const html of [
      'a rule that ends in <code>$ </code> never matches',
      'the escape <code>\\3c </code>, then',
      'a heading starts with <code># </code>.',
      '<a href="/x/"><code> x </code></a>z',
    ]) {
      expect(attachLinkPunctuation(html)).toBe(html);
    }
    expect(attachLinkPunctuation('<code>\\3c </code>\n, then')).toBe('<code>\\3c </code>, then');
  });

  it('moves an edge run with a line break out of inline code', () => {
    expect(attachLinkPunctuation('<code>\n  x\n</code>')).toBe('\n  <code>x</code>\n');
    expect(attachLinkPunctuation('<a href="/x/">\n<code> x</code></a>')).toBe(
      '\n<a href="/x/"><code> x</code></a>',
    );
  });

  it('keeps a link and the punctuation after it together', () => {
    expect(attachLinkPunctuation('<a href="/x/">\n  x\n</a>\n.')).toBe('\n  <a href="/x/">x</a>.');
  });

  it('moves whitespace between nested start or end tags out with the rest', () => {
    expect(
      attachLinkPunctuation('<li><strong>\n  <a href="/i/">\n    #1514</a>\n</strong>\n  Fix</li>'),
    ).toBe('<li>\n  \n    <strong><a href="/i/">#1514</a></strong>\n\n  Fix</li>');
  });

  it('reads a > inside a quoted attribute value as part of the value', () => {
    expect(attachLinkPunctuation('<a title="a > b"> x</a>')).toBe(' <a title="a > b">x</a>');
  });

  it('leaves other elements, non-breaking spaces and literal blocks alone', () => {
    for (const html of [
      '<abbr> x </abbr><article> y </article><span> z </span><em> w </em>',
      '<a href="/x/">x\u00a0</a>',
      '<pre><code> x </code></pre>',
      '<pre class="a"><a href="/x/"> x </a></pre>',
      '<textarea> <a> x </a> </textarea>',
      '<script>"<a> x </a>"</script>',
      '<style>/* <a> x </a> */</style>',
      '<!-- <a> x </a> -->',
    ]) {
      expect(attachLinkPunctuation(html)).toBe(html);
    }
  });

  it('is idempotent', () => {
    const once = attachLinkPunctuation('<p>a <a href="/x/">\n x \n</a>\n, <code> y </code>)</p>');
    expect(attachLinkPunctuation(once)).toBe(once);
  });

  it('handles very long whitespace runs at element edges quickly', () => {
    const ws = ' '.repeat(60_000);
    const html = `<a>${ws}x${ws}</a>${ws}</b><code>${ws}`;
    expect(fastestRunMs(() => attachLinkPunctuation(html), 500)).toBeLessThan(500);
    expect(attachLinkPunctuation(html)).toBe(`${ws}<a>x</a>${ws}${ws}</b><code>${ws}`);
  });
});

describe.skipIf(!existsSync(DIST))('built pages (after npm run build)', () => {
  it('no page separates a link from the punctuation that follows it', () => {
    const offenders = htmlFiles(DIST).filter((f) => GAP.test(readFileSync(f, 'utf8')));
    expect(offenders.map((f) => path.relative(DIST, f))).toEqual([]);
  });

  it('no page has whitespace at the inner edge of a link, inline code or bold run', () => {
    const offenders = htmlFiles(DIST).filter((f) =>
      EDGE.test(readFileSync(f, 'utf8').replace(LITERAL, '\0')),
    );
    expect(offenders.map((f) => path.relative(DIST, f))).toEqual([]);
  });
});
