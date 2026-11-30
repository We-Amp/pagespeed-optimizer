---
title: 'How to fix CLS on WordPress: causes and fixes (2026)'
description: 'Fix CLS on WordPress in five steps: find the shifting element, add image width and height, stop font-swap reflow, reserve banner and ad space, verify.'
date: 2026-04-10
author: 'Otto van der Schaaf'
tags: ['core-web-vitals', 'cls', 'wordpress']
draft: false
lastUpdated: 2026-11-30
product: '1.1'
howTo:
  name: How to fix CLS on WordPress
  description: Diagnose WordPress layout shifts, then reserve space at the server layer with mod_pagespeed image-dimension and critical-CSS filters and apply the manual font, banner, and ad-slot fixes the rewriter cannot make.
  tools:
  - mod_pagespeed
  - nginx
  - Apache
  - PageSpeed Insights
  - Chrome DevTools
  - web-vitals
  - Google Search Console
  steps:
  - name: Read the shift report and identify the owning element
    text: Run PageSpeed Insights on the affected URL and read the "Avoid large layout shifts" diagnostic. Use Chrome DevTools' Layout Shift Regions overlay (or web-vitals with onCLS attribution) to record a baseline CLS score and pin down the element that owns most of the shift and its failure mode.
  - name: Insert image dimensions at the server with mod_pagespeed
    text: 'Enable insert_image_dimensions in mod_pagespeed (nginx or Apache): the rewriter reads each image''s real pixel size and writes matching width/height attributes uniformly across every page, so the browser reserves the slot. Test it on responsive templates before going site-wide.'
  - name: Reserve critical CSS and lazyload placeholders
    text: Enable prioritize_critical_css to inline above-the-fold CSS and avoid the flash-of-unstyled-content shift, and lazyload_images so offscreen images defer; insert_image_dimensions keeps their slot reserved. These stop the layout shifts the rewriter can see in the initial HTML.
  - name: Fix font-swap shifts in WordPress
    text: 'Because the swap window is a browser concern the rewriter cannot fix, switch font loading to font-display: optional in functions.php and self-host Google Fonts. This keeps the fallback for the page lifetime instead of reflowing text after the web font arrives.'
  - name: Reserve space for cookie banners and ad slots
    text: 'For content the rewriter cannot predict because it is injected by JavaScript, reserve space in CSS: give cookie banners fixed positioning with bottom padding, set ad containers a min-height matching the largest creative, and apply aspect-ratio to divs wrapping images of unknown size.'
  - name: Measure the lift in the field
    text: Re-run PSI and confirm the layout-shift diagnostic drops to zero or near-zero, then re-record a DevTools trace. After 28 days, check the Search Console Core Web Vitals report and watch the field CrUX CLS rather than the lab Lighthouse number.
faq:
- q: 'What is a good CLS score for WordPress?'
  a: '0.1 or less at the 75th percentile of real visits is good, and above 0.25 is poor. The number that counts is the field CLS from Chrome users over the trailing 28 days, not a single Lighthouse run.'
- q: 'Why do my WordPress images cause layout shift?'
  a: 'The browser reserves no space for an image without width and height attributes, so the text below it jumps when the image arrives. WordPress fills them in for content images it can match to a media-library attachment; externally hosted images, page-builder output and hand-written template markup often go without them.'
- q: 'Does lazy loading cause CLS on WordPress?'
  a: 'Not when the image has its dimensions. A lazy-loaded image with width and height keeps its box reserved while it loads, so nothing moves. The shift comes from images that have no dimensions at all, whether they are lazy-loaded or not.'
- q: 'Can mod_pagespeed fix cookie banner and ad shifts?'
  a: 'No. A banner or ad that JavaScript injects after load does not exist in the HTML the rewriter sees. Reserve the space in CSS instead: fixed positioning for the banner, and a min-height on each ad container that matches the largest creative it can show.'

---

