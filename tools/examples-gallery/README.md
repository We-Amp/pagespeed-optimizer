# Examples gallery data generator

Generates the measured before/after data behind the live optimization gallery at
[modpagespeed.com/examples/](https://modpagespeed.com/examples/).

## What it does

`generate.mjs` reads the catalog in [`website/src/data/examples.ts`](../../website/src/data/examples.ts)
and, for each example, fetches the demo page from the live Apache + mod_pagespeed
1.1 backend twice:

- **before** — `…/<page>?PageSpeed=off` (optimization off)
- **after** — `…/<page>?PageSpeedFilters=<filter>` (only that filter)

Every request is made as a current desktop browser (a Chrome user agent and an
`Accept` header that lists AVIF and WebP), because that is what a visitor's
frame gets: image inlining, `lazyload_images`, `defer_javascript` and the beacon
filters act only for a browser.

Subresources are measured on both sides with the same request. They are the
`<link href>`, `<script src>` and `<img src>` of the page, the `url()` and
`@import` references in its `<style>` blocks and `style=""` attributes, and,
followed from each stylesheet it loads, that stylesheet's own `url()` and
`@import` references (background images, imported stylesheets, web fonts). Every
CSS reference counts, also one whose rule matches nothing on the page or whose
font range the page never uses, so request and byte figures that include CSS
references are an upper bound. The demo host
optimizes resources in place, so a plain request can return the original on one
side and an optimized copy on the other. A resource URL the filter did not
rewrite is therefore fetched with `?PageSpeed=off` on both sides (the original
bytes), while a rewritten `.pagespeed.` URL and resources on other hosts are
fetched as served. See `resource-fetch-url.mjs`.

It then captures a source diff and measures the byte/request impact, writing
[`website/src/data/examples-data.json`](../../website/src/data/examples-data.json),
which the Astro pages read at build time. The Astro pages render the live
before/after iframes regardless; this committed data adds the source diff and the
measured-impact tiles.

## When to run

Run it **after the demo host has the example pages deployed** and **before
building/deploying the website**, then commit the regenerated
`examples-data.json`.

It also doubles as a **cache warm-up**: resource-rewriting filters are async on a
cold cache (the first request for a novel filter set returns pass-through HTML),
so the run polls each "after" URL until it settles, backing off between polls
(12 polls over about a minute), which leaves the demo backend's cache warm for
real visitors. When the body does not settle, the after URL is polled again
without the browser user agent (6 polls).

## Status

Each entry records why it has, or has no, source diff, in `status`
(classification in `settle-status.mjs`):

| `status` | Meaning | What the evidence shows |
| --- | --- | --- |
| `settled` | The filter changed the body and the change held. `diff` and `savings` show it. | `userAgent` says which user agent got it. |
| `header` | The body did not change; the response gained a resource hint header (`Link: rel=preload`, `dns-prefetch`, `preconnect`) that the original lacks. | `hintHeader` holds the added entries. |
| `beacon` | The only change is the beacon instrumentation. The filter acts after a real browser reports back, which a fetch cannot do. | `beaconInstrumented: true`; the stored `after.html` is the instrumented page. |
| `not-applied` | The body never changed and no hint header appeared, for every user agent tried, over the whole polling window: the filter does not apply on this host. | `userAgentsTried`, `requests`, `windowSeconds`, `bodyChanged: false`, and `moduleHeader` (the module did handle the page). |
| `unsettled` | The body changed but never held. The rewrite is still in progress; run again later. | `bodyChanged: true`. |

`savings` is `null` for every status other than `settled`: the after page is
then not the filter's effect (an instrumented first visit, or the original), so
its figures would mislead. The capture (`before`, `after`, `diff`) is kept as
evidence; for `beacon` it shows the instrumentation the filter adds on a first
visit. A `beacon` entry counts as changed between runs only when its status
changes, because its beacon script carries a per-response nonce.

`settled` (boolean) is kept and always equals `status === "settled"`. Entries
written before `status` existed are given one from their stored capture on the
next run (`legacyStatus` in `settle-status.mjs`).

How the website should read it: take `status`, falling back to
`settled ? "settled" : "unsettled"` for an older file. Show the diff and the
measured impact only for `settled`. For the other statuses, say why there is
no diff from the status itself rather than from a fixed per-filter list:
`header` can quote `statusEvidence.hintHeader`, `beacon` explains the browser
report, and `not-applied` says plainly that the demo host does not apply the
filter today, quoting what was tried. `unsettled` keeps today's "will appear
once processed" wording.

## Page sizes

Each before and after page is opened in headless Chromium (as the same desktop
browser) and laid out at the width of one gallery frame on a desktop screen,
530 CSS pixels, in a 1px-tall viewport so the document height is the height of
the content. A page wider than that (a photo shown at its natural size) is laid
out again at its own width, which is how the gallery draws it (scaled down), and
its height is measured at that width. The page is measured 500 ms after its load
event, so deferred scripts have run. The results are stored flat on the entry:

| Field | Meaning |
| --- | --- |
| `heightBefore`, `heightAfter` | Content height of the before / after page, in CSS pixels. |
| `widthBefore`, `widthAfter` | Layout width of the page: 530 when it fits the frame, else the width it needs. |

A field is absent when that page could not be rendered. A run without a browser
(see Usage) keeps the sizes already recorded. The sizes are not part of the
change check below, so a run that only moves a size by a pixel does not rewrite
the file; a file without sizes is updated once to add them.

## Regressions

The run fails (exit status 1) and leaves `examples-data.json` alone when an
example that applied in the committed file no longer does: its status was
`settled`, `header` or `beacon` and is now `not-applied`, `unsettled` or an
error. It prints each such example with both statuses. A cold demo cache can
cause this, so warm the demo and run again; to record a regression on purpose
(a filter that no longer applies), pass `--allow-regression`. An example added
to or removed from the catalog is never a regression. See `findRegressions` in
`settle-status.mjs`.

## Usage

Requires Node ≥ 22 (uses native fetch + TypeScript import of the catalog). The
page sizes also need the website's dev dependencies and a Chromium for
Playwright (`cd website && npm ci && npx playwright install chromium`); without
them the run skips the sizes and says so.

```bash
cd pagespeed-optimizer   # the repository root
node tools/examples-gallery/generate.mjs                       # all examples
node tools/examples-gallery/generate.mjs --only combine_css,rewrite_images
node tools/examples-gallery/generate.mjs --allow-regression    # record a regression
node tools/examples-gallery/generate.mjs --no-render           # skip the page sizes
DEMO_ORIGIN=https://demo-httpd-1.1.modpagespeed.com node tools/examples-gallery/generate.mjs
```

`--only` merges into the existing JSON (partial runs don't wipe other entries).

## Tests

Subresource extraction lives in `extract-resources.mjs` and the status
classification in `settle-status.mjs`, so both can be tested on their own. It reads `<link href>`, `<script src>` and `<img src>` values whether
they are double-quoted, single-quoted or unquoted (filters such as
`remove_quotes` emit unquoted values). The unit tests run with the website's
unit suite:

```bash
cd website && npx vitest run test/examples-gallery-extract.test.ts test/examples-gallery-css-refs.test.ts test/examples-gallery-fetch-url.test.ts test/examples-gallery-settle-status.test.ts
```

## Output shape

```jsonc
{
  "generated_at": "ISO-8601",
  "origin": "https://demo-httpd-1.1.modpagespeed.com",
  "examples": {
    "combine_css": {
      "status": "settled",     // settled | header | beacon | not-applied | unsettled
      "settled": true,         // status === "settled" (kept for older readers)
      "statusEvidence": {
        "userAgent": "browser",            // UA of the stored after capture: browser | default (no browser UA)
        "userAgentsTried": ["browser"],
        "requests": 2,                     // after-page polls made
        "windowSeconds": 1,                // time spent polling
        "moduleHeader": "2.8.1",           // X-Mod-Pagespeed on the after response
        "bodyChanged": true,
        "beaconInstrumented": false
        // "hintHeader": "…"               // header status only
      },
      "attempts": 2,
      "before": { "html": "…", "htmlBytes": 0, "requestCount": 0, "resourceBytes": 0, … },
      "after":  { "html": "…", "htmlBytes": 0, "requestCount": 0, "resourceBytes": 0, … },
      "savings": { "htmlBytesPct": 0, "requests": 0, "resourceBytesPct": 0, "totalBytesPct": 0 }, // null unless settled
      "diff": [{ "t": "-|+| |@", "s": "line" }],
      "heightBefore": 310,     // page sizes in CSS pixels; see "Page sizes"
      "heightAfter": 310,
      "widthBefore": 641,
      "widthAfter": 641
    }
  }
}
```

Entries that error, or whose status is not `settled`, still render from whatever
was captured; the gallery degrades to live-iframes-only for those.
