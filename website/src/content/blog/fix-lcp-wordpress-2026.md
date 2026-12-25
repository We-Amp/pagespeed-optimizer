---
title: 'How to improve LCP, FCP and TTFB on WordPress'
description: 'Improve TTFB, FCP and LCP on WordPress in order: cache pages in front of PHP, inline critical CSS, then shrink and preload the hero. Steps and config.'
date: 2026-04-08
lastUpdated: 2026-12-24
author: 'Otto van der Schaaf'
tags: ['core-web-vitals', 'lcp', 'wordpress', 'critical-css']
draft: false
product: '1.1'
howTo:
  name: How to improve LCP, FCP and TTFB on WordPress
  description: Rule out a slow first byte, diagnose the WordPress LCP element, then fix it server-side with mod_pagespeed by inlining critical CSS and serving optimized WebP images, plus WordPress-side preload tweaks, and verify the improvement.
  tools:
  - mod_pagespeed
  - nginx
  - Apache
  - PageSpeed Insights
  - Chrome DevTools
  - Lighthouse
  - Google Search Console
  - WordPress
  steps:
  - name: Rule out a slow first byte
    text: 'Read TTFB in the PageSpeed Insights breakdown. If TTFB is over 0.8 s, serve anonymous pages from a full-page cache in front of PHP before working on the render, because FCP and LCP cannot happen before the first byte.'
  - name: Identify the LCP element
    text: 'Run PageSpeed Insights on the affected URL and read the Largest Contentful Paint element box, then confirm the attribution in Chrome DevTools Performance panel under mobile throttling. The named element decides what you fix: an image needs preload and CSS work, a text block needs the CSS chain and fonts.'
  - name: Inline critical CSS at the server
    text: Enable mod_pagespeed's prioritize_critical_css filter (nginx or Apache module) to inline above-the-fold CSS into the head and defer the rest, eliminating the multi-stylesheet render-blocking chain that delays paint on a typical WordPress install.
  - name: Optimize the hero image server-side
    text: Enable recompress_images and convert_jpeg_to_webp to shrink the hero JPEG and transcode it to WebP for supporting browsers, served from cache at HIT speed; add inline_preview_images to surface a placeholder fast and prioritize_critical_images to mark up to two first-view images fetchpriority="high".
  - name: Stack WordPress-side preload adjustments
    text: In the theme, add an explicit preload link with fetchpriority="high" for the known hero URL, set loading="eager" on the LCP image and lazy on the rest, and dequeue unused plugin stylesheets (such as WooCommerce on non-shop pages) in functions.php.
  - name: Verify the LCP moved
    text: Re-run PSI and the DevTools trace to confirm a smaller element render delay and resource load duration, load the page with ?PageSpeedFilters=+debug to confirm the hero is in the rewritten set, then after 28 days check the Search Console Core Web Vitals report for the URL group moving to Good.
faq:
- q: What are good LCP, FCP and TTFB values for WordPress?
  a: Per web.dev, LCP is good at 2.5 seconds or less, FCP at 1.8 seconds or less, and TTFB at 0.8 seconds or less, each measured at the 75th percentile of real visits.
- q: How do I improve First Contentful Paint on WordPress?
  a: Shorten the render-blocking chain in the head. Inline the CSS the first screen needs and load the rest later, drop plugin stylesheets on pages that do not use them, and fix a slow first byte first, because FCP cannot happen before it.
- q: What is a good LCP score for WordPress?
  a: Under 2.5 seconds is good, 2.5 to 4 seconds needs improvement, and over 4 seconds is poor. The number that counts is the field measurement from real Chrome users over the trailing 28 days, not the lab number in Lighthouse.
- q: Why is my WordPress LCP worse on mobile than on desktop?
  a: Field LCP reflects real visitors on slower hardware and connections than your editing machine, and on mobile the hero image competes with a longer render-blocking CSS chain. Reproduce it by testing with mobile throttling — Slow 4G plus 4x CPU slowdown.
- q: Can a plugin fix WordPress LCP on its own?
  a: Often, yes. Optimization plugins such as WP Rocket, LiteSpeed Cache or Autoptimize can handle caching, CSS and image work from inside WordPress, and for many sites that is enough. mod_pagespeed works at the nginx or Apache layer instead, so the same rewrites apply to every URL the server sends, including pages published later and images from page builders.

