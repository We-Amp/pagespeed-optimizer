---
title: 'The first visitor after a quiet spell can get the originals'
seoTitle: 'mod_pagespeed on a quiet site: state a file lifetime'
description: 'On a quiet site mod_pagespeed can bring the next visitor nothing when files state no cache lifetime. What we measured, how to check yours, what to change.'
date: 2026-12-31
author: 'Otto van der Schaaf'
tags: ['caching', 'wordpress', 'performance', 'configuration']
product: '1.1'
draft: false
---

We ran mod_pagespeed on a test site and let twelve minutes pass between visits. The next visitor got nothing out of it. Their phone loaded 1,826 KB; without mod_pagespeed it was 1,823 KB. The first content appeared no sooner.

The files on that site stated no cache lifetime. That is how Apache served them as installed, and mod_pagespeed then keeps its results for five minutes. Once we gave the files a lifetime of a month, the visitor after twelve quiet minutes loaded 547 KB less and saw the first content 0.9 seconds sooner.

If your site has quiet hours, or pages that are opened only now and then, this may be happening to you. You can check it in a few minutes.

## What we measured

The page is an article of our own with photos, stylesheets and scripts. Each measured visitor was new, on a phone with a slow line. On the busy site someone else had opened the page ten seconds earlier. On the quiet site the last visitor had left 12 to 15 minutes earlier.

