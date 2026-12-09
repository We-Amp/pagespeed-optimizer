// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Unit tests for the CSS side of the /examples/ gallery generator
// (tools/examples-gallery): the url() and @import references it counts as
// requests, and the check that fails a run when an example stops applying.

import { describe, expect, it } from 'vitest';
import {
  extractCssRefs,
  extractResourceRefs,
  extractResources,
  resolveRefs,
} from '../../tools/examples-gallery/extract-resources.mjs';
import { findRegressions } from '../../tools/examples-gallery/settle-status.mjs';

const PAGE = 'https://demo.test/mod_pagespeed_example/page.html';

describe('examples gallery: references in CSS', () => {
  it('reads url() unquoted, double- and single-quoted', () => {
    expect(
      extractCssRefs(
        `a{background:url(a.png)} b{background:url("b.png")} c{background:url( 'c.png' )}`,
      ),
    ).toEqual(['a.png', 'b.png', 'c.png']);
  });

  it('reads @import in its string and url() forms', () => {
    expect(extractCssRefs(`@import "a.css"; @import 'b.css' screen; @import url(c.css);`)).toEqual([
      'a.css',
      'b.css',
      'c.css',
    ]);
  });

  it('ignores references inside comments', () => {
    expect(
      extractCssRefs('/* url(old.png) @import "x.css"; */ a{background:url(new.png)}'),
    ).toEqual(['new.png']);
  });

  it('keeps a font url() with a format() hint', () => {
    expect(
      extractCssRefs("@font-face{src:url(https://fonts.test/r.woff2) format('woff2')}"),
    ).toEqual(['https://fonts.test/r.woff2']);
  });
});

describe('examples gallery: inline CSS in the page', () => {
  const html =
    '<style>@import url(styles/a.css); body{background:url(images/bg.png)}</style>' +
    '<div style="background-image: url(images/x.png)"></div>' +
    '<img src="images/y.png">';

  it('is left out by default', () => {
    expect(extractResourceRefs(html)).toEqual(['images/y.png']);
  });

  it('adds <style> and style="" references with css: true', () => {
    expect(extractResourceRefs(html, { css: true })).toEqual([
      'styles/a.css',
      'images/bg.png',
      'images/x.png',
      'images/y.png',
    ]);
  });

  it('resolves them against the page, once each', () => {
    expect(extractResources(html + '<img src="images/x.png">', PAGE, { css: true })).toEqual([
      'https://demo.test/mod_pagespeed_example/styles/a.css',
      'https://demo.test/mod_pagespeed_example/images/bg.png',
      'https://demo.test/mod_pagespeed_example/images/x.png',
      'https://demo.test/mod_pagespeed_example/images/y.png',
    ]);
  });
});

describe('examples gallery: resolving references', () => {
  it('resolves a stylesheet reference against the stylesheet URL', () => {
    expect(resolveRefs(['../images/a.png'], 'https://demo.test/ex/styles/s.css')).toEqual([
      'https://demo.test/ex/images/a.png',
    ]);
  });

  it('drops data: URLs and #fragment references', () => {
    expect(resolveRefs(['data:image/png;base64,AAAA', '#blur', 'a.png'], PAGE)).toEqual([
      'https://demo.test/mod_pagespeed_example/a.png',
    ]);
  });
});

describe('examples gallery: regressions', () => {
  const prev = {
    applied: { status: 'settled', settled: true },
    hint: { status: 'header', settled: false },
    beacon: { status: 'beacon', settled: false },
    never: { status: 'not-applied', settled: false },
    dropped: { status: 'settled', settled: true },
  };

  it('reports an example that applied and no longer does', () => {
    expect(
      findRegressions(prev, {
        applied: { status: 'not-applied' },
        hint: { status: 'unsettled' },
        beacon: { error: 'before HTTP 500' },
        never: { status: 'not-applied' },
      }),
    ).toEqual([
      { slug: 'applied', was: 'settled', now: 'not-applied' },
      { slug: 'beacon', was: 'beacon', now: 'error' },
      { slug: 'hint', was: 'header', now: 'unsettled' },
    ]);
  });

  it('accepts a change between applied states, a fix and a new example', () => {
    expect(
      findRegressions(prev, {
        applied: { status: 'beacon' },
        never: { status: 'settled' },
        added: { status: 'not-applied' },
      }),
    ).toEqual([]);
  });

  it('reads the status of an entry written before status existed', () => {
    expect(
      findRegressions(
        { old: { settled: true, before: { html: 'a' }, after: { html: 'b' } } },
        {
          old: { status: 'unsettled' },
        },
      ),
    ).toEqual([{ slug: 'old', was: 'settled', now: 'unsettled' }]);
  });
});
