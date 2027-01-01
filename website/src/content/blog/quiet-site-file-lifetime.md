---
title: 'The first visitor after a quiet spell can get the originals'
seoTitle: 'mod_pagespeed on a quiet site: use LoadFromFile'
description: 'On a quiet site, mod_pagespeed can bring the next visitor nothing. What we measured, why it happens, how to check your site, and the setting that cured it.'
date: 2026-12-31
author: 'Otto van der Schaaf'
tags: ['caching', 'wordpress', 'performance', 'configuration']
product: '1.1'
draft: true
---

We ran mod_pagespeed on a test site and let twelve minutes pass between visits. The next visitor got nothing out of it. Their phone loaded 1,826 KB; without mod_pagespeed it was 1,823 KB. The first content appeared no sooner.

The files on that site stated no cache lifetime. That is how Apache served them as installed, and mod_pagespeed then trusts its results for five minutes. One setting, `LoadFromFile`, cured it in our test: 1,276 KB, and the first content about a second sooner.

If your site has quiet hours, or pages that are opened only now and then, this may be happening to you.

## What we measured

The page is an article of our own with photos, stylesheets and scripts. Each measured visitor was new, on a phone with a slow line. On the busy site someone else had opened the page ten seconds earlier. On the quiet site the last visitor had left 12 to 15 minutes earlier.

<figure class="not-prose" style="margin:2.2rem 0">
<div style="display:flex;flex-wrap:wrap;gap:1.75rem 2rem">
<svg viewBox="0 0 340 218" role="img" aria-labelledby="qs-paint" style="flex:1 1 280px;min-width:0;max-width:420px;height:auto;font-family:var(--font-sans)">
<desc id="qs-paint">Bar chart, seconds until the first content. Busy site: 3.73 s without mod_pagespeed, 1.92 s with it. Quiet site: 3.72 s without, 3.76 s with it, 2.8 s with it and LoadFromFile.</desc>
<text x="0" y="14" font-size="14" font-weight="650" fill="#17140c" text-anchor="start">First content on screen, seconds</text>
<text x="0" y="40" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Busy site</text>
<text x="116" y="59.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">without</text>
<path d="M124 47h151.795q3 0 3 3v10q0 3 -3 3h-151.795z" fill="#8a8678"/>
<text x="284.795" y="59.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">3.73</text>
<text x="116" y="79.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with</text>
<path d="M124 67h76.68q3 0 3 3v10q0 3 -3 3h-76.68z" fill="#17140c"/>
<text x="209.68" y="79.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1.92</text>
<text x="0" y="105" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Quiet site</text>
<text x="116" y="124.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">without</text>
<path d="M124 112h151.38q3 0 3 3v10q0 3 -3 3h-151.38z" fill="#8a8678"/>
<text x="284.38" y="124.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">3.72</text>
<text x="116" y="144.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with</text>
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
<text x="0" y="14" font-size="14" font-weight="650" fill="#17140c" text-anchor="start">Data loaded, KB</text>
<text x="0" y="40" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Busy site</text>
<text x="116" y="59.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">without</text>
<path d="M124 47h148.309q3 0 3 3v10q0 3 -3 3h-148.309z" fill="#8a8678"/>
<text x="281.309" y="59.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,823</text>
<text x="116" y="79.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with</text>
<path d="M124 67h102.493q3 0 3 3v10q0 3 -3 3h-102.493z" fill="#17140c"/>
<text x="235.493" y="79.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,271</text>
<text x="0" y="105" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Quiet site</text>
<text x="116" y="124.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">without</text>
<path d="M124 112h148.309q3 0 3 3v10q0 3 -3 3h-148.309z" fill="#8a8678"/>
<text x="281.309" y="124.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,823</text>
<text x="116" y="144.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with</text>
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
<figcaption style="font-size:0.875rem;line-height:1.5;color:var(--color-text-muted);margin-top:0.9rem">The article, without and with mod_pagespeed 2.14.0. Medians of five rounds; within a bar’s rounds the first content varied by at most 0.21 seconds and the data by at most 70 KB. The LoadFromFile bars come from a second run that evening, in which the quiet site with default settings again gave 3.76 seconds and 1,826 KB. Shorter is better.</figcaption>
</figure>

On the busy site the visitor loaded 552 KB less and had the whole page 2.9 seconds sooner. The first content came 1.8 seconds sooner in this run. In two of three earlier rounds the gain was smaller, down to 0.7 seconds.

On the quiet site nearly every file arrived as the original. We looked at 30 quiet visits, to two pages and in three set-ups of mod_pagespeed. In each of them at most one file was an optimized one.

## Why the quiet visitor gets the originals

mod_pagespeed never makes a page wait for an optimization. It works in the background and uses the results for later visitors. Until it has a result it can use, the original goes out.