---

> **Update, 2026-12-13:** Corrected what `hint_preload_subresources` does. It does not preload the hero image: it adds `Link: rel=preload` headers for the stylesheets, scripts and up to four fonts the module recorded from earlier views of the page. To raise the priority of the hero image, use `prioritize_critical_images`, which marks up to two images from the first view `fetchpriority="high"` (it stays off for Save-Data requests). The optimizer worker preloads the detected LCP image by default.

To improve LCP, FCP and TTFB on WordPress, work in the order the browser does. Each metric waits for the one before it:

1. **TTFB first.** Serve anonymous pages from a full-page cache in front of PHP, so the first byte does not wait for WordPress and the database. Good is 0.8 s or less.
2. **Then FCP.** Remove the render-blocking stylesheets in `<head>`: inline the CSS the first screen needs and load the rest later. Good is 1.8 s or less.
3. **Then LCP.** Find the LCP element. If it is an image, make it smaller (recompressed, WebP) and let the browser find it early (preload, `fetchpriority="high"`, not lazy-loaded). Good is 2.5 s or less.
4. **Verify** in PageSpeed Insights, then in Search Console's field data after 28 days.

**mod_pagespeed**, an nginx or Apache module, handles the CSS in step 2 and the image bytes in step 3 at the server. `prioritize_critical_css` is opt-in and learns which rules a page needs from visitors' browsers, so it takes effect after the first few page views. `recompress_images` with `convert_jpeg_to_webp` shrinks the hero. The preload and `fetchpriority` hints go in the theme.

For step 1, the page cache is the optimizer worker setup: the `pagespeed-nginx` image as a reverse proxy, which caches HTML in front of PHP. There the free [mod_pagespeed WordPress plugin](/wordpress/) sets cache headers on anonymous pages and purges pages when you publish. The native module does not cache HTML. With it, add a front cache such as nginx `proxy_cache` or Varnish, and set `ModifyCachingHeaders off` so the plugin's headers reach that cache. A front cache also needs a cookie bypass for logged-in users; the optimizer worker does that itself since 2.11.0. The [plugin page](/wordpress/) covers the setup.

The native nginx and Apache modules also have an HTML cache, available and opt-in with `DaemonHtmlCache serve-cached-html`. It needs `AgentOptimize on`, the optimizer worker set up as for the Markdown copies, an optimizer library that publishes C API 1.15 or later, and on nginx, nginx 1.13.10 or later. By default it serves only known AI agents and AI crawlers, and only anonymous requests, so a logged-in WordPress user always reaches PHP. For step 1 for every visitor, the optimizer worker setup remains the recommended page cache.

This guide is part of our [Core Web Vitals series](/core-web-vitals/). For server response time in depth (caching, PHP, database, hosting), see [WordPress speed](/wordpress/speed/).

## What LCP measures

