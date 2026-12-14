// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Real-Chrome tests for the font preload walk (src/browser/font_candidate_walk.h).
//
// The walk relies on what Chrome exposes while every font request fails, so
// it is tested in Chrome under the analysis render's conditions: network
// offline, every request paused and failed unless the test serves it, and the
// document written into a blank tab with Page.setDocumentContent under an
// injected <base href>. The script bytes are extracted from the header, not
// copied, so these tests run what the worker runs.
//
// Run (needs the `playwright` package and a Chromium it can launch):
//   node --test tools/font-preload-walk/*.test.mjs
// CHROME_PATH selects the browser binary; otherwise Playwright's default.
// CI runs it in the Playwright image from the JS/TS unit-test job
// (.github/workflows/pipeline-pr.yml).

import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { dirname, join } from 'node:path';
import { after, before, describe, test } from 'node:test';
import { fileURLToPath } from 'node:url';

import { chromium } from 'playwright';

const HERE = dirname(fileURLToPath(import.meta.url));
// FONT_WALK_HEADER lets CI run a copy of this file from a directory that has
// `playwright` installed, the way the async-CSS probe does.
const HEADER = process.env.FONT_WALK_HEADER ||
  join(HERE, '..', '..', 'src', 'browser', 'font_candidate_walk.h');
const REPO = join(dirname(HEADER), '..', '..');

export function walkScript() {
  const src = readFileSync(HEADER, 'utf8');
  const marker = 'kFontCandidateWalkScript = R"JS(';
  const start = src.indexOf(marker);
  assert.ok(start >= 0, 'kFontCandidateWalkScript not found in the header');
  const end = src.indexOf(')JS"', start);
  assert.ok(end > start, 'unterminated raw string in the header');
  return src.slice(start + marker.length, end);
}

const WALK = walkScript();
const ORIGIN = 'https://fixture.test';

let browser;
before(async () => {
  browser = await chromium.launch({
    headless: true,
    ...(process.env.CHROME_PATH ? { executablePath: process.env.CHROME_PATH } : {}),
  });
});
after(async () => {
  await browser?.close();
});

// Render `body` and `css` the way the analysis does, then run the walk.
// `css` goes into <style data-pagespeed-inlined>, as the worker's inliner
// writes it (wrapped in @media). `head` is extra head markup. `served` maps
// URL -> [contentType, body] for requests the test answers; everything else
// fails. Returns the walk's output, the paused font requests and the
// document.fonts listing.
async function render({ css = '', head = '', body, served = {},
                        viewport = { width: 1280, height: 800 },
                        base = `${ORIGIN}/dir/page.html` }) {
  const html = `<!doctype html><html><head><meta charset="utf-8">
<base href="${base}">${head}
<style data-pagespeed-inlined>@media all{
${css}
}</style></head><body style="margin:0">${body}</body></html>`;
  const ctx = await browser.newContext({ viewport });
  try {
    const page = await ctx.newPage();
    const cdp = await ctx.newCDPSession(page);
    const fonts = [];
    cdp.on('Fetch.requestPaused', async (e) => {
      if (e.resourceType === 'Font') fonts.push(e.request.url);
      const hit = served[e.request.url];
      try {
        if (hit) {
          await cdp.send('Fetch.fulfillRequest', {
            requestId: e.requestId, responseCode: 200,
            responseHeaders: [{ name: 'Content-Type', value: hit[0] }],
            body: Buffer.from(hit[1]).toString('base64'),
          });
        } else {
          await cdp.send('Fetch.failRequest',
            { requestId: e.requestId, errorReason: 'BlockedByClient' });
        }
      } catch { /* the page went away */ }
    });
    await cdp.send('Network.enable');
    await cdp.send('Network.emulateNetworkConditions',
      { offline: true, latency: 0, downloadThroughput: -1, uploadThroughput: -1 });
    await cdp.send('Fetch.enable', { patterns: [{ urlPattern: '*' }] });
    await cdp.send('Page.enable');
    const tree = await cdp.send('Page.getFrameTree');
    await cdp.send('Page.setDocumentContent',
      { frameId: tree.frameTree.frame.id, html });
    await page.evaluate(() => document.fonts.ready);
    await page.waitForTimeout(200);
    const { walk, faces } = await page.evaluate(`(function() {
      var faces = [];
      document.fonts.forEach(function(f) {
        faces.push({family: f.family, weight: f.weight, style: f.style,
                    unicodeRange: f.unicodeRange, status: f.status});
      });
      return {walk: (${WALK})(), faces: faces};
    })()`);
    return { walk, faces, fonts, urls: walk.candidates.map((c) => c.url) };
  } finally {
    await ctx.close();
  }
}

