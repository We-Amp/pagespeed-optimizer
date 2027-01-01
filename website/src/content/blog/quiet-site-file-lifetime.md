---
title: 'The first visitor after a quiet spell can get the originals'
seoTitle: 'mod_pagespeed on a quiet site: use LoadFromFile'
description: 'On a quiet site, mod_pagespeed can bring the next visitor nothing. What we measured, why it happens, how to check your site, and the setting that helped.'
date: 2027-01-01
author: 'Otto van der Schaaf'
tags: ['caching', 'wordpress', 'performance', 'configuration']
product: '1.1'
draft: false
---

We ran mod_pagespeed on a test site and let twelve minutes pass between visits. The next visitor got nothing out of it. Their phone loaded 1,826 KB; without mod_pagespeed it was 1,823 KB. The first content appeared no sooner.

Apache, as installed, didn't say how long the files may be kept. mod_pagespeed then uses its optimized files for only five minutes. One setting, `LoadFromFile`, brought back nearly the full saving in data (1,276 KB) and about half of the gain in time to the first content.

If you run mod_pagespeed on Apache, never set cache headers, and have pages that are opened only now and then, this is probably about you. The check below takes about ten minutes.

## What we measured

The page is an article of our own with photos, stylesheets and scripts. Each visitor was new, on a phone with a slow line. On the busy site someone else had opened the page ten seconds earlier. On the quiet site the last visitor had left 12 to 15 minutes earlier.