<figure class="not-prose" style="margin:2.2rem 0">
<div style="display:flex;flex-wrap:wrap;gap:1.75rem 2rem">
<svg viewBox="0 0 340 218" role="img" aria-labelledby="qs-paint" style="flex:1 1 280px;min-width:0;max-width:420px;height:auto;font-family:var(--font-sans)">
<desc id="qs-paint">Bar chart, seconds until the first content. Busy site: 3.73 s without mod_pagespeed, 1.92 s with it. Quiet site: 3.72 s without, 3.76 s with it, 2.84 s with it when the files state a lifetime of one month.</desc>
<text x="0" y="14" font-size="14" font-weight="650" fill="#17140c" text-anchor="start">First content on screen, seconds</text>
<text x="0" y="40" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Busy site</text>
<text x="96" y="59.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">without</text>
<path d="M104 47h170.445q3 0 3 3v10q0 3 -3 3h-170.445z" fill="#8a8678"/>
<text x="283.445" y="59.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">3.73</text>
<text x="96" y="79.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with</text>
<path d="M104 67h86.28q3 0 3 3v10q0 3 -3 3h-86.28z" fill="#17140c"/>
<text x="199.28" y="79.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1.92</text>
<text x="0" y="105" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Quiet site</text>
<text x="96" y="124.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">without</text>
<path d="M104 112h169.98q3 0 3 3v10q0 3 -3 3h-169.98z" fill="#8a8678"/>
<text x="282.98" y="124.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">3.72</text>
<text x="96" y="144.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with</text>
<path d="M104 132h171.84q3 0 3 3v10q0 3 -3 3h-171.84z" fill="#17140c"/>
<text x="284.84" y="144.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">3.76</text>
<text x="96" y="164.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with, one month</text>
<path d="M104 152h129.06q3 0 3 3v10q0 3 -3 3h-129.06z" fill="#17140c"/>
<text x="242.06" y="164.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">2.84</text>
<line x1="104" y1="44" x2="104" y2="175" stroke="#8a8678"/>
<line x1="104" y1="175" x2="290" y2="175" stroke="#8a8678"/>
<line x1="104" y1="175" x2="104" y2="180" stroke="#8a8678"/>
<text x="104" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">0</text>
<line x1="150.5" y1="175" x2="150.5" y2="180" stroke="#8a8678"/>
<text x="150.5" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">1</text>
<line x1="197" y1="175" x2="197" y2="180" stroke="#8a8678"/>
<text x="197" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">2</text>
<line x1="243.5" y1="175" x2="243.5" y2="180" stroke="#8a8678"/>
<text x="243.5" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">3</text>
<line x1="290" y1="175" x2="290" y2="180" stroke="#8a8678"/>
<text x="290" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">4</text>
</svg>
<svg viewBox="0 0 340 218" role="img" aria-labelledby="qs-data" style="flex:1 1 280px;min-width:0;max-width:420px;height:auto;font-family:var(--font-sans)">
<desc id="qs-data">Bar chart, KB loaded. Busy site: 1823 KB without mod_pagespeed, 1271 KB with it. Quiet site: 1823 KB without, 1826 KB with it, 1276 KB with it when the files state a lifetime of one month.</desc>
<text x="0" y="14" font-size="14" font-weight="650" fill="#17140c" text-anchor="start">Data loaded, KB</text>
<text x="0" y="40" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Busy site</text>
<text x="96" y="59.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">without</text>
<path d="M104 47h166.539q3 0 3 3v10q0 3 -3 3h-166.539z" fill="#8a8678"/>
<text x="279.539" y="59.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,823</text>
<text x="96" y="79.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with</text>
<path d="M104 67h115.203q3 0 3 3v10q0 3 -3 3h-115.203z" fill="#17140c"/>
<text x="228.203" y="79.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,271</text>
<text x="0" y="105" font-size="12.5" font-weight="600" fill="#17140c" text-anchor="start">Quiet site</text>
<text x="96" y="124.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">without</text>
<path d="M104 112h166.539q3 0 3 3v10q0 3 -3 3h-166.539z" fill="#8a8678"/>
<text x="279.539" y="124.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,823</text>
<text x="96" y="144.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with</text>
<path d="M104 132h166.818q3 0 3 3v10q0 3 -3 3h-166.818z" fill="#17140c"/>
<text x="279.818" y="144.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,826</text>
<text x="96" y="164.5" font-size="12.5" font-weight="400" fill="#55524a" text-anchor="end">with, one month</text>
<path d="M104 152h115.668q3 0 3 3v10q0 3 -3 3h-115.668z" fill="#17140c"/>
<text x="228.668" y="164.5" font-size="13" font-weight="600" fill="#17140c" text-anchor="start">1,276</text>
<line x1="104" y1="44" x2="104" y2="175" stroke="#8a8678"/>
<line x1="104" y1="175" x2="290" y2="175" stroke="#8a8678"/>
<line x1="104" y1="175" x2="104" y2="180" stroke="#8a8678"/>
<text x="104" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">0</text>
<line x1="150.5" y1="175" x2="150.5" y2="180" stroke="#8a8678"/>
<text x="150.5" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">500</text>
<line x1="197" y1="175" x2="197" y2="180" stroke="#8a8678"/>
<text x="197" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">1,000</text>
<line x1="243.5" y1="175" x2="243.5" y2="180" stroke="#8a8678"/>
<text x="243.5" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">1,500</text>
<line x1="290" y1="175" x2="290" y2="180" stroke="#8a8678"/>
<text x="290" y="194" font-size="12" font-weight="400" fill="#55524a" text-anchor="middle">2,000</text>
</svg>
</div>
<figcaption style="font-size:0.875rem;line-height:1.5;color:var(--color-text-muted);margin-top:0.9rem">The article, without and with mod_pagespeed 2.14.0; “one month” means that the files state that lifetime. Medians of five rounds. Shorter is better.</figcaption>
</figure>

On the busy site mod_pagespeed did its job. The visitor loaded 552 KB less and had the whole page 2.9 seconds sooner. The first content came 1.8 seconds sooner in this run. In two of three earlier rounds the gain was smaller, down to 0.7 seconds.

On the quiet site nearly every file arrived as the original. We looked at 30 quiet visits, in three set-ups of mod_pagespeed, and in each of them at most one file was an optimized one.

