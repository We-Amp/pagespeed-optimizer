---
title: 'A WordPress server-side page cache plugin: control plane'
description: 'How a WordPress server-side page cache plugin sets Cache-Control on anonymous pages and purges the mod_pagespeed cache on publish, not caching in PHP.'
date: 2026-06-13
lastUpdated: 2026-11-30
author: 'Otto van der Schaaf'
tags: ["caching", "wordpress", "architecture", "operations", "nginx", "ttfb"]
draft: false
product: '2.0'
---
Hit an anonymous WordPress page through nginx with `curl -I` and read the response headers. You will almost certainly find no `Cache-Control` header at all. WordPress does not mark anonymous pages as publicly cacheable by default. That single fact is why a server-layer page cache sitting in front of WordPress so often does nothing: it sees a response it is not allowed to store, and forwards every request to PHP.

mod_pagespeed reads `Cache-Control` the way the spec says to. In the optimizer worker setup, the freshness logic honors RFC 9111 directly: `no-store` and `private` make a response uncacheable at MISS time, and `max-age=N` is used as the TTL. There is no custom header protocol to learn. So if WordPress emitted `Cache-Control: public, max-age=600` on an anonymous page, mod_pagespeed would cache that page for ten minutes. It does not, so mod_pagespeed falls back to `pagespeed_html_max_age`, which defaults to 0. That means `no-cache`: the page has to be revalidated with the origin on every request, so PHP still runs for every visitor.