const face = (family, url, extra = '') =>
  `@font-face{font-family:${family};src:url(${url}) format("woff2");${extra}}`;
const BELOW = 'style="margin-top:3000px"';

describe('the Chrome behaviour the walk relies on', () => {
  test('CSS-connected faces are listed, used ones "error", unused "unloaded"', async () => {
    const r = await render({
      css: face('Body', '/fonts/latin.woff2', 'unicode-range:U+0-FF') +
           face('Body', '/fonts/cyr.woff2', 'unicode-range:U+400-4FF') +
           face('Body', '/fonts/bold.woff2', 'font-weight:700') +
           'body{font-family:Body,sans-serif}',
      body: '<h1 style="font-weight:400">Hello</h1>',
    });
    const status = Object.fromEntries(
      r.faces.map((f) => [`${f.unicodeRange} ${f.weight}`, f.status]));
    assert.equal(r.faces.length, 3, JSON.stringify(r.faces));
    assert.equal(status['U+0-FF normal'], 'error');
    assert.equal(status['U+400-4FF normal'], 'unloaded');
    assert.equal(status['U+0-10FFFF 700'], 'unloaded');
    assert.deepEqual(r.fonts, [`${ORIGIN}/fonts/latin.woff2`]);
  });

  test('a sheet served to the opaque-origin document cannot be read', async () => {
    const r = await render({
      head: '<link rel="stylesheet" href="/css/ext.css">',
      served: { [`${ORIGIN}/css/ext.css`]: ['text/css',
        face('Ext', '/fonts/ext.woff2') + 'p{font-family:Ext}'] },
      body: '<p>External sheet text</p>',
    });
    // The face is used (its request was made) but cannot be joined to a rule.
    assert.deepEqual(r.fonts, [`${ORIGIN}/fonts/ext.woff2`]);
    assert.deepEqual(r.urls, []);
  });
});