To fix CLS on WordPress, find the element that moves and reserve its space before it loads:

1. **Find the shift.** PageSpeed Insights' "Avoid large layout shifts" diagnostic names the elements; Chrome DevTools' Layout Shift Regions shows them on the page.
2. **Give every image a width and height.** WordPress adds them only to images it can match to a media-library attachment. **mod_pagespeed**, an nginx or Apache module, adds them at the server with `insert_image_dimensions` to every `<img>` in the HTML that declares no size.
3. **Stop font-swap reflow.** Self-host the web fonts, preload the main one, and use `font-display: optional`.
4. **Reserve space for what JavaScript injects.** Cookie banners get fixed positioning; ad slots and embeds get a `min-height` or `aspect-ratio` in CSS.
5. **Verify** in PageSpeed Insights, then in Search Console's field data after 28 days. Good CLS is 0.1 or less.

Most WordPress CLS comes from step 2, which is why a server-side fix pays off: the rewriter applies dimensions to every page, including content published later, without a theme audit.

This guide is part of our [Core Web Vitals series](/core-web-vitals/).

## What CLS measures

Cumulative Layout Shift scores the largest burst of unexpected layout shifts while the page is open; each shift counts by how much of the viewport moved and how far. Per [web.dev/cls](https://web.dev/articles/cls), under 0.1 is "good" and anything above 0.25 is "poor".

Two things matter for the rest of this post. First, only _unexpected_ shifts count — a shift inside 500 ms of, _and attributable to_, a user input is excluded (a shift that happens to land in the window but wasn't caused by the click still scores). Second, the field number you see in PSI is the 75th-percentile CLS from CrUX (real Chrome users); the lab number from Lighthouse is a single synthetic run and often disagrees with the field. Optimize toward the field number.

## The most common CLS failures on WordPress

Most WordPress CLS pain comes from three patterns.

**Featured images and inline `<img>` tags without dimensions.** WordPress 5.5+ sets width and height attributes from media-library metadata, but only for content images it can match to an attachment. Externally hosted images, page-builder output, and images written as `<img src="...">` in custom templates skip that path. The browser reserves zero space for these images, paints the text, then jumps the layout by the rendered image height when bytes arrive. The shift is visually obvious — you can see it in DevTools' Layout Shift overlay as a red rectangle on every paragraph below the image.

**Web fonts with `font-display: swap`.** Many themes and page builders load Google Fonts with the `display=swap` parameter. Fallback metrics (line-height, x-height, character width) differ from the web font's; when the web font swaps in, every text block re-flows by a few pixels in both axes. On a content-heavy article that alone can push CLS past the threshold.

**Cookie banners injected via `wp_footer`.** CookieYes, Complianz, and similar plugins inject a fixed-position banner at the end of the body. If the banner is fixed-position at the bottom _and_ it doesn't push content, you're fine; if it's part of the document flow and pushes the footer up by 100–200 px on first visit, CLS records every shift inside the session window. Mediavine and AdSense ad units that lazy-mount into content slots have the same shape.

## Reading the shift report

Run PSI on the affected URL: `https://pagespeed.web.dev/analysis?url=https://example.com/`. Read the "Avoid large layout shifts" diagnostic — it lists the specific elements that shifted and the score each contributed.

In Chrome DevTools, open the page → Performance panel → Settings cog → enable "Web Vitals" and "Layout Shift Regions". Reload. Look for the red rectangle overlay; each rectangle is a shift event. Hover the shift markers in the Timings track to see which DOM node moved and by how much.

For repeatable measurement: install `web-vitals` (`npm i web-vitals`) and log `onCLS({ reportAllChanges: true })` with attribution enabled. This prints the worst element to the console as the page loads — your single attribution string.

The output you want before changing anything: a baseline CLS score, the element that owns most of it, and the failure mode (missing dimensions, font swap, late inject) it maps to.

## Insert image dimensions server-side with insert_image_dimensions

CLS is the metric mod_pagespeed is most effective on. Three filters do most of the work.

`insert_image_dimensions` is the headline filter. For each `<img>` tag that declares no width or height (as an attribute or in its `style`), the rewriter fetches the underlying file (cached after first hit), reads the actual pixel dimensions, and inserts matching `width` and `height` attributes. Tags that already declare a size are left alone. Combined with a CSS rule like `img { max-width: 100%; height: auto; }` (which every WordPress theme already ships), modern browsers compute the correct aspect-ratio box before the image loads and reserve the layout slot. The image-jump shift disappears uniformly across every page on the site, including classic-editor content and templates that bypass `wp_filter_content_tags`. Images on other domains are left alone unless you authorize that domain.

Test `insert_image_dimensions` on your responsive templates before enabling it site-wide. Writing fixed `width`/`height` onto markup that was relying on CSS to size the image can interfere with some responsive layouts — the `img { max-width: 100%; height: auto; }` rule that themes ship covers the common case, but page-builder and custom-template markup vary.

`prioritize_critical_css` inlines above-the-fold CSS into the document head and defers the rest. This prevents the flash-of-unstyled-content shift that hits during the brief window between HTML parse and external stylesheet load — a shift that compounds the font-swap CLS on slow connections. For how the filter derives the above-the-fold set, see [server-side critical CSS on nginx](/blog/server-side-critical-css-nginx/).

`lazyload_images` defers offscreen images; the slot stays reserved only when the image has width and height, which `insert_image_dimensions` supplies.

Why a rewriter beats a theme audit on WordPress: you can audit every theme update, plugin update, and editor-pasted image for missing dimensions, or you can put a rewriter in front of the HTML and have the fix apply uniformly. WordPress's plugin ecosystem guarantees the audit approach loses ground every release cycle.

What this does not fix: web fonts (the swap window is a browser concern), cookie-banner shifts (the banner content doesn't exist until JS injects it), and ad-slot shifts (the slot dimensions depend on which creative the ad network returns).

## What WordPress can fix on its own

These changes stack with the server-layer fix.

- Switch font loading from `font-display: swap` to `font-display: optional` in your theme's `functions.php`. `optional` gives the web font 100 ms to load; if it misses, the fallback stays for the whole page lifetime. Counterintuitively this _reduces_ CLS because no swap happens after the initial paint.
- Self-host Google Fonts: download the font files into the theme and declare them with `@font-face`, or use a plugin such as OMGF (Optimize My Google Fonts) to do it for you. Serving the fonts from your own origin removes the extra connections to Google's font hosts and lets you preload the one font the first paint needs.
- For cookie banners, configure the plugin to use fixed positioning (`position: fixed; bottom: 0;`) rather than pushing the footer. Reserve viewport-bottom padding: `body { padding-bottom: 60px; }` while the banner is visible.
- For ad slots, set the container's `min-height` to the largest ad creative the network can return for that slot. AdSense documents recommended slot sizes; setting `min-height: 280px` on a 300×250 container blocks the shift entirely.
- Use the CSS `aspect-ratio` property on container divs that wrap images of unknown dimensions: `.wp-block-image > div { aspect-ratio: 16 / 9; }`. The browser reserves the box even when the image has not loaded.

## Measuring the lift

1. Re-run PSI on the same URL. The "Avoid large layout shifts" diagnostic should drop from "X elements caused shifts" to zero or near-zero.
2. Open DevTools → Performance → record a reload trace. The Layout Shift Regions overlay should be empty or limited to the cookie-banner area only.
3. After 28 days, check Search Console → Core Web Vitals report. The URL group should move from "Needs improvement" or "Poor" to "Good".
4. Watch the field CLS in PSI's CrUX panel, not just the lab Lighthouse number. Lab CLS sometimes reports 0 because the synthetic test doesn't trigger fonts or banners; field CLS is the truth.

## The minimal nginx config

```nginx
# nginx — minimal config to address CLS on WordPress
pagespeed on;
pagespeed FileCachePath /var/cache/ngx_pagespeed;
pagespeed RewriteLevel CoreFilters;
pagespeed EnableFilters insert_image_dimensions;
pagespeed EnableFilters prioritize_critical_css;
pagespeed EnableFilters lazyload_images;
# Permit the rewriter to fetch image metadata from the origin:
pagespeed FetchHttps enable;
```

For Apache, the same filters under `mod_pagespeed`:

```apache
ModPagespeed on
ModPagespeedFileCachePath /var/cache/mod_pagespeed
ModPagespeedRewriteLevel CoreFilters
ModPagespeedEnableFilters insert_image_dimensions
ModPagespeedEnableFilters prioritize_critical_css
ModPagespeedEnableFilters lazyload_images
```

## When this doesn't work

Some CLS sources are outside mod_pagespeed's reach.

- If CLS attribution still names the same element after enabling `insert_image_dimensions`, the image is loaded by JavaScript (e.g., a slider that fetches images from a REST endpoint and injects them post-load). The rewriter only sees `<img>` tags present in the initial HTML. Fix: reserve container space in CSS via `aspect-ratio`, or pre-render the slider's first slide server-side.
- If CLS attribution names a cookie banner, ad unit, or third-party widget, no HTML rewriter can predict the height of content that doesn't exist yet. Reserve space in CSS for the expected container size. This is a markup decision, not a rewriter decision.
- If CLS attribution names a font-swap shift even after `prioritize_critical_css` is enabled, the fonts are still loading from a third-party CDN. Self-host fonts and switch to `font-display: optional`.
- If you see CLS in the lab Lighthouse run but not in CrUX, the lab is testing under throttled CPU that exposes a font-swap window real users do not see. Trust the field number.

## Common questions

**What is a good CLS score for WordPress?** 0.1 or less at the 75th percentile of real visits is good, and above 0.25 is poor. The number that counts is the field CLS from Chrome users over the trailing 28 days, not a single Lighthouse run.

**Why do my WordPress images cause layout shift?** The browser reserves no space for an image without width and height attributes, so the text below it jumps when the image arrives. WordPress fills them in for content images it can match to a media-library attachment; externally hosted images, page-builder output and hand-written template markup often go without them.

**Does lazy loading cause CLS on WordPress?** Not when the image has its dimensions. A lazy-loaded image with width and height keeps its box reserved while it loads, so nothing moves. The shift comes from images that have no dimensions at all, whether they are lazy-loaded or not.

**Can mod_pagespeed fix cookie banner and ad shifts?** No. A banner or ad that JavaScript injects after load does not exist in the HTML the rewriter sees. Reserve the space in CSS instead: fixed positioning for the banner, and a min-height on each ad container that matches the largest creative it can show.

## Related

- [How to speed up a slow WordPress site](/wordpress/speed/): server response time, caching and hosting
- [WordPress full-page caching plugin](/wordpress/)
- [WordPress server-side page-cache plugin](/blog/wordpress-server-side-page-cache-plugin/)
- [How to fix LCP on WordPress](/blog/fix-lcp-wordpress-2026/)
- [How to fix Largest Contentful Paint (LCP)](/core-web-vitals/lcp/): the four LCP phases and the server-side fixes
- [How to fix INP on WordPress](/blog/fix-inp-wordpress-2026/)
- [How to fix CLS on WooCommerce](/blog/fix-cls-woocommerce-2026/)
- [Critical CSS without a headless browser](/blog/critical-css-heuristics/)
- [mod_pagespeed filters reference](/docs/filters/)
- [The full CLS guide](/core-web-vitals/cls/)
- [Test your page in the analyzer](/analyze/)

mod_pagespeed runs as an nginx or Apache module. It optimizes out of the box. See [support options](/pricing/) and [license terms](/license/).