The fix is to teach WordPress to send the right header, and to tell the cache when to forget. That is the entire job of the WordPress server-side page cache plugin We-Amp publishes on WordPress.org: **WeAmp Cache Control for ModPageSpeed**, now [live in the plugin directory](https://wordpress.org/plugins/weamp-cache-control-for-modpagespeed/). This post is about what it is architecturally, not a feature tour.

For reference: in RFC 9111 terms, `no-store` (Section 5.2.2.5) means a cache "MUST NOT store any part of either the immediate request or the response", while `no-cache` (Section 5.2.2.4) lets a cache keep the response but says it "MUST NOT be used to satisfy any other request without forwarding it for validation and receiving a successful response." The [Cache-Control docs](/docs/cache-control/#no-cache-no-store-must-revalidate) quote both, together with `must-revalidate`, `proxy-revalidate` and `max-age=0`.

## A WordPress server-side page cache plugin that is a control plane, not a cache

The plugin is pure PHP, and it does not cache anything itself. It is a control plane: it sets cache headers on responses and calls a purge API when content changes. The caching happens server-side. Full-page HTML caching needs mod_pagespeed with the optimizer worker (the `pagespeed-nginx` image as a reverse proxy in front of WordPress): the optimizer worker caches full HTML pages and serves them in front of PHP. The native module (the nginx and Apache packages, IIS, and the 1.15 line) optimizes pages but does not cache them, so the plugin's headers need a front cache there.

:::next-release{after="2.10.0"}
The native Apache and nginx modules also have an HTML cache, available and opt-in: `DaemonHtmlCache serve-cached-html` turns it on, and it is off by default. It needs `AgentOptimize on`, the optimizer worker set up as for the Markdown copies, and an optimizer library that publishes C API 1.15 or later; with an older library the server only reports and serves nothing from it. On nginx it also needs nginx 1.13.10 or later. WordPress pretty permalinks, which the `.htaccess` `RewriteRule` on Apache or `try_files $uri $uri/ /index.php?$args;` on nginx sends to `index.php`, are stored and served under the visitor's URL, with one internal redirect only. The cache serves only pages the origin marks cacheable, only while they are fresh, and by default only to known AI agents and AI crawlers: ordinary visitors and search engines get nothing from it unless you set `DaemonHtmlCacheServeScope all`. By default it stores and answers anonymous requests only. A request with credentials, or with a cookie outside the built-in list of analytics cookies, goes to PHP, and that includes a logged-in WordPress user, because WordPress's session cookies are never ignored. A page that repeats a cookie's value is never stored. The plugin's headers are what make a page storable there too. For WordPress page caching for every visitor, the optimizer worker setup above remains the recommended path.
:::

That split is deliberate. LiteSpeed Cache uses a similar model on its own server: the WordPress plugin is a bridge, and the server does the actual storage. LiteSpeed Cache is a strong plugin, and the two differ in the layer underneath. LiteSpeed Cache drives LiteSpeed Web Server, while WeAmp Cache Control drives mod_pagespeed's optimizer worker, which stores the pages. With the native Apache, nginx and IIS modules, its headers tell a front cache what it may store, and that cache needs its own purge.

:::next-release{after="2.10.0"}
On Apache and nginx, the module's own HTML cache, available and opt-in with `DaemonHtmlCache serve-cached-html`, also reads the plugin's headers and is cleared by its purge calls. It needs `AgentOptimize on`, the optimizer worker set up as for the Markdown copies, an optimizer library that publishes C API 1.15 or later, and on nginx, nginx 1.13.10 or later. By default it serves only known AI agents and AI crawlers and only anonymous requests, so for every visitor the optimizer worker remains the recommended page cache.
:::

It is also a different layer from the PHP-resident caches like W3 Total Cache and [WP Rocket](/alternatives/wp-rocket/). Those generate cached HTML inside PHP and serve it back through PHP (or via a generated nginx/Apache rule set). They work, and on shared hosting where you cannot install a server module, they are often the only option. WeAmp Cache Control assumes you control your server stack, because mod_pagespeed has to be installed there. That assumption narrows the audience to VPS and dedicated operators, and it is the cost of putting the cache in the server instead of in PHP.

So the plugin has two responsibilities, and they map directly onto the two halves of any cache: writing and invalidating.

## Setting the header: enabling the cache

On the request path, the plugin hooks `wp_headers` and adds `Cache-Control: public, max-age=<ttl>` to anonymous page responses. The TTL is configurable per post type in the admin UI, so your product pages and your blog posts can carry different lifetimes.

Adding the header is easy; the work is in knowing when not to. A cached anonymous page served to a logged-in user is a correctness bug, and WordPress core does not protect you from it as reliably as people assume. Core only calls `nocache_headers()` on the frontend when the admin bar is showing. A logged-in subscriber who disabled the admin bar, or any site that calls `show_admin_bar(false)`, gets no protective headers from core at all. So the plugin runs its own checks and marks those responses `no-store`, so they are never stored.

`Cache-Control: public` is withheld whenever `is_user_logged_in()`, `is_admin()`, `is_feed()`, `is_search()`, or `is_404()` is true; whenever the request path starts with `/wp-json/`, `/wp-admin/`, `/xmlrpc.php`, or `/wp-login.php`; whenever the response already carries a `Set-Cookie`; and whenever an unsupported `Vary` token is present. Logged-in users, cart cookies, and the other bypass cases instead get `Cache-Control: no-store`, evaluated against a configurable cookie bypass list (defaulting to `wordpress_logged_in_*`, `woocommerce_cart`, `woocommerce_session_*`, `comment_author_*`, and `wp-settings-*`) before any `public` header is even considered.

WooCommerce gets explicit handling because WooCommerce's own headers are not enough. Its `prevent_caching()` emits `no-cache, must-revalidate, max-age=0` (not `no-store`) for cart, checkout, and account pages, and it does not cover product pages for users with items in cart, Blocks-based cart and checkout, or Subscriptions pages. The plugin calls `is_cart()`, `is_checkout()`, and `is_account_page()` itself and emits `no-store` regardless.

On the optimizer worker, mod_pagespeed handles the cookie side itself. In current releases, a page request that carries a session cookie, or a cookie header that does not parse, is never served a stored page, and the page fetched for it is never stored. Analytics cookies such as `_ga` do not count as a session, so those visitors still get the cached anonymous page.

A front cache needs its own cookie bypass, because it knows nothing about WordPress sessions. That applies if you also run nginx `proxy_cache` in front, or put a front cache ahead of the native module. On nginx the bypass is a `map` block keyed on `$http_cookie`, wired into `proxy_no_cache` and `proxy_cache_bypass`; Varnish or a CDN needs the equivalent rule. The setup wizard offers that snippet as an optional step for sites with nginx `proxy_cache` in front. Its live check is about mod_pagespeed's own cache: once caching is on, it sends a test request with a logged-in cookie and warns if `X-PageSpeed` reports that request as answered from the cache. Setup still takes more work than a pure-PHP cache: a server component has to be installed before the plugin does anything.

:::next-release{after="2.10.0"}
On the optimizer worker, mod_pagespeed handles the cookie side itself: a page request that carries a session cookie, or a cookie header that does not parse, is never served a stored page, and the page fetched for it is never stored. Analytics cookies such as `_ga` do not count as a session, so those visitors still get the cached anonymous page.
:::

## Purging the header: invalidating the cache

On the write path, the plugin calls the mod_pagespeed purge API when content changes. The primary hook is `transition_post_status`, which fires on the publish transition and on edits to already-published posts, where the narrower `publish_post` would miss the update case. It also hooks `delete_post`, taxonomy and term changes, comment changes, theme switches, nav-menu and widget option updates, and WooCommerce stock changes (which do not run through `transition_post_status` at all). The purge scope is the exact post URL plus the homepage plus the affected archive and feed URLs.

Against the optimizer worker the call is a `POST` to the worker's `<admin-base>/v1/cache/purge` endpoint with a JSON body naming the absolute URL. The admin base is operator-configured, not a fixed top-level path. Bearer auth is sent only when the worker has an API token configured, so the plugin does not hard-require a key. Every purge target is derived from `get_permalink()` and `home_url()` and normalized — the plugin never accepts URL components from request parameters, and it refuses wildcard values outright as a contract-wide guard. With the optimizer worker there is no wildcard purge at all: a single-URL purge is exact-match, and a full flush takes a separate, explicitly confirmed request. The refusal still matters because on 1.15 a trailing `*` flushes the entire cache, so the plugin never sends one against either line. For deeper context on why one purge touches more than one cache entry, see [Cache purge in an optimizing proxy: what one URL touches](/blog/single-url-cache-purge-optimizing-proxy/).

The 1.15 line needs a clear caveat. **mod_pagespeed 1.15 does not cache HTML pages.** It is an in-process streaming rewriter; its cache holds optimized images, CSS, and JavaScript, not full pages. Worse, with the default `ModifyCachingHeaders on`, 1.15 will overwrite the plugin's `Cache-Control: public` on rewritten HTML with `max-age=0, no-cache`. So on 1.15 the plugin is a purge-only control plane: its purge calls evict optimized sub-resources, not pages. If you want full-page caching on 1.15, you put an external cache in front (nginx `proxy_cache`, Varnish, or a CDN) and set `ModifyCachingHeaders off` so the plugin's headers reach that front cache. That is documented as an advanced recipe, not a default claim. The current native module packages do not cache HTML either, so the same front-cache recipe applies to them. With the optimizer worker's reverse proxy (the `pagespeed-nginx` image), the worker caches full HTML pages itself, so no front cache is required.

:::next-release{after="2.10.0"}
The current native Apache and nginx modules can also store HTML pages themselves, with `DaemonHtmlCache serve-cached-html`. That needs `AgentOptimize on`, the optimizer worker set up as for the Markdown copies, an optimizer library that publishes C API 1.15 or later, and on nginx, nginx 1.13.10 or later. The cache is opt-in and anonymous-only by default, and its default scope covers known AI agents and AI crawlers, not ordinary visitors or search engines. A URL purge removes a stored page, so the plugin's purge calls drop those pages too. To cache pages for every visitor, use the optimizer worker or a front cache.
:::

The plugin auto-detects which one of the two is running and adjusts. The same setup wizard and purge contract cover both, which is the point of putting the control plane in WordPress and the cache in the server.

## Related

- [How to speed up a slow WordPress site](/wordpress/speed/): where server response time goes on WordPress, and which part a page cache fixes
- [Cache purge in an optimizing proxy: what one URL touches](/blog/single-url-cache-purge-optimizing-proxy/) — the cache fan-out a single purge call actually triggers
- [How to reduce TTFB: server-layer wins before a CDN](/blog/reduce-ttfb-server-layer-2026/) — why a server-side page cache is the lever for time-to-first-byte
- [Fixing LCP on WordPress](/blog/fix-lcp-wordpress-2026/) — what server-layer caching and optimization do for Largest Contentful Paint
- [How to fix Largest Contentful Paint (LCP)](/core-web-vitals/lcp/): the four LCP phases and the server-side fixes
- [Fixing CLS on WordPress](/blog/fix-cls-wordpress-2026/) — the layout-shift fixes that pair with a cacheable anonymous page
- [How to fix Cumulative Layout Shift (CLS)](/core-web-vitals/cls/): causes, thresholds and the server-side fixes
- [mod_pagespeed vs WP Rocket](/alternatives/wp-rocket/) — where the cache lives, PHP layer versus server module
- [Running mod_pagespeed with Docker Compose](/blog/run-with-docker-compose/) — standing up the optimizer worker the plugin talks to
- [Cache-Control and purging](/docs/cache-control/) — how full-page caching and invalidation work in the module
- [The WordPress plugin landing page](/wordpress/) — install steps, the worker-vs-native difference, and the FAQ

If you already run mod_pagespeed on a VPS or dedicated box, the missing piece is usually not optimization — it is that anonymous pages never get marked cacheable, so the cache never engages. The plugin closes that gap from inside WordPress without a line of server code beyond one nginx `map` block. It is free and GPL-2.0, and it is [live on WordPress.org](https://wordpress.org/plugins/weamp-cache-control-for-modpagespeed/). The server module it drives is licensed under Apache-2.0 and free to run in development and in production. Start with the module via the [install guide](/download/), then read the [Cache-Control behavior](/docs/cache-control/) so you know exactly what the plugin's headers will do once they arrive.

---

*mod_pagespeed is an open-source project originally developed at Google; the current mod_pagespeed is developed by We-Amp B.V. and is not affiliated with or endorsed by Google.*