describe('the walk', () => {
  test('names the face visible text above the fold is set in', async () => {
    const r = await render({
      css: face('Body', '/fonts/latin.woff2', 'unicode-range:U+0-FF') +
           face('Body', '/fonts/cyr.woff2', 'unicode-range:U+400-4FF') +
           'body{font-family:Body,sans-serif}',
      body: '<h1>Hello world</h1>',
    });
    assert.deepEqual(r.walk.candidates,
      [{ url: `${ORIGIN}/fonts/latin.woff2`, unicode_range: 'U+0-FF' }]);
  });

  test('drops a face used only below the fold, though its status is "error"', async () => {
    const r = await render({
      css: face('Top', '/fonts/top.woff2') + face('Low', '/fonts/low.woff2') +
           '.top{font-family:Top}.low{font-family:Low}',
      body: `<p class="top">Top</p><p class="low" ${BELOW}>Below</p>`,
    });
    const low = r.faces.find((f) => f.family === 'Low');
    assert.equal(low.status, 'error', 'the below-fold face was requested');
    assert.deepEqual(r.urls, [`${ORIGIN}/fonts/top.woff2`]);
  });

  test('drops hidden text: visibility:hidden and display:none', async () => {
    const r = await render({
      css: face('A', '/fonts/a.woff2') + face('B', '/fonts/b.woff2') +
           '.a{font-family:A;visibility:hidden}.b{font-family:B;display:none}',
      body: '<p class="a">Hidden</p><p class="b">None</p>',
    });
    assert.deepEqual(r.urls, []);
  });

  test('picks the weight CSS font matching picks: bold text, regular face', async () => {
    const r = await render({
      css: face('R', '/fonts/regular.woff2', 'font-weight:400') +
           face('R', '/fonts/light.woff2', 'font-weight:300') +
           face('S', '/fonts/s-regular.woff2', 'font-weight:400') +
           face('S', '/fonts/s-black.woff2', 'font-weight:900') +
           'h1{font-family:R}p{font-family:S;font-weight:450}',
      body: '<h1>Bold heading</h1><p>Between weights</p>',
    });
    // 700 with 300 and 400 available: the heavier of the lighter ones. 450
    // with 400 and 900 available: below first, down from the desired weight.
    assert.deepEqual(r.urls.sort(),
      [`${ORIGIN}/fonts/regular.woff2`, `${ORIGIN}/fonts/s-regular.woff2`]);
    for (const url of r.urls) assert.ok(r.fonts.includes(url), url);
  });

  test('matches weight range, style and unicode-range', async () => {
    const r = await render({
      css: face('F', '/fonts/var.woff2', 'font-weight:100 900') +
           face('F', '/fonts/italic.woff2', 'font-style:italic') +
           face('F', '/fonts/greek.woff2', 'font-weight:100 900;unicode-range:U+370-3FF') +
           'body{font-family:F}',
      body: '<p style="font-weight:650">Weighted text</p>',
    });
    assert.deepEqual(r.urls, [`${ORIGIN}/fonts/var.woff2`]);
  });

  test('joins faces inside @media, @supports and @layer blocks', async () => {
    const r = await render({
      css: '@supports (display:grid){@layer base{' + face('N', '/fonts/n.woff2') +
           '}}@media (min-width:1px){' + face('M', '/fonts/m.woff2') + '}' +
           '.n{font-family:N}.m{font-family:M}',
      body: '<p class="n">Nested</p><p class="m">Media</p>',
    });
    assert.deepEqual(r.urls.sort(), [`${ORIGIN}/fonts/m.woff2`, `${ORIGIN}/fonts/n.woff2`]);
  });

  test('skips a rule in a block whose condition does not hold', async () => {
    const r = await render({
      css: face('P', '/fonts/screen.woff2') +
           '@media print{' + face('P', '/fonts/print.woff2') + '}' +
           'body{font-family:P}',
      body: '<p>Screen text</p>',
    });
    assert.deepEqual(r.urls, [`${ORIGIN}/fonts/screen.woff2`]);
  });

  test('the last matching rule in document order wins', async () => {
    const r = await render({
      css: face('D', '/fonts/first.woff2') + face('D', '/fonts/second.woff2') +
           'body{font-family:D}',
      body: '<p>Duplicated face</p>',
    });
    assert.deepEqual(r.urls, [`${ORIGIN}/fonts/second.woff2`]);
  });

  test('takes only a first src entry that is a woff2 url()', async () => {
    const r = await render({
      css: '@font-face{font-family:L;src:local("Nope"),url(/fonts/l.woff2) format("woff2")}' +
           '@font-face{font-family:W;src:url(/fonts/w.woff) format("woff"),url(/fonts/w.woff2) format("woff2")}' +
           '@font-face{font-family:X;src:url(/fonts/x.woff2)}' +
           '.l{font-family:L}.w{font-family:W}.x{font-family:X}',
      body: '<p class="l">Local</p><p class="w">Woff</p><p class="x">No format</p>',
    });
    assert.deepEqual(r.urls, [`${ORIGIN}/fonts/x.woff2`]);
  });

  test('accepts absolute and root-relative URLs only, resolved, no fragment', async () => {
    const r = await render({
      css: face('R', 'fonts/rel.woff2') + face('S', '../fonts/up.woff2') +
           face('A', `${ORIGIN}/fonts/abs.woff2#frag`) + face('P', '//other.test/p.woff2') +
           face('T', '/fonts/root.woff2') +
           '.r{font-family:R}.s{font-family:S}.a{font-family:A}.p{font-family:P}' +
           '.t{font-family:T;font-size:40px}',
      body: '<p class="r">Rel</p><p class="s">Up</p><p class="a">Abs</p>' +
            '<p class="p">Protocol</p><p class="t">Root</p>',
    });
    assert.deepEqual(r.urls, [`${ORIGIN}/fonts/root.woff2`, `${ORIGIN}/fonts/abs.woff2`]);
  });

  test('ignores author <style> sheets and faces added from script', async () => {
    const r = await render({
      head: `<style>${face('Author', '/fonts/author.woff2')}.a{font-family:Author}</style>`,
      body: '<p class="a">Author</p><p class="j">Script</p>' +
            '<script>var f=new FontFace("J","url(/fonts/j.woff2)");document.fonts.add(f);' +
            'f.load().catch(function(){});document.querySelector(".j").style.fontFamily="J";</script>',
    });
    assert.deepEqual(r.urls, []);
  });

  test('ranks by visible text area, then by the earliest top, at most 4', async () => {
    const css = ['A', 'B', 'C', 'D', 'E'].map((f) => face(f, `/fonts/${f}.woff2`)).join('') +
      '.a{font-family:A;font-size:10px}.b{font-family:B;font-size:60px}' +
      '.c{font-family:C;font-size:30px}.d{font-family:D;font-size:20px}' +
      '.e{font-family:E;font-size:20px}';
    const r = await render({
      css,
      body: '<p class="a">xxxx</p><p class="e">xxxx</p><p class="d">xxxx</p>' +
            '<p class="c">xxxx</p><p class="b">xxxx</p>',
    });
    assert.deepEqual(r.urls, ['B', 'C', 'E', 'D'].map((f) => `${ORIGIN}/fonts/${f}.woff2`));
  });

  test('one entry per URL: faces sharing a file count once', async () => {
    const r = await render({
      css: face('V', '/fonts/v.woff2', 'font-weight:400') +
           face('V', '/fonts/v.woff2', 'font-weight:700') + 'body{font-family:V}',
      body: '<p>Regular</p><p style="font-weight:700">Bold</p>',
    });
    assert.deepEqual(r.urls, [`${ORIGIN}/fonts/v.woff2`]);
  });

  test('is per viewport: text below a phone fold is not counted', async () => {
    const opts = {
      css: face('Top', '/fonts/top.woff2') + face('Mid', '/fonts/mid.woff2') +
           '.top{font-family:Top}.mid{font-family:Mid;margin-top:750px}',
      body: '<p class="top">Top</p><p class="mid">Middle</p>',
    };
    const desktop = await render({ ...opts, viewport: { width: 1440, height: 900 } });
    const phone = await render({ ...opts, viewport: { width: 375, height: 667 } });
    assert.equal(desktop.urls.length, 2);
    assert.deepEqual(phone.urls, [`${ORIGIN}/fonts/top.woff2`]);
  });

  test('every candidate was requested by the render', async () => {
    const r = await render({
      css: face('Body', '/fonts/latin.woff2', 'unicode-range:U+0-FF') +
           face('H', '/fonts/h.woff2') + 'body{font-family:Body}h1{font-family:H}',
      body: '<h1>Heading</h1><p>Paragraph</p>',
    });
    for (const url of r.urls) assert.ok(r.fonts.includes(url), url);
  });
});