| Site | First content, s | Whole page, s | KB |
| --- | ---: | ---: | ---: |
| Busy, without | 3.73<br><span style="white-space:nowrap;font-size:0.8em">(3.71–3.74)</span> | 10.28<br><span style="white-space:nowrap;font-size:0.8em">(8.62–10.33)</span> | 1,823 |
| Busy, with | 1.92<br><span style="white-space:nowrap;font-size:0.8em">(1.89–1.99)</span> | 7.42<br><span style="white-space:nowrap;font-size:0.8em">(6.93–7.42)</span> | 1,271 |
| Quiet, without | 3.72<br><span style="white-space:nowrap;font-size:0.8em">(3.69–3.74)</span> | 10.30<br><span style="white-space:nowrap;font-size:0.8em">(7.42–10.51)</span> | 1,823 |
| Quiet, with | 3.76<br><span style="white-space:nowrap;font-size:0.8em">(3.70–3.83)</span> | 8.67<br><span style="white-space:nowrap;font-size:0.8em">(7.53–10.29)</span> | 1,826 |
| Quiet, with, one month | 2.84<br><span style="white-space:nowrap;font-size:0.8em">(2.77–2.94)</span> | 6.11<br><span style="white-space:nowrap;font-size:0.8em">(6.08–6.67)</span> | 1,276 |

The rows say whether mod_pagespeed was on. The figures are medians, with the lowest and highest of five rounds in brackets. The data loaded was the same in each round, except for the busy visitor with mod_pagespeed: 1,271 to 1,341 KB.

Don't read a gain into the 8.67 seconds on the quiet site. The whole-page time of the untouched site moved by up to 2.9 seconds between rounds, and this visitor loaded nearly the same files.

A second, lighter page showed the same pattern. On the quiet site it went from 317 KB to 319 KB with mod_pagespeed, and to 185 KB once its files stated a month.

## Why the quiet visitor gets the originals

mod_pagespeed never makes a page wait for an optimization. It sends the page at once, works in the background, and uses the results for later visitors. Until an optimized file exists, the original goes out.