<figure class="not-prose" style="margin:2.2rem 0">
<div style="display:flex;flex-wrap:wrap;gap:1.75rem 2rem">
<svg viewBox="0 0 340 218" role="img" aria-labelledby="qs-paint" style="flex:1 1 280px;min-width:0;max-width:420px;height:auto;font-family:var(--font-sans)">
<desc id="qs-paint">Bar chart, seconds until the first content. Busy site: 3.73 s without mod_pagespeed, 1.92 s with it. Quiet site: 3.72 s without, 3.76 s with it, 2.8 s with it and LoadFromFile.</desc>
<text x="0" y="14" font-size="14" font-weight="650" fill="#17140c">Seconds to first content <tspan font-size="12.5" font-weight="400" fill="#55524a">(shorter is better)</tspan></text>
<text x="0" y="40" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Busy site</text>
<text x="116" y="59.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">no mod_pagespeed</text>
<path d="M124 47h151.795q3 0 3 3v10q0 3 -3 3h-151.795z" fill="#8a8678"/>
<text x="284.795" y="59.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">3.73</text>
<text x="116" y="79.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">mod_pagespeed</text>
<path d="M124 67h76.68q3 0 3 3v10q0 3 -3 3h-76.68z" fill="#17140c"/>
<text x="209.68" y="79.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1.92</text>
<text x="0" y="105" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Quiet site</text>
<text x="116" y="124.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">no mod_pagespeed</text>
<path d="M124 112h151.38q3 0 3 3v10q0 3 -3 3h-151.38z" fill="#8a8678"/>
<text x="284.38" y="124.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">3.72</text>
<text x="116" y="144.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">mod_pagespeed</text>
<path d="M124 132h153.04q3 0 3 3v10q0 3 -3 3h-153.04z" fill="#17140c"/>
<text x="286.04" y="144.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">3.76</text>
<text x="116" y="164.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with LoadFromFile</text>
<path d="M124 152h113.2q3 0 3 3v10q0 3 -3 3h-113.2z" fill="#17140c"/>
<text x="246.2" y="164.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">2.80</text>
<line x1="124" y1="44" x2="124" y2="175" stroke="#8a8678"/>
<line x1="124" y1="175" x2="290" y2="175" stroke="#8a8678"/>
<line x1="124" y1="175" x2="124" y2="180" stroke="#8a8678"/>
<text x="124" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">0</text>
<line x1="165.5" y1="175" x2="165.5" y2="180" stroke="#8a8678"/>
<text x="165.5" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">1</text>
<line x1="207" y1="175" x2="207" y2="180" stroke="#8a8678"/>
<text x="207" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">2</text>
<line x1="248.5" y1="175" x2="248.5" y2="180" stroke="#8a8678"/>
<text x="248.5" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">3</text>
<line x1="290" y1="175" x2="290" y2="180" stroke="#8a8678"/>
<text x="290" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">4</text>
</svg>
<svg viewBox="0 0 340 218" role="img" aria-labelledby="qs-data" style="flex:1 1 280px;min-width:0;max-width:420px;height:auto;font-family:var(--font-sans)">
<desc id="qs-data">Bar chart, KB loaded. Busy site: 1823 KB without mod_pagespeed, 1271 KB with it. Quiet site: 1823 KB without, 1826 KB with it, 1276 KB with it and LoadFromFile.</desc>
<text x="0" y="14" font-size="14" font-weight="650" fill="#17140c">KB loaded <tspan font-size="12.5" font-weight="400" fill="#55524a">(shorter is better)</tspan></text>
<text x="0" y="40" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Busy site</text>
<text x="116" y="59.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">no mod_pagespeed</text>
<path d="M124 47h148.309q3 0 3 3v10q0 3 -3 3h-148.309z" fill="#8a8678"/>
<text x="281.309" y="59.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,823</text>
<text x="116" y="79.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">mod_pagespeed</text>
<path d="M124 67h102.493q3 0 3 3v10q0 3 -3 3h-102.493z" fill="#17140c"/>
<text x="235.493" y="79.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,271</text>
<text x="0" y="105" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Quiet site</text>
<text x="116" y="124.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">no mod_pagespeed</text>
<path d="M124 112h148.309q3 0 3 3v10q0 3 -3 3h-148.309z" fill="#8a8678"/>
<text x="281.309" y="124.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,823</text>
<text x="116" y="144.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">mod_pagespeed</text>
<path d="M124 132h148.558q3 0 3 3v10q0 3 -3 3h-148.558z" fill="#17140c"/>
<text x="281.558" y="144.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,826</text>
<text x="116" y="164.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with LoadFromFile</text>
<path d="M124 152h102.908q3 0 3 3v10q0 3 -3 3h-102.908z" fill="#17140c"/>
<text x="235.908" y="164.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,276</text>
<line x1="124" y1="44" x2="124" y2="175" stroke="#8a8678"/>
<line x1="124" y1="175" x2="290" y2="175" stroke="#8a8678"/>
<line x1="124" y1="175" x2="124" y2="180" stroke="#8a8678"/>
<text x="124" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">0</text>
<line x1="207" y1="175" x2="207" y2="180" stroke="#8a8678"/>
<text x="207" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">1,000</text>
<line x1="290" y1="175" x2="290" y2="180" stroke="#8a8678"/>
<text x="290" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">2,000</text>
</svg>
</div>
<figcaption style="font-size:0.875rem;line-height:1.5;color:var(--color-text-muted);margin-top:0.9rem">The article and mod_pagespeed 2.14.0. Medians of five rounds; within a bar’s rounds the first content varied by at most 0.21 seconds and the data by at most 70 KB. The LoadFromFile bars come from a second run that evening, in which the quiet site with default settings again gave 3.76 seconds and 1,826 KB.</figcaption>
</figure>

On the busy site the visitor loaded 552 KB less and had the whole page 2.9 seconds sooner. The first content came 1.8 seconds sooner; in two of three earlier rounds the gain was smaller, once 0.7 seconds.

On the quiet site we looked at 30 visits to two pages. In each, at most one file was an optimized one.

## Why the quiet visitor gets the originals

mod_pagespeed hardly makes a page wait for an optimization: by default 10 milliseconds at a time. What isn't ready by then is finished in the background, for later visitors, and the original goes out.