// The preload the worker emits (HtmlTransformFilter::InjectFontPreload), in
// the bytes the C++ tests FontPreloadGoesBeforeTheFirstStylesheet and
// FontPreloadKeepsARootRelativeHref pin (root-relative, as the stylesheet
// names the font, which is the form the worker emits for it), served
// over HTTP to a normal tab: Chrome must fetch each preloaded font once, and
// must not report the preload as unused or mismatched. The controls show the
// checks see a preload that is wrong.
describe('the emitted preload in Chrome', () => {
  const FONT = readFileSync(join(REPO, 'tools', 'async-css-probe', 'fixtures',
    'modpagespeed-com', 'fonts', 'plex-mono-400.woff2'));
  // The async-CSS loader as the worker serves it (src/worker/async_css_loader.h).
  const LOADER = (() => {
    const text = readFileSync(join(REPO, 'src', 'worker', 'async_css_loader.h'), 'utf8');
    const init = /kAsyncCssLoaderJs\s*=\s*([\s\S]*?")\s*;/.exec(text);
    assert.ok(init, 'kAsyncCssLoaderJs not found');
    return [...init[1].matchAll(/"((?:[^"\\]|\\.)*)"/g)].map((m) => m[1]).join('');
  })();
  const preload = (href) =>
    `<link rel="preload" as="font" type="font/woff2" crossorigin="" ` +
    `href="${href}" data-pagespeed-hint="">`;
  const CSS = '@font-face{font-family:Mono;src:url(/f/mono.woff2) format("woff2")}' +
              'body{font-family:Mono,monospace}';

  let server;
  let origin;
  let hits;
  let pageHtml;
  before(async () => {
    server = createServer((req, res) => {
      const path = new URL(req.url, 'http://x').pathname;
      hits[path] = (hits[path] || 0) + 1;
      const send = (type, body) => {
        res.writeHead(200, { 'Content-Type': type, 'Cache-Control': 'no-store' });
        res.end(body);
      };
      if (path === '/page.html') return send('text/html; charset=utf-8', pageHtml);
      if (path === '/site.css') return send('text/css', CSS);
      if (path === '/loader.js') return send('text/javascript', LOADER);
      if (path.startsWith('/f/')) return send('font/woff2', FONT);
      res.writeHead(404);
      res.end();
    });
    await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
    origin = `http://127.0.0.1:${server.address().port}`;
  });
  after(() => new Promise((resolve) => server?.close(resolve)));

  // Load `head` + visible text, wait past Chrome's unused-preload check (3 s
  // after load), and return the server's hits and Chrome's preload warnings.
  async function load(head) {
    hits = {};
    pageHtml = `<!doctype html><html><head><meta charset="utf-8">` +
      `<title>T</title>${head}</head><body><h1>Hello</h1></body></html>`;
    const ctx = await browser.newContext();
    try {
      const page = await ctx.newPage();
      const cdp = await ctx.newCDPSession(page);
      const warnings = [];
      cdp.on('Log.entryAdded', (e) => {
        if (/preload/i.test(e.entry.text)) warnings.push(e.entry.text);
      });
      page.on('console', (m) => {
        if (/preload/i.test(m.text())) warnings.push(m.text());
      });
      await cdp.send('Log.enable');
      await page.goto(`${origin}/page.html`, { waitUntil: 'load' });
      await page.evaluate(() => document.fonts.ready);
      await page.waitForTimeout(3500);
      const status = await page.evaluate(() => {
        const out = [];
        document.fonts.forEach((f) => out.push(f.status));
        return out;
      });
      return { hits: { ...hits }, warnings, status };
    } finally {
      await ctx.close();
    }
  }

  test('render-blocking stylesheet: fetched once, used', async () => {
    const r = await load(preload('/f/mono.woff2') +
                         '<link rel="stylesheet" href="/site.css">');
    assert.equal(r.hits['/f/mono.woff2'], 1, JSON.stringify(r));
    assert.deepEqual(r.warnings, []);
    assert.deepEqual(r.status, ['loaded']);
  });

  test('deferred stylesheet (async CSS): fetched once, used', async () => {
    const r = await load(preload('/f/mono.woff2') +
      '<link rel="preload" as="style" href="/site.css" data-pagespeed-async="" ' +
      'data-pagespeed-media="all">' +
      '<script defer src="/loader.js" data-pagespeed-async-loader=""></script>');
    assert.equal(r.hits['/site.css'], 1, JSON.stringify(r));
    assert.equal(r.hits['/f/mono.woff2'], 1, JSON.stringify(r));
    assert.deepEqual(r.warnings, []);
    assert.deepEqual(r.status, ['loaded']);
  });

  test('control: a preload without crossorigin is fetched twice', async () => {
    const r = await load(`<link rel="preload" as="font" type="font/woff2" ` +
      `href="${origin}/f/mono.woff2">` + '<link rel="stylesheet" href="/site.css">');
    assert.equal(r.hits['/f/mono.woff2'], 2, JSON.stringify(r));
    assert.ok(r.warnings.length > 0, JSON.stringify(r));
  });

  test('an absolute href for an absolute source: fetched once, used', async () => {
    const r = await load(preload(`${origin}/f/abs.woff2`) +
      `<style>@font-face{font-family:Abs;src:url(${origin}/f/abs.woff2) format("woff2")}` +
      'body{font-family:Abs,monospace}</style>');
    assert.equal(r.hits['/f/abs.woff2'], 1, JSON.stringify(r));
    assert.deepEqual(r.warnings, []);
    assert.deepEqual(r.status, ['loaded']);
  });

  test('control: a preload nothing uses is reported', async () => {
    const r = await load(preload(`${origin}/f/unused.woff2`) +
                         '<link rel="stylesheet" href="/site.css">');
    assert.equal(r.hits['/f/unused.woff2'], 1, JSON.stringify(r));
    assert.ok(r.warnings.some((w) => /not used/i.test(w)), JSON.stringify(r));
  });
});