A result is good for as long as the original it was made from. If the original states a lifetime, in a `Cache-Control` or `Expires` header, mod_pagespeed goes by that. If it states none, mod_pagespeed assumes [five minutes](/docs/configuration/#implicitcachettlms). After that it has to look at the original again, because the file may have changed.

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
<figcaption style="font-size:0.875rem;line-height:1.5;color:var(--color-text-muted);margin-top:0.9rem">The bar shows the optimized files. Between the two visits nobody asks for the files, so nothing renews them. By default they expire after five minutes; with LoadFromFile they stay usable until the original changes.</figcaption>
</figure>

On a busy site few people meet the expired files, because the next visitor is never far away. On a quiet site every visitor can be the first one after the five minutes. Their visit starts the work again, too late for themselves.

## Check your own site

**Do your files state a lifetime?** Ask for one image and one stylesheet from your site. `?PageSpeed=off` shows the answer [as your site gives it](/docs/is-it-working/#turn-it-off-for-one-request), without what mod_pagespeed adds:

```bash
curl -s -o /dev/null -D - \
  'https://<your-domain>/<your-image>.jpg?PageSpeed=off' \
  | grep -i -E '^(cache-control|expires):'
```

A lifetime is a `max-age` in `Cache-Control`, or a date in `Expires`. If nothing is printed, the file states none. With a CDN in front you see the CDN's answer; [ask the server itself](/docs/is-it-working/#before-dns) instead.

**Does the quiet visitor miss out?** Pick a page that nobody opens for ten minutes. Then run this twice, about ten seconds apart:

```bash
curl -s 'https://<your-domain>/<your-page>/' \
  | grep -o '[^"]*\.pagespeed\.[^"]*' | wc -l
```

It counts the optimized files that the page names. Look for a large jump from the first number to the second. A small one proves little: on a tiny page with two photos we saw 1 and then 2, and we saw the same after giving the files a lifetime of a month.

The network panel of your browser should show it too, if you filter on `.pagespeed.`. We haven't tried that one.

## The cure: let mod_pagespeed read the files itself

Normally mod_pagespeed asks your web server for the original files. With [`LoadFromFile`](/docs/domain-configuration/#loadfromfile) it reads them from the disk. It then sees when a file was changed, and has no need to let its results expire after five minutes.

**Name only folders in which every file is public.** Apache's own access rules don't apply to files that mod_pagespeed reads this way. Look inside `wp-content/uploads` before you name it: shop and membership plugins can keep protected files there. If yours do, leave that folder out.

For a WordPress site the lines look like this, with your own address and paths:

```apache
ModPagespeedLoadFromFile "https://www.example.com/wp-content/themes/" "/var/www/html/wp-content/themes/"
ModPagespeedLoadFromFile "https://www.example.com/wp-content/uploads/" "/var/www/html/wp-content/uploads/"
```

Write `https` or `http` as your visitors use it; each needs a line of its own. The lines go in Apache's server configuration, for example in the virtual host, and not in `.htaccess`. Restart Apache afterwards. Give it five minutes before you judge the result, because what mod_pagespeed already had keeps its old lifetime. Or [empty the cache](/docs/cache-modes/#flush-the-entire-cache).

We tried two other cures next to it. Apart from the last row, the files state no lifetime:

| Quiet site | Seconds to first content | KB | New visitors see a changed file |
| --- | ---: | ---: | --- |
| Default settings | 3.76<br><span style="white-space:nowrap;font-size:0.8em">(3.74–3.81)</span> | 1,826 | within 5 minutes |
| `LoadFromFile` | 2.80<br><span style="white-space:nowrap;font-size:0.8em">(2.75–2.96)</span> | 1,276 | at the next visit |
| `ImplicitCacheTtlMs`, a day | 1.86<br><span style="white-space:nowrap;font-size:0.8em">(1.81–2.88)</span> | 1,273 | not in our test |
| Files state a lifetime of a month | 2.78<br><span style="white-space:nowrap;font-size:0.8em">(2.77–2.81)</span> | 1,276 | not in our test |

All three beat the default settings in five rounds out of five, in first content and in KB. A second, lighter page agreed: 319 KB with the default settings and 185 KB with each of the three.

Don't choose the day for its 1.86 seconds. In 5 of the 15 visits we made with that setting, the first content took 2.8 to 3.0 seconds, with the same files. We don't count it as a firm gain over `LoadFromFile`.

## When you can't use LoadFromFile

The other two cures work too, but they make mod_pagespeed trust its own copy for longer. When we changed a stylesheet and a picture under the same address, new visitors were still getting the old ones at our last look, 16 minutes later on a busy site and 13 on a quiet one. Emptying the cache brought the new ones within 34 seconds. Make that part of every change, or give the changed file a new name.

**`ImplicitCacheTtlMs`** is the five minutes itself. This makes it a day, for files that state no lifetime:

```apache
ModPagespeedImplicitCacheTtlMs 86400000
```

**A stated lifetime** comes from Apache's `mod_expires`. On Debian and Ubuntu, `sudo a2enmod expires` switches it on. Put these lines in the virtual host and restart Apache. We tried them with CSS, JavaScript and JPEG files:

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

Be careful with `.htaccess`. On Ubuntu as installed these lines do nothing there, without any message. Where the server allows only `AllowOverride FileInfo`, every file under that folder answered with error 500.

Visitors' browsers keep files for longer as well, and you can't empty those. An original that Apache sends carries the whole month. A file that the optimizer serves at its own address says a day at most, with either cure. WordPress puts a version number in the addresses of its stylesheets and scripts, so an update that raises the number gets past old copies. Pictures have no such number.

## How we tested, and what this doesn't show

We measured on 31 December 2026 and in the night after it, with the released packages: mod_pagespeed 2.14.0-r1 and pagespeed-optimizer 2.14.0, on Apache 2.4.58 and Ubuntu 24.04. The module without the optimizer did no better on the quiet site: 1,825 KB.

The visitor was Chrome with a phone's screen size and a processor slowed down four times, on a line of 1.6 Mbit/s with a 150 ms round trip. Every visit was a first visit with an empty browser cache. The figures are medians of five rounds, and the table gives the lowest and highest in brackets. We tried the commands on a small site of their own; the count check ran there without the optimizer.

`LoadFromFile` was measured with the whole test site named in one line, not with the WordPress folders above. It didn't bring back all of the busy site's gain: 2.80 seconds to the first content, against 1.92. Three scripts in the page's head kept arriving as originals, and we don't know why.

This is one machine, one phone, one line and three pages of our own, two of them in the quiet test. We didn't test nginx, a real shop or returning visitors. Your gain depends on your pages.