A result is good for as long as its original. If that states a lifetime, in a `Cache-Control` or `Expires` header, mod_pagespeed goes by it. If not, it assumes [five minutes](/docs/configuration/#implicitcachettlms). After that it has to look at the original again, because the file may have changed.

<figure class="not-prose" style="margin:2.2rem 0">
<div style="display:flex;flex-wrap:wrap;gap:1.75rem 2rem">
<svg viewBox="0 0 340 178" role="img" aria-labelledby="qs-five" style="flex:1 1 280px;min-width:0;max-width:420px;height:auto;font-family:var(--font-sans)">
<desc id="qs-five">Timeline. A visitor comes at minute 0. The optimized files are usable until minute 5, then they have expired. The next visitor comes at minute 12 and gets the originals.</desc>
<text x="0" y="14" font-size="14" font-weight="650" fill="#17140c" text-anchor="start">Files state no lifetime</text>
<text x="6" y="44" font-size="12.5" font-weight="400" fill="#17140c" text-anchor="start">Visitor</text>
<circle cx="12" cy="58" r="5" fill="#17140c"/>
<line x1="12" y1="63" x2="12" y2="112" stroke="#17140c"/>
<text x="258" y="44" font-size="12.5" font-weight="400" fill="#17140c" text-anchor="middle">Next visitor</text>
<circle cx="258" cy="58" r="5" fill="#17140c"/>
<line x1="258" y1="63" x2="258" y2="112" stroke="#17140c"/>
<rect x="116.5" y="78" width="203" height="24" fill="#dad5c4"/>
<text x="186.25" y="94.5" font-size="12.5" font-weight="400" fill="#17140c" text-anchor="middle">expired</text>
<rect x="12" y="78" width="102.5" height="24" fill="#17140c"/>
<text x="20" y="94.5" font-size="12.5" font-weight="600" fill="#ffffff" text-anchor="start">usable</text>
<line x1="12" y1="112" x2="319.5" y2="112" stroke="#8a8678"/>
<line x1="12" y1="112" x2="12" y2="117" stroke="#8a8678"/>
<text x="12" y="131" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">0</text>
<line x1="114.5" y1="112" x2="114.5" y2="117" stroke="#8a8678"/>
<text x="114.5" y="131" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">5</text>
<line x1="258" y1="112" x2="258" y2="117" stroke="#8a8678"/>
<text x="258" y="131" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">12 minutes</text>
<text x="258" y="160" font-size="13" font-weight="650" fill="#17140c" text-anchor="middle">gets the originals</text>
</svg>
<svg viewBox="0 0 340 178" role="img" aria-labelledby="qs-disk" style="flex:1 1 280px;min-width:0;max-width:420px;height:auto;font-family:var(--font-sans)">
<desc id="qs-disk">Timeline. A visitor comes at minute 0. The optimized files stay usable until the original file changes. The next visitor comes at minute 12 and gets optimized files.</desc>
<text x="0" y="14" font-size="14" font-weight="650" fill="#17140c" text-anchor="start">With LoadFromFile</text>
<text x="6" y="44" font-size="12.5" font-weight="400" fill="#17140c" text-anchor="start">Visitor</text>
<circle cx="12" cy="58" r="5" fill="#17140c"/>
<line x1="12" y1="63" x2="12" y2="112" stroke="#17140c"/>
<text x="258" y="44" font-size="12.5" font-weight="400" fill="#17140c" text-anchor="middle">Next visitor</text>
<circle cx="258" cy="58" r="5" fill="#17140c"/>
<line x1="258" y1="63" x2="258" y2="112" stroke="#17140c"/>
<rect x="12" y="78" width="307.5" height="24" fill="#17140c"/>
<text x="20" y="94.5" font-size="12.5" font-weight="600" fill="#ffffff" text-anchor="start">usable until the file changes</text>
<line x1="12" y1="112" x2="319.5" y2="112" stroke="#8a8678"/>
<line x1="12" y1="112" x2="12" y2="117" stroke="#8a8678"/>
<text x="12" y="131" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">0</text>
<line x1="114.5" y1="112" x2="114.5" y2="117" stroke="#8a8678"/>
<text x="114.5" y="131" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">5</text>
<line x1="258" y1="112" x2="258" y2="117" stroke="#8a8678"/>
<text x="258" y="131" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">12 minutes</text>
<text x="258" y="160" font-size="13" font-weight="650" fill="#17140c" text-anchor="middle">gets optimized files</text>
</svg>
</div>
<figcaption style="font-size:0.875rem;line-height:1.5;color:var(--color-text-muted);margin-top:0.9rem">Between the two visits nobody asks for the optimized files, so nothing renews them. By default they expire after five minutes; with LoadFromFile they stay usable until the original changes.</figcaption>
</figure>

On a busy site the next visitor is never far away. On a quiet site every visitor can be the first one after the five minutes. Their visit starts the work again, and the visitor after them benefits.

## Check your own site

**Do your files state a lifetime?** Ask for one image and one stylesheet from your site. `?PageSpeed=off` shows the answer [as your site gives it](/docs/is-it-working/#turn-it-off-for-one-request), without what mod_pagespeed adds:

```bash
curl -s -o /dev/null -D - \
  'https://<your-domain>/<your-image>.jpg?PageSpeed=off' \
  | grep -i -E '^(http/|cache-control:|expires:)'
```

The first line should say 200. If only that line is printed, the file states no lifetime. A lifetime is a `max-age` in `Cache-Control`, or a date in `Expires`. It applies instead of the five minutes, and a quiet spell longer than that has the same effect. With a CDN in front you see the CDN's answer; [ask the server itself](/docs/is-it-working/#before-dns) instead.

**Does the quiet visitor miss out?** Pick a page that nobody opens for ten minutes. Then run this twice, about ten seconds apart:

```bash
curl -s 'https://<your-domain>/<your-page>/' \
  | grep -o '[^"]*\.pagespeed\.[^"]*' | wc -l
```

It counts the places where the page names optimized files; a `srcset` with several counts once. Look for a large jump. A small one proves little: on a tiny page we saw 1 and then 2, with and without a stated lifetime. If both numbers are 0, see [is it working](/docs/is-it-working/) first.

## The cure: let mod_pagespeed read the files itself

Normally mod_pagespeed asks your web server for the original files. With [`LoadFromFile`](/docs/domain-configuration/#loadfromfile) it reads them from the disk. It then sees when a file was changed, and its results needn't expire after five minutes. This covers stylesheets, scripts and the usual picture types, not SVG or fonts.

**Name only folders in which every file is public.** Don't count on Apache's own access rules for files that mod_pagespeed reads this way.

For the themes of a WordPress site the line looks like this. First comes the address, then the folder on disk:

```apache
ModPagespeedLoadFromFile "https://www.example.com/wp-content/themes/" "/var/www/html/wp-content/themes/"
```

Other folders, such as `wp-content/plugins/` and `wp-includes/`, each need a line under the same rule, or their files still expire after five minutes. Name `wp-content/uploads/` only if every file in it is public, and stays so when you add a plugin: pictures, PDFs, audio and video there are read from disk, programs such as `.php` never. If it is public, do name it, because a large part of the saving in data is usually in the pictures. We measured with the whole site named.

Write `https` or `http` as your visitors use it; each needs its own line. If a proxy or CDN handles HTTPS for you, first [tell the module the visitor's scheme](/docs/cdn-integration/#behind-a-tls-terminator-load-balancer-or-cdn).

Put the lines in your site's virtual host, on Debian and Ubuntu a file in `/etc/apache2/sites-available/`, not in `.htaccess`. Run `sudo apachectl configtest`, and restart Apache only if it says `Syntax OK`.

To judge the result, wait five minutes or [empty the cache](/docs/cache-modes/#flush-the-entire-cache). Open the page once, wait half a minute, then leave it alone for ten minutes and run the count twice again. Files from the folders you named should now be there the first time. Pictures in `uploads` still come as originals unless you named that folder too. The header check won't change: it shows Apache's answer.

We also tried two other cures:

| Quiet site | Seconds to first content | KB | New visitors see a changed file |
| --- | ---: | ---: | --- |
| Default settings | 3.76<br><span style="white-space:nowrap;font-size:0.8em">(3.74–3.81)</span> | 1,826 | within 5 minutes |
| `LoadFromFile` | 2.80<br><span style="white-space:nowrap;font-size:0.8em">(2.75–2.96)</span> | 1,276 | at the next visit |
| `ImplicitCacheTtlMs`, a day | 1.86<br><span style="white-space:nowrap;font-size:0.8em">(1.81–2.88)</span> | 1,273 | not within 13 minutes |
| Files state a lifetime of a month | 2.78<br><span style="white-space:nowrap;font-size:0.8em">(2.77–2.81)</span> | 1,276 | not within 13 minutes |

With pagespeed-optimizer, the separate worker that mod_pagespeed can use, a file at its own address can lag by up to five minutes even with `LoadFromFile`.

All three beat the default settings in five rounds out of five. A second, lighter page agreed: 319 KB by default, 185 KB with each of the three. The 1.86 seconds isn't a firm gain over `LoadFromFile`: in 5 of 15 visits with that setting it took 2.8 to 3.0 seconds.

## When you can't use LoadFromFile

The other two cures make mod_pagespeed trust its own copy for longer. When we changed a stylesheet and a picture under the same address, new visitors still got the old ones at our last look, 16 minutes later on a busy site and 13 on a quiet one. Emptying the cache brought the new ones within 34 seconds. Do that after every change.

**`ImplicitCacheTtlMs`** is the five minutes itself. This makes it a day, for files that state no lifetime:

```apache
ModPagespeedImplicitCacheTtlMs 86400000
```

With pagespeed-optimizer, browsers may keep a file at its own address for that day too, and emptying the cache doesn't reach them.

**A stated lifetime** comes from Apache's `mod_expires`. On Debian and Ubuntu, `sudo a2enmod expires` switches it on. Browsers will then keep these files for up to a month, and you can't empty a visitor's browser. WordPress puts a version number in the addresses of its stylesheets and scripts, so updates get past old copies. Give a changed picture a new name.

These lines go in the virtual host too. We tried them with CSS, JavaScript and JPEG files:

```apache
ExpiresActive On
ExpiresByType text/css "access plus 1 month"
ExpiresByType text/javascript "access plus 1 month"
ExpiresByType application/javascript "access plus 1 month"
ExpiresByType image/jpeg "access plus 1 month"
ExpiresByType image/png "access plus 1 month"
ExpiresByType image/webp "access plus 1 month"
ExpiresByType image/svg+xml "access plus 1 month"
ExpiresByType font/woff2 "access plus 1 month"
```

Avoid `.htaccess` for them. Depending on the server's settings they work, do nothing, or make every file in that folder answer with error 500.

## How we tested, and what this doesn't show

We measured on 31 December 2026 and in the night after, with the released packages: mod_pagespeed 2.14.0-r1 and pagespeed-optimizer 2.14.0, on Apache 2.4.58 and Ubuntu 24.04. The module without the optimizer did no better on the quiet site: 1,825 KB.

The visitor was Chrome with a phone's screen size, a processor slowed down four times and an empty cache, on a line of 1.6 Mbit/s with a 150 ms round trip. Figures are medians of five rounds, with ranges in brackets. We tried the commands on small sites of their own.

`LoadFromFile` didn't bring back the whole gain in time: 2.80 seconds to the first content, against 1.92 on the busy site. Three scripts in the page's head kept arriving as originals, and we don't know why.

This is one machine, one phone, one line and three pages of our own. We didn't test nginx, a real shop or returning visitors.
