// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The Markdown twin of a template page (src/lib/page-twin-markdown.mjs): the
// page's text without its chrome, links absolute, tables with their values.

import { describe, expect, it } from 'vitest';
import { pageTwinMarkdown, twinPathFor } from '../src/lib/page-twin-markdown.mjs';
import { advertisedTwin } from '../scripts/build-page-twins.mjs';

const page = (main: string, head = '') => `<!doctype html><html><head>
<title>Pricing — mod_pagespeed</title>
<meta name="description" content="Support from €490 a year.">
<link rel="canonical" href="https://modpagespeed.com/pricing/">${head}
</head><body><header><nav><a href="/docs/">Docs</a></nav></header>
<main id="main-content">${main}</main><footer><a href="/terms/">Terms</a></footer></body></html>`;

describe('twinPathFor', () => {
  it('maps a page path to the twin next to it', () => {
    expect(twinPathFor('/')).toBe('/index.md');
    expect(twinPathFor('/pricing/')).toBe('/pricing.md');
    expect(twinPathFor('/ai-crawler-cost/anubis-signed-agents/')).toBe(
      '/ai-crawler-cost/anubis-signed-agents.md',
    );
  });
  it('refuses paths the web server would not map', () => {
    expect(twinPathFor('/pricing')).toBeNull();
    expect(twinPathFor('/1.0/doc/')).toBeNull();
    expect(twinPathFor('/a%20b/')).toBeNull();
  });
});

describe('pageTwinMarkdown', () => {
  it('opens with the H1, the description and the canonical URL', () => {
    const md = pageTwinMarkdown(page('<h1>Pay us for support .</h1><p>Body.</p>'), '/pricing/');
    expect(md.split('\n').slice(0, 6)).toEqual([
      '# Pay us for support.',
      '',
      'Support from €490 a year.',
      '',
      'Canonical URL: https://modpagespeed.com/pricing/',
      '',
    ]);
    expect(md).toContain('Body.');
    expect(
      pageTwinMarkdown(
        page('<h1>C:\\inetpub and \\&lt;tag></h1>').replace(
          'Support from €490 a year.',
          'Path C:\\pagespeed\\cache',
        ),
        '/x/',
      ),
    ).toMatch(/^# C:\\\\inetpub and \\\\\\<tag>\n\nPath C:\\\\pagespeed\\\\cache\n/);
    expect(pageTwinMarkdown(page('<h1>Inline &lt;style> blocks</h1>'), '/x/')).toMatch(
      /^# Inline \\<style> blocks\n/,
    );
    expect(md.match(/Pay us for support/g)).toHaveLength(1);
  });

  it('leaves out the header, footer, navigation, controls and hidden parts', () => {
    const md = pageTwinMarkdown(
      page(`<div data-pagefind-ignore><a href="/">Home</a> / Pricing</div><h1>T</h1>
        <nav aria-label="On this page"><a href="#a">A</a></nav>
        <p>Kept<svg><title>icon</title></svg><span aria-hidden="true">→</span></p>
        <button>Copy</button><form><label>Email<input></label></form>
        <div hidden>Later</div><p class="hidden">Script shows this</p>
        <script>var x = 1;</script><!-- note -->`),
      '/pricing/',
    );
    for (const gone of ['Home', 'Docs', 'Terms', '](#a)', 'icon', '→', 'Copy', 'Email', 'Later']) {
      expect(md).not.toContain(gone);
    }
    expect(md).not.toMatch(/Script shows|var x|note/);
    expect(md).toContain('Kept');
  });

  it('makes links and images absolute and drops empty heading anchors', () => {
    const md = pageTwinMarkdown(
      page(`<h1>T</h1><h2 id="faq">FAQ<a href="#faq"><svg></svg></a></h2>
        <p><a href="/support/">support page</a>, <a href="#faq">questions</a>,
        <a href="mailto:info@we-amp.com">mail</a> <img src="/img/a.png" alt="A chart"></p>`),
      '/pricing/',
    );
    expect(md).toContain('## FAQ\n');
    expect(md).toContain('[support page](https://modpagespeed.com/support/)');
    expect(md).toContain('[questions](https://modpagespeed.com/pricing/#faq)');
    expect(md).toContain('[mail](mailto:info@we-amp.com)');
    expect(md).toContain('![A chart](https://modpagespeed.com/img/a.png)');
  });

  it('keeps a linked section heading as plain heading text', () => {
    const md = pageTwinMarkdown(
      page(`<h1>T</h1><h2 id="install"><a class="heading-link" href="#install">Install
        <code>mod_pagespeed</code></a></h2><p>Body.</p>
        <h3 id="other"><a href="#elsewhere">A link to elsewhere</a></h3>`),
      '/pricing/',
    );
    expect(md).toContain('## Install `mod_pagespeed`\n');
    expect(md).not.toContain('#install)');
    // Only a link to the heading itself is unwrapped.
    expect(md).toContain('### [A link to elsewhere](https://modpagespeed.com/pricing/#elsewhere)');
  });

  it('keeps table values, the wide layout only, and screen-reader text', () => {
    const md = pageTwinMarkdown(
      page(`<h1>T</h1><div class="hidden sm:block"><table>
        <thead><tr><th><span class="sr-only">Feature</span></th><th>mod_pagespeed</th></tr></thead>
        <tbody><tr><th>Critical CSS</th><td><svg aria-hidden="true"></svg><span class="sr-only">Yes</span></td></tr></tbody>
        </table></div><ul class="sm:hidden"><li>Critical CSS: Yes (stacked copy)</li></ul>`),
      '/alternatives/x/',
    );
    expect(md).toMatch(/\| Feature +\| mod_pagespeed \|/);
    expect(md).toMatch(/\| Critical CSS +\| Yes +\|/);
    expect(md).not.toContain('stacked copy');
  });

  it('reshapes FAQ questions, button rows and option pickers', () => {
    const md = pageTwinMarkdown(
      page(`<h1>T</h1><details><summary>Is it free?</summary><p>Yes.</p></details>
        <div><a href="/download/">Download <svg></svg></a> <a href="/demo/">Demo</a></div>
        <div><div role="radiogroup"><input type="radio" id="a"><label for="a">Apache</label>
        <input type="radio" id="b"><label for="b">Docker</label></div>
        <div data-index="0"><code>apt install x</code></div>
        <div data-index="1"><code>docker run \\
  image</code></div></div>`),
      '/download/',
    );
    expect(md).toContain('**Is it free?**\n\nYes.');
    expect(md).toContain(
      '- [Download](https://modpagespeed.com/download/)\n- [Demo](https://modpagespeed.com/demo/)',
    );
    expect(md).toContain('**Apache**\n\n`apt install x`');
    expect(md).toContain('**Docker**\n\n```\ndocker run \\\n  image\n```');
  });
});

describe('advertisedTwin', () => {
  it('reads the text/markdown alternate from a built page', () => {
    expect(
      advertisedTwin(page('', '<link rel="alternate" type="text/markdown" href="/pricing.md">')),
    ).toBe('/pricing.md');
    expect(
      advertisedTwin(page('', '<link rel="alternate" type="application/rss+xml" href="/rss.xml">')),
    ).toBeNull();
  });
});