LCP — Largest Contentful Paint — is the render time of the largest above-the-fold element on a page. On most WordPress sites that is the post's featured image, a hero block from the page builder, or the H1. Anything under 2.5 s counts as "good"; anything over 4 s is "poor". The field measurement comes from Chrome's CrUX dataset — real users over the trailing 28 days — while the lab measurement comes from Lighthouse and PageSpeed Insights, and the two routinely disagree because real visitors run slower hardware on slower connections than your editing machine. See [web.dev/articles/lcp](https://web.dev/articles/lcp) for the canonical definition.

## LCP, FCP and TTFB: how they stack

TTFB, FCP and LCP are three points on one timeline. TTFB (time to first byte) is how long the server takes to start sending the HTML. FCP (First Contentful Paint) is when the browser paints the first text or image. LCP is when the largest above-the-fold element paints. A slow TTFB pushes FCP and LCP back with it.

**TTFB.** If TTFB is over 0.8 s, fix that before anything else. On WordPress the usual fix is a page cache in front of PHP; [WordPress speed](/wordpress/speed/) covers it, and [how to reduce TTFB](/blog/reduce-ttfb-server-layer-2026/) covers the nginx side.

**FCP.** The render-blocking stylesheet chain described below holds back the first paint. Inlining critical CSS at the server moves FCP and LCP together. Preloading the one web font the first screen uses helps text paint sooner.

**LCP.** The gap between FCP and LCP is usually the hero image. The rest of this guide covers finding it and fixing it.

## The most common LCP failures on WordPress

On WordPress, three things blow LCP:

1. **The hero image isn't preloaded.** Themes (Twenty Twenty-Five, Astra free, Kadence) render the LCP element through `the_post_thumbnail()`. WordPress 6.3+ ships `wp_get_loading_optimization_attributes()`, which is supposed to set `fetchpriority="high"` on the first large image. In practice it misfires on pages where the LCP is set by a page-builder hero block (Elementor, Bricks, GenerateBlocks). The image then waits behind the CSS chain and LCP slips past 4 s on mobile.

2. **Render-blocking plugins inject CSS and JS from `wp_head`.** Yoast SEO, WooCommerce (even on non-shop pages), Contact Form 7, and Elementor all enqueue stylesheets unconditionally. An untuned install often ships a long run of `<link rel="stylesheet">` tags in `<head>`, every one of them render-blocking. LCP cannot fire until the last one resolves.

3. **Editor-pasted images have no `width` or `height`.** Classic-editor content and many shortcode-generated galleries omit the dimension attributes. The browser can't reserve a layout box early, which costs CLS; for LCP, the bigger issue is that the hero isn't prioritized.

## Spot the responsible image

Before changing anything, get the baseline number and the attribution. The attribution — _which element_ is the LCP — decides what you fix.

- Run PageSpeed Insights on the affected URL: `https://pagespeed.web.dev/analysis?url=<URL>`. Read the **Largest Contentful Paint element** box in the Diagnostics section. It names the element selector and shows the timing breakdown (TTFB, resource load delay, resource load duration, element render delay).
- Open Chrome DevTools → **Performance** panel → record a trace on the same URL with mobile throttling (Slow 4G + 4× CPU slowdown). Stop the recording, find the **LCP** marker on the Timings track, click it, and read the **Related Node** in the summary panel. Confirm it matches the element you think the hero is.
- For repeatable measurement in CI or before/after comparison: `npx lighthouse <URL> --only-categories=performance --form-factor=mobile`.
- WordPress Site Health (Tools → Site Health → Status) flags some upstream causes — outdated plugins, missing PHP modules — but does not measure LCP. Pair it with PSI for the actual number.

Output you're hunting for: a baseline LCP value and a named element. If the named element is an `<img>`, the fix is image + preload + CSS. If it's a text block (H1), the fix is the CSS chain and font loading.

## Inline above-the-fold CSS with prioritize_critical_css

mod_pagespeed's native module runs inside nginx or Apache, in front of WordPress. It rewrites HTML on the way out and serves optimized image variants from a shared cache. The filters that move LCP on WordPress:

- `prioritize_critical_css` — inlines the above-the-fold CSS rules into the document `<head>` and defers the rest. This eliminates the multi-stylesheet `<head>` chain that failure mode #2 creates. In the native module it is opt-in and rated test first: it learns which rules a page uses from visitors' browsers, so it takes effect after a few page loads. In the Docker and Helm reverse proxy, critical CSS needs browser analysis, which is off by default; see [Critical CSS without a browser, or with headless Chrome](/blog/critical-css-heuristics/).
- `recompress_images` + `convert_jpeg_to_webp` — recompresses the hero JPEG with no theme changes, then transcodes to WebP for browsers that advertise support. The variant is served from the cache on subsequent requests at HIT speed. See [the economics of image optimization](/blog/economics-of-image-optimization/) for why WebP conversion pays for itself on image-heavy pages.
- `inline_preview_images` — for phone-camera-grade JPEGs that still cost time even after recompression, this filter ships a small low-quality placeholder inline in the HTML. The user sees a placeholder early while the full image continues loading.

The case for fixing this at the server layer is operational. Chasing the plugin and theme ecosystem one update at a time is a rolling cost; a rewriter in front of the HTML applies the fix uniformly to every page — including the ones published tomorrow.

Minimal nginx config to address the WordPress failure modes above:

```nginx
pagespeed on;
pagespeed FileCachePath /var/cache/ngx_pagespeed;
pagespeed RewriteLevel CoreFilters;
pagespeed EnableFilters prioritize_critical_css;
pagespeed EnableFilters recompress_images;
pagespeed EnableFilters convert_jpeg_to_webp;
pagespeed EnableFilters inline_preview_images;
pagespeed EnableFilters hint_preload_subresources;
pagespeed EnableFilters prioritize_critical_images;
```

After enabling, re-run PSI. The LCP attribution should change — the element render delay drops as critical CSS inlines, and the resource load duration drops as the WebP variant is served. If attribution stays on the same image, see the "When this doesn't work" section.

## WordPress-side adjustments

What you can do inside WordPress to stack additional wins without mod_pagespeed:

- In `functions.php`, dequeue WooCommerce styles on non-shop pages: `if ( ! is_woocommerce() ) wp_dequeue_style( 'woocommerce-general' );`. Same pattern for Yoast SEO assets on non-content templates.
- Add an explicit `<link rel="preload" as="image" fetchpriority="high" href="<hero-url>">` in the theme's `header.php` for known hero URLs. Page builders usually expose a hook for the hero image URL.

  From 2.14.0, mod_pagespeed normally keeps this preload and gives it the address of the optimized image, so the preload and the image are one download. It still removes the preload in some cases, for example when the image comes more than about 100 KB of HTML later, or when only a stylesheet may use it: see [hint_preload_subresources](/docs/html-filters/#hint_preload_subresources). Up to 2.13.0 the module removed it by default: there, rely on `prioritize_critical_images` instead, or set `PreserveSubresourceHints on` to keep it.
- Set `loading="eager"` on the LCP image and `loading="lazy"` on everything else. WordPress's auto-detection gets this wrong on some templates, page-builder heroes especially; fix it in the theme.
- On Elementor: test with "Improved Asset Loading" toggled both ways. Counter-intuitively it sometimes bundles CSS in a way that defers above-the-fold rules; the right setting depends on your template.
- Use a blocks-based theme (Twenty Twenty-Five) where you can. Page-builder wrapper divs add layout passes that block paint compared to native block markup.

Apply these, then re-measure before moving on.

## Confirming the LCP moved

A four-point checklist confirms the fix landed:

1. Re-run PSI on the same URL. The LCP element timing breakdown should show smaller element render delay and resource load duration.
2. DevTools → Performance panel → record again under the same throttling profile. The previously attributed element either has a smaller LCP marker or a different element has become the LCP. Either is progress.
3. Open the page with `?PageSpeedFilters=+debug` — the response includes HTML comments showing which filters ran and which images were rewritten. Confirm the hero image is in the rewritten set.
4. After 28 days, check Search Console → Core Web Vitals report. The URL group should move from "Needs improvement" to "Good". Watch the field number, not just lab — lab improvements that don't show up in CrUX after 28 days are usually attribution mismatches, not real regressions.

## Configuration cheat sheet

```nginx
# nginx — minimal config to address LCP on WordPress
pagespeed on;
pagespeed FileCachePath /var/cache/ngx_pagespeed;
pagespeed RewriteLevel CoreFilters;
pagespeed EnableFilters prioritize_critical_css;
pagespeed EnableFilters recompress_images;
pagespeed EnableFilters convert_jpeg_to_webp;
pagespeed EnableFilters inline_preview_images;
pagespeed EnableFilters hint_preload_subresources;
pagespeed EnableFilters prioritize_critical_images;
# Tuning: recompression quality for photographic content
pagespeed ImageRecompressionQuality 82;
```

For Apache:

```apache
ModPagespeed on
ModPagespeedFileCachePath /var/cache/mod_pagespeed
ModPagespeedRewriteLevel CoreFilters
ModPagespeedEnableFilters prioritize_critical_css
ModPagespeedEnableFilters recompress_images
ModPagespeedEnableFilters convert_jpeg_to_webp
ModPagespeedEnableFilters inline_preview_images
ModPagespeedEnableFilters hint_preload_subresources
ModPagespeedEnableFilters prioritize_critical_images
ModPagespeedImageRecompressionQuality 82
```

The full directive reference lives in the [configuration reference](/docs/configuration/).

## When this doesn't work

Cases where mod_pagespeed alone isn't enough on WordPress:

- **The hero is rendered by JavaScript after page load.** Some page builders (especially React-based heroes in Bricks or Breakdance) inject the LCP image via JS after the initial HTML response. mod_pagespeed rewrites the static HTML; it cannot rewrite content that doesn't exist until the browser executes JS. Fix: move the hero into the server-rendered template, or hard-code a `<link rel="preload">` for the hero URL.
- **TTFB is the long pole.** If PSI shows time-to-first-byte over 0.8 s, fix that first: LCP cannot happen before the first byte, so every millisecond of TTFB is spent before rewriting can help. Fix: a server-side page cache, then the PHP and database work behind it, or a faster hosting plan. With the optimizer worker's reverse proxy (the `pagespeed-nginx` image), mod_pagespeed and the [WordPress plugin](/wordpress/) cache anonymous pages and serve them in front of PHP; the [server-side page cache post](/blog/wordpress-server-side-page-cache-plugin/) explains how. The native module (the nginx and Apache packages) does not cache HTML; with it, use a page-cache plugin such as WP Super Cache, or Varnish in front (a front cache before the native module needs `ModifyCachingHeaders off` so the plugin's headers reach it). [WordPress speed](/wordpress/speed/) covers the rest of the server response time.
- **The LCP is a third-party embed.** Lazy-loaded YouTube embeds and CMP-injected video posters often become the LCP element on landing pages. mod_pagespeed cannot rewrite a third-party iframe's contents. Fix: use a `<facade>` pattern (a static thumbnail that replaces itself with the iframe on click) so the LCP is your own image, not a third-party load.

The native module (the nginx and Apache packages) also has an HTML cache, available and opt-in with `DaemonHtmlCache serve-cached-html`. It needs `AgentOptimize on`, the optimizer worker set up as for the Markdown copies, an optimizer library that publishes C API 1.15 or later, and on nginx, nginx 1.13.10 or later. By default it serves only known AI agents and AI crawlers, and only anonymous requests, so for ordinary WordPress visitors the page cache is still the optimizer worker with the WordPress plugin, or a front cache before the native module.

## Common questions

**What are good LCP, FCP and TTFB values for WordPress?** Per web.dev, LCP is good at 2.5 seconds or less, FCP at 1.8 seconds or less, and TTFB at 0.8 seconds or less, each measured at the 75th percentile of real visits.

**How do I improve First Contentful Paint on WordPress?** Shorten the render-blocking chain in the head. Inline the CSS the first screen needs and load the rest later, drop plugin stylesheets on pages that do not use them, and fix a slow first byte first, because FCP cannot happen before it.

**What is a good LCP score for WordPress?** Under 2.5 seconds is good, 2.5 to 4 seconds needs improvement, and over 4 seconds is poor. The number that counts is the field measurement from real Chrome users over the trailing 28 days, not the lab number in Lighthouse.

**Why is my WordPress LCP worse on mobile than on desktop?** Field LCP reflects real visitors on slower hardware and connections than your editing machine, and on mobile the hero image competes with a longer render-blocking CSS chain. Reproduce it by testing with mobile throttling — Slow 4G plus 4x CPU slowdown.

**Can a plugin fix WordPress LCP on its own?** Often, yes. Optimization plugins such as WP Rocket, LiteSpeed Cache or Autoptimize can handle caching, CSS and image work from inside WordPress, and for many sites that is enough. mod_pagespeed works at the nginx or Apache layer instead, so the same rewrites apply to every URL the server sends, including pages published later and images from page builders.

## Related

- [How to speed up a slow WordPress site](/wordpress/speed/): server response time, caching and hosting
- [How to reduce TTFB at the server layer](/blog/reduce-ttfb-server-layer-2026/)
- [WordPress full-page caching plugin](/wordpress/)
- [How to fix INP on WordPress](/blog/fix-inp-wordpress-2026/)
- [How to fix CLS on WordPress](/blog/fix-cls-wordpress-2026/)
- [How to fix Cumulative Layout Shift (CLS)](/core-web-vitals/cls/): causes, thresholds and the server-side fixes
- [How to fix LCP on WooCommerce](/blog/fix-lcp-woocommerce-2026/)
- [Critical CSS without a headless browser](/blog/critical-css-heuristics/)
- [Server-side critical CSS on nginx](/blog/server-side-critical-css-nginx/)
- [mod_pagespeed filters reference](/docs/filters/)
- [The full LCP guide](/core-web-vitals/lcp/)
- [Test your page in the analyzer](/analyze/)

mod_pagespeed runs as an nginx or Apache module and optimizes by default. See [support](/support/) and [license terms](/license/).
