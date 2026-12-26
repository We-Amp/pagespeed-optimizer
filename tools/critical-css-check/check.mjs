// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Visits an ordinary page until its critical CSS is inlined, then compares it
// with the same page straight from the origin.  Fails when the block never
// comes, when a stylesheet is not deferred, or when the page looks different.
import { createRequire } from 'node:module';
import { lookup } from 'node:dns/promises';
import { writeFileSync } from 'node:fs';

const { chromium } = createRequire('/tmp/pw/')('playwright');

const PAGE = process.env.PAGE_URL ?? 'http://shop.test:8080/';
const PLAIN = 'http://plain.test/';
const STYLESHEETS = ['/base.css', '/shop.css'];
const WAIT_MS = 180_000;
const MAX_DIFFERENT = 0.005; // the product's own threshold

const failures = [];
const expect = (ok, what) => {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`);
  if (!ok) failures.push(what);
};
const count = (text, part) => text.split(part).length - 1;

const nginx = (await lookup('nginx')).address;
const origin = (await lookup('origin')).address;
const browser = await chromium.launch({
  args: [`--host-resolver-rules=MAP shop.test ${nginx}, MAP plain.test ${origin}`],
});

// Every visit is a new visitor without cookies.
async function visit(url, width, inspect) {
  const context = await browser.newContext({ viewport: { width, height: 800 } });
  const page = await context.newPage();
  const response = await page.goto(url, { waitUntil: 'load' });
  await page.waitForTimeout(400);
  const seen = {
    status: response.headers()['x-pagespeed'],
    html: await response.text(),
    screen: await page.screenshot(),
    whole: await page.screenshot({ fullPage: true }),
    extra: inspect ? await inspect(page) : undefined,
  };
  await context.close();
  return seen;
}

const canvas = await browser.newPage();
const different = (a, b) =>
  canvas.evaluate(
    async (sources) => {
      const [x, y] = await Promise.all(
        sources.map(async (source) => {
          const image = new Image();
          image.src = `data:image/png;base64,${source}`;
          await image.decode();
          const c = document.createElement('canvas');
          c.width = image.width;
          c.height = image.height;
          const g = c.getContext('2d');
          g.drawImage(image, 0, 0);
          return g.getImageData(0, 0, c.width, c.height);
        }),
      );
      if (x.width !== y.width || x.height !== y.height) return 1;
      let n = 0;
      for (let i = 0; i < x.data.length; i += 4) {
        if ([0, 1, 2].some((k) => Math.abs(x.data[i + k] - y.data[i + k]) > 2)) n++;
      }
      return n / (x.width * x.height);
    },
    [a.toString('base64'), b.toString('base64')],
  );

const start = Date.now();
let last;
do {
  last = await visit(PAGE, 1280);
  if (count(last.html, 'data-pagespeed-critical') > 0) break;
  await new Promise((resolve) => setTimeout(resolve, 5000));
} while (Date.now() - start < WAIT_MS);
console.log(`waited ${Math.round((Date.now() - start) / 1000)} s`);
writeFileSync('/out/page.html', last.html);

expect(last.status === 'HIT', `the page comes from the cache (${last.status})`);
expect(count(last.html, 'data-pagespeed-critical') === 1, 'one inlined critical CSS block');

for (const width of [1280, 390]) {
  const plain = await visit(PLAIN, width);
  const page = await visit(PAGE, width, async (p) => {
    // The state before the deferred stylesheets apply, then the same without
    // the inlined block.  The second one shows that the comparison can fail.
    const deferred = await p.evaluate(() => {
      const links = [...document.querySelectorAll('link[data-pagespeed-async]')];
      for (const link of links) link.media = 'print';
      return links.map((link) => link.getAttribute('href'));
    });
    const early = await p.screenshot();
    await p.evaluate(() => {
      for (const s of document.querySelectorAll('style[data-pagespeed-critical]')) s.remove();
    });
    return { deferred, early, bare: await p.screenshot() };
  });
  writeFileSync(`/out/${width}-page.png`, page.screen);
  writeFileSync(`/out/${width}-plain.png`, plain.screen);
  writeFileSync(`/out/${width}-early.png`, page.extra.early);
  const same = async (a, b, what) => {
    const d = await different(a, b);
    expect(d <= MAX_DIFFERENT, `${width}: ${what} (${(d * 100).toFixed(3)}% differs)`);
  };
  expect(
    JSON.stringify(page.extra.deferred) === JSON.stringify(STYLESHEETS),
    `${width}: both stylesheets are deferred (${page.extra.deferred.join(', ') || 'none'})`,
  );
  await same(page.screen, plain.screen, 'the first screen looks the same');
  await same(page.whole, plain.whole, 'the whole page looks the same');
  await same(page.extra.early, plain.screen, 'the same before the deferred stylesheets apply');
  const bare = await different(page.extra.bare, plain.screen);
  expect(bare > MAX_DIFFERENT, `${width}: it looks different without the inlined block`);
}

await browser.close();
console.log(failures.length ? `${failures.length} failed` : 'all good');
process.exit(failures.length ? 1 : 0);