An optimized file is only good for as long as the original it was made from. If the original states a lifetime, in a `Cache-Control` or `Expires` header, mod_pagespeed uses that. If it states none, mod_pagespeed assumes [five minutes](/docs/configuration/#implicitcachettlms). After that it has to look at the original again, because the file may have changed.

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
<svg viewBox="0 0 340 178" role="img" aria-labelledby="qs-month" style="flex:1 1 280px;min-width:0;max-width:420px;height:auto;font-family:var(--font-sans)">
<desc id="qs-month">Timeline. A visitor comes at minute 0. The optimized files stay usable for a month. The next visitor comes at minute 12 and gets optimized files.</desc>
<text x="0" y="14" font-size="14" font-weight="650" fill="#17140c" text-anchor="start">Files state a month</text>
<text x="6" y="44" font-size="12.5" font-weight="400" fill="#17140c" text-anchor="start">Visitor</text>
<circle cx="12" cy="58" r="5" fill="#17140c"/>
<line x1="12" y1="63" x2="12" y2="112" stroke="#17140c"/>
<text x="258" y="44" font-size="12.5" font-weight="400" fill="#17140c" text-anchor="middle">Next visitor</text>
<circle cx="258" cy="58" r="5" fill="#17140c"/>
<line x1="258" y1="63" x2="258" y2="112" stroke="#17140c"/>
<rect x="12" y="78" width="307.5" height="24" fill="#17140c"/>
<text x="20" y="94.5" font-size="12.5" font-weight="600" fill="#ffffff" text-anchor="start">usable, for a month</text>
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
<figcaption style="font-size:0.875rem;line-height:1.5;color:var(--color-text-muted);margin-top:0.9rem">The bar shows the optimized files. Between the two visits nobody asks for the files, so nothing renews them. What the visitor at minute 12 gets depends on the lifetime the files state.</figcaption>
</figure>

On a busy site the next visitor is never far away, so few people meet the expired files. On a quiet site every visitor can be the first one after the five minutes. Their visit starts the work again, too late for themselves. By the time somebody else comes, the results may have expired once more.

## Check your own site

**Do your files state a lifetime?** Ask for one image and one stylesheet from your site. `?PageSpeed=off` shows the answer [as your site gives it](/docs/is-it-working/#turn-it-off-for-one-request), without what mod_pagespeed adds:

```bash
curl -s -o /dev/null -D - \
  'https://<your-domain>/<your-image>.jpg?PageSpeed=off' \
  | grep -i -E '^(cache-control|expires):'
```

A lifetime is a `max-age` in `Cache-Control`, or a date in `Expires`. If nothing is printed, the file states none. With a CDN in front, you see the CDN's answer; [ask the server itself](/docs/is-it-working/#before-dns) instead.

**Does the quiet visitor miss out?** Pick a page that nobody opens for ten minutes. Then run this twice, a few seconds apart:

```bash
curl -s 'https://<your-domain>/<your-page>/' \
  | grep -o '[^"]*\.pagespeed\.[^"]*' | wc -l
```

It counts the optimized files that the page names. A low number first and a higher one after it means that the first visitor got originals. If both numbers are the same and above zero, somebody else, a crawler perhaps, may have opened the page in between.

You can see it in the browser too. Open the developer tools, go to the network panel, tick "Disable cache" and type `.pagespeed.` in the filter. Load the page after ten quiet minutes, then once more.

## The cure: state a lifetime

These are the lines we measured with. They use Apache's `mod_expires` and go in the virtual host, or in `.htaccess` if your host allows it there:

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

On Debian and Ubuntu, `sudo a2enmod expires` switches the module on; restart Apache afterwards. Pages are left out on purpose: HTML should stay fresh. On nginx the directive is `expires`, but we have not measured there.

With these lines the visitor to the quiet site did better on every figure, in five rounds out of five. Their browser cache was empty, so the lifetime saved them nothing by itself. It kept the optimized files usable. They did not get all of the busy site's gain: the first content came at 2.84 seconds, against 1.92 on the busy site. This test doesn't show where the rest went.

A lifetime helps only if it is longer than your quiet spells. An hour does nothing for a page that is opened twice a day.

## What a long lifetime costs

A file that changes under the same address can stay old, in two places.

- **In your visitors' browsers.** A browser that stored the file may use it for up to a month without asking. You cannot call it back.
- **In mod_pagespeed.** It keeps working from its own copy until the lifetime ends, so new visitors can get the old file too. This one you can clear: [empty the cache](/docs/cache-modes/#flush-the-entire-cache) after the change.

WordPress puts a version number in the addresses of its stylesheets and scripts. When a theme or plugin update raises that number, the address is new and the old copy doesn't matter. If you edit a stylesheet by hand and the number stays the same, it does.

Pictures have no such number. If you replace a picture, give the new one a new file name. If you often replace pictures under the same name, state a shorter lifetime for images: a day still covers a page that is opened every few hours. Our page on [Cache-Control headers](/docs/cache-control/) has more on choosing one.

## If you can't set a lifetime

mod_pagespeed's own five minutes is a setting, `ImplicitCacheTtlMs`. It applies only to files that state no lifetime.

> **[tonight's result: for the article on the quiet site, with files that state no lifetime: (1) the setting or settings tried and their exact values; (2) first content in seconds, whole page in seconds and KB, each as median with lowest and highest, and the number of rounds; (3) the same three figures for 2.14.0 with its defaults in the same run; (4) after a file changes under the same address, how long until a new visitor gets the new one, with the setting and with the defaults; (5) which setting we advise, if any.]**

## How we tested, and what this doesn't show

We measured on 31 December 2026 with mod_pagespeed 2.14.0 on Apache and pagespeed-optimizer 2.14.0, both as released and with their default settings. The module without the optimizer gave the same result on the quiet site: 1,825 KB.

The visitor was Chrome with a phone's screen size and a processor slowed down four times, on a line of 1.6 Mbit/s with a 150 ms round trip. Every visit was a first visit with an empty browser cache. The figures are medians of five rounds.

This is one server and a few pages of our own; the quiet test covered two of them. We did not test nginx, a real shop or returning visitors. Your gain depends on your pages. The five minutes don't, unless you change the setting or your files state a lifetime of their own.
