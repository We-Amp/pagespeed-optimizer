// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Puts the home page's stylesheets in its HTML, as the last build step. Most
// first visits start there, and on a phone the two extra requests before the
// first paint cost more than the bytes they carry: about 0.2 s of Largest
// Contentful Paint (Lighthouse, mobile). The other pages keep the shared
// files, which the browser fetches once the home page has loaded, so the next
// page has them already.
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const LINK = /<link rel="stylesheet" href="(\/_astro\/[^"]+\.css)">/g;

// A plain <link rel="prefetch"> in the page would compete with the first paint.
// The script reads the file names from the inlined styles.
const PREFETCH_AFTER_LOAD = `<script>addEventListener('load',()=>{for(const s of document.querySelectorAll('style[data-href]'))document.head.append(Object.assign(document.createElement('link'),{rel:'prefetch',as:'style',href:s.dataset.href}))})</script>`;

/** Replaces every built stylesheet link in `html`; `read` returns a file's text. */
export function inlineStylesheets(html, read) {
  let count = 0;
  const page = html.replace(LINK, (_, href) => {
    const css = read(href);
    if (/<\/style/i.test(css)) throw new Error(`${href} cannot be inlined: it contains </style`);
    count += 1;
    return `<style data-href="${href}">${css}</style>`;
  });
  if (count === 0) throw new Error('no stylesheet link found');
  return page.replace('</body>', () => `${PREFETCH_AFTER_LOAD}</body>`);
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const client = fileURLToPath(new URL('../dist/client/', import.meta.url));
  const file = join(client, 'index.html');
  const html = readFileSync(file, 'utf8');
  writeFileSync(
    file,
    inlineStylesheets(html, (href) => readFileSync(join(client, href), 'utf8')),
  );
  console.log('inline-home-css: the home page carries its own styles');
}
