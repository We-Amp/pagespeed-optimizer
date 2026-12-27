---
title: 'Set Cache-Control headers'
description: 'no-cache vs no-store vs must-revalidate, quoted from RFC 9111, and which Cache-Control headers to set on your origin for mod_pagespeed.'
order: 21
group: 'Configure'
lastUpdated: 2026-12-27
---

:::note[Since 2.0]
The recommendations on this page rely on conditional revalidation, which the
2.0 line introduced. Without it, `must-revalidate` causes full origin
re-fetches on every stale request. Upgrade before following them.
:::

Your origin's `Cache-Control` headers directly control how mod_pagespeed caches
and serves your content. Getting these right prevents stale content and cuts
unnecessary origin traffic.

When your origin sends no `Cache-Control` header, the optimizer's nginx module
applies configurable defaults (HTML: `no-cache`, CSS/JS: 300s, images: 1800s in
[safe mode](/docs/cache-modes/)) and logs
a warning. The in-process module on Apache, nginx and IIS has no such defaults
or warning. Explicit headers are better than relying on
[these fallback TTLs](/blog/default-cache-ttl-heuristic-freshness/).

## no-cache vs no-store vs must-revalidate (RFC 9111) {#no-cache-no-store-must-revalidate}

`no-store` means a cache must not keep a copy at all. `no-cache` means a cache
may keep a copy, but must check with the origin before every reuse.
`must-revalidate` means a cache may reuse its copy while it is fresh, and must
check with the origin once it is stale. The definitions below quote
[RFC 9111](https://www.rfc-editor.org/rfc/rfc9111), the HTTP caching standard.

- **`no-store`** (response, Section 5.2.2.5): "a cache MUST NOT store any part
  of either the immediate request or the response and MUST NOT use the response
  to satisfy any other request." It applies to private and shared caches. As a
  request directive (Section 5.2.1.5), "a cache MUST NOT store any part of
  either this request or any response to it."
- **`no-cache`** (response, Section 5.2.2.4): without an argument, "the response
  MUST NOT be used to satisfy any other request without forwarding it for
  validation and receiving a successful response." It does not forbid storing
  the response; `no-store` is the directive that does (Section 3). As a request directive
  (Section 5.2.1.4), "the client prefers a stored response not be used to
  satisfy the request without successful validation on the origin server."
- **`must-revalidate`** (Section 5.2.2.2): "once the response has become stale,
  a cache MUST NOT reuse that response to satisfy another request until it has
  been successfully validated by the origin" (Section 4.3). A cache that cannot reach the
  origin "MUST generate an error response rather than reuse the stale
  response", normally a 504.
- **`proxy-revalidate`** (Section 5.2.2.8): the same rule for shared caches
  only; it "does not apply to private caches."
- **`max-age=0`** (Section 5.2.2.1): the response is "considered stale after its
  age is greater than the specified number of seconds", so with 0 it is stale
  at once. On its own it does not forbid serving stale: a cache that is
  disconnected, or that the client allows with `max-stale`, may still use it
  (Section 4.2.4). Add `must-revalidate` or use `no-cache` to rule that out.

The practical difference: `no-cache` and `max-age=0, must-revalidate` both
send every reuse to the origin, and when the response carries an `ETag` or
`Last-Modified`, a `304 Not Modified` answer saves sending the body again. `no-store` leaves nothing to revalidate, so every request is a
full fetch.

What mod_pagespeed does with them: it does not cache `no-store` responses and
passes them through unchanged. When the origin states no lifetime for HTML, the
optimizer's nginx module uses a stored page only after the origin confirmed it,
and sends it with `no-cache` by default. In the default safe
[cache mode](#cache-mode) it adds `must-revalidate` to the `Cache-Control` of
optimized CSS, JavaScript and images.

## Recommended headers by content type

### HTML pages

```http
Cache-Control: public, max-age=60, must-revalidate
ETag: "content-hash-or-version"
```

HTML references hashed assets. A deploy changes HTML content to point at new
asset URLs. Short `max-age=60` provides one minute of caching. With conditional
revalidation, stale requests are cheap — origin returns 304 when content hasn't
changed.

Use `max-age=0` only when absolute real-time freshness is required (stock
tickers, live scores). Every request with `max-age=0` triggers a conditional
revalidation, which means an origin round-trip even when content hasn't changed.

### Hashed static assets (CSS/JS with fingerprints)

```http
Cache-Control: public, max-age=31536000, immutable
```

The URL changes on every build. Content at a given URL never changes.
mod_pagespeed strips `immutable` from its transformed output — the optimized
bytes depend on mutable config and software version — but preserves the long
TTL, capping max-age at `pagespeed_immutable_max_age` (default: 7 days).

### Non-hashed static assets

```http
Cache-Control: public, max-age=3600, must-revalidate
ETag: "file-mtime-and-size"
```

The URL is stable but content may change. Short max-age with `must-revalidate`
keeps content fresh. Conditional revalidation makes the revalidation cheap.

### User-uploaded images

```http
Cache-Control: public, max-age=86400
```

User images rarely change at the same URL. 24-hour caching is reasonable.
If images can be replaced at the same URL, add `must-revalidate` and an `ETag`.

### API responses and dynamic content

```http
Cache-Control: no-store
```

mod_pagespeed does not cache `no-store` responses. The response passes through
unchanged.

## Framework configuration

| Framework          | Where to Set Headers                | HTML                          | Hashed Assets                 |
| ------------------ | ----------------------------------- | ----------------------------- | ----------------------------- |
| **nginx** (static) | `nginx.conf` per `location`         | `max-age=60, must-revalidate` | `max-age=31536000, immutable` |
| **Apache**         | `.htaccess` `Header set`            | `max-age=60, must-revalidate` | `max-age=31536000, immutable` |
| **Next.js 13+**    | `next.config.js` `headers()`        | `max-age=60, must-revalidate` | Automatic for `_next/static/` |
| **Astro 4+**       | Server adapter `headers`            | `max-age=60, must-revalidate` | Automatic via content hashing |
| **Rails 7+**       | `config.public_file_server.headers` | `max-age=60, must-revalidate` | Automatic via Propshaft       |
| **WordPress**      | Cache plugin or `.htaccess`         | `max-age=60, must-revalidate` | Theme-dependent               |

## PURGE vs natural expiration

`PURGE` immediately invalidates all cached variants for a URL. Use it for
urgent content corrections. For routine deploys, let `must-revalidate` handle
freshness — conditional revalidation is cheaper than purge-and-rebuild
because it preserves optimized image variants (AVIF, WebP) when only the HTML
changed. See [304 conditional revalidation vs PURGE](/blog/conditional-revalidation-304-vs-active-purge/)
for when each is the right invalidation strategy.

## Cache mode

The `pagespeed_cache_mode` directive of the optimizer's nginx module controls
how mod_pagespeed assembles Cache-Control headers on optimized responses. The
in-process module on Apache, nginx and IIS does not have it. Safe mode (the default) adds
`must-revalidate` and uses short TTLs for quick recovery from
misconfigurations. Aggressive mode uses long TTLs with `public` for maximum
cache efficiency. See [Cache Modes](/docs/cache-modes/) for full details, or
[the safety math behind must-revalidate vs aggressive TTLs](/blog/cache-mode-safety-must-revalidate-vs-aggressive/)
for how each mode trades freshness against origin load.

## mod_pagespeed directives {#modpagespeed-directives}

These directives belong to the optimizer's nginx module (see
[worker configuration](/docs/worker-configuration/)); the in-process module on
Apache, nginx and IIS does not have them. They control the default max-age
values applied when origin responses lack a `Cache-Control` header. They do not
override explicit origin headers.

```nginx
pagespeed_html_max_age 0;      # Default for HTML (seconds, default: 0 = no lifetime)
pagespeed_css_max_age 300;     # Default for CSS/JS (seconds, safe: 300, aggressive: 86400)
pagespeed_image_max_age 1800;  # Default for images (seconds, safe: 1800, aggressive: 86400)
```

When `pagespeed_html_max_age` is 0 and the origin sends no `Cache-Control` or
`Expires`, a page is stored only when it has an `ETag` or `Last-Modified`. The
module then asks the origin before every use and sends the stored page with
`Cache-Control: no-cache`, so the client must revalidate on every request. A page
without these headers is not stored, and it is passed on without HTML
optimization.

The lifetime counts from when the page was made, not from when nginx received
it. When nginx fetches your pages through a CDN or another cache that sends an
`Age` header, that age counts too. A page that is already older than the lifetime
you set is then checked with the site on every request. Set a longer lifetime
than the CDN keeps its copies. If you cannot, leave its `Age` header out with
`proxy_hide_header Age;`. That has a price: nginx then counts the full lifetime again
from the moment it receives the page, and visitors no longer see the real age.

### Conditional revalidation

```nginx
pagespeed_conditional_revalidation on;   # default: on
```

When enabled, stale cache entries with stored `ETag` or `Last-Modified` values
trigger conditional requests (`If-None-Match` / `If-Modified-Since`) instead of
full re-fetches. On 304, the cached content is refreshed without re-downloading
or re-optimizing. Disable only if your origin mishandles conditional requests.

### Browser force-refresh

```nginx
pagespeed_ignore_client_directives reload-files,no-transform;   # the default
```

When a user performs a force-refresh (Ctrl+F5 or Shift+Reload), the browser sends
`Cache-Control: no-cache` or `max-age=0` (or, when the request has no
`Cache-Control` header, `Pragma: no-cache`). mod_pagespeed detects these signals
and forces revalidation against your origin, even if the cached entry is fresh.

For HTML, this is enabled by default — users expect force-refresh to fetch the latest
page. For images, CSS, and JS, it is off by default to prevent unnecessary origin
load. Set `pagespeed_ignore_client_directives no-transform;` if you want
force-refresh to apply to all content types.

When conditional revalidation is also enabled (the default), force-refresh uses
`If-None-Match` / `If-Modified-Since` to avoid re-downloading unchanged content.

`pagespeed_ignore_client_directives` (from 2.14.0; on 2.13.0 and earlier use the
two older directives below) lists what the module ignores in a client's own
`Cache-Control` or `Pragma` header: `reload-html` (a reload of a page), `reload-files` (a reload of anything
else) and `no-transform` (never acted on by this module), or `none` or `all`. To
answer every reload from the cache, set `all`; to check every reload at the
origin, set `none`. The two older directives, `pagespeed_force_refresh_html` and
`pagespeed_force_refresh`, keep working: each changes its one word in the
inherited list.

The response to a request with `Cache-Control: no-store` is never stored,
whatever the directive says.

## Cache-extension filters

The filters in this section belong to the in-process module on Apache,
nginx and IIS. They extend browser cache lifetimes and manage resource URLs
across domains. Browsers cache resources for a year, but pick up updated
content the moment a resource changes, because the URL carries a content
hash. The `extend_cache` CoreFilter drives this: it sets a 1-year cache
lifetime on CSS, JS, and image URLs.

### extend_cache {#extend_cache}

[Full guide →](/docs/filters/extend_cache/)

**Core filter.** `extend_cache` rewrites the URLs of stylesheets, scripts, and images to carry a content hash, giving each resource a `.pagespeed.ce.` URL, and serves those resources with a one-year `Cache-Control: max-age`. When the original file changes, its hash changes too: once the module's cached copy of the original expires (origin lifetime, or `ImplicitCacheTtlMs` when none is set), the page points at a new URL. A proxy or CDN may cache `.pagespeed.` files for as long as their `Cache-Control` header says. You do not have to purge them when a file changes: the changed file gets a new URL. Live demo: [extend_cache](/examples/extend_cache/).

```html
<!-- before -->
<link rel="stylesheet" href="/css/site.css" />

<!-- after: served with Cache-Control: max-age=31536000 -->
<link rel="stylesheet" href="/css/site.css.pagespeed.ce.HASH.css" />
```

#### When it helps and when it does not

It helps wherever the origin cannot set long cache lifetimes itself, which is common on shared hosting and legacy applications: first visits cache every static resource for a year, and repeat visits stop revalidating them. It does nothing for resources that already carry a fingerprint and a long max-age from the build pipeline, since those URLs are already immutable in practice. It also does not make HTML cacheable: the page itself keeps its own short lifetime, because the page is what hands out the new hashed URLs after a deploy.

#### How it decides

Only resources on domains the module is authorized to rewrite are candidates, and resources already rewritten by another filter (a minified stylesheet, an optimized image) already carry a content hash, so there is nothing to extend. The one-year lifetime works because the URL is derived from the bytes: changed content gets a new URL rather than new bytes at the old one, so visitors pick it up once they load a page that references the new URL. The name is compound: it switches on `extend_cache_css`, `extend_cache_images`, and `extend_cache_scripts`, and each member can be disabled on its own.

#### Risks

- HTML and the resources it references must share one configuration; a setup where two virtual hosts disagree on the same file can serve a hash that does not match. See [Virtual hosts](/docs/configuration/#virtual-hosts).
- Verify with the `X-Mod-Pagespeed` response header and a `?PageSpeedFilters=-extend_cache` comparison; [Is it working?](/docs/is-it-working/) has the steps.

#### Configuration

```apache
# Apache
ModPagespeedEnableFilters extend_cache
```

```nginx
# Nginx
pagespeed EnableFilters extend_cache;
```

The sub-filters `extend_cache_css`, `extend_cache_images`, and `extend_cache_scripts` are included when you enable `extend_cache`, which turns on all three. Each can also be enabled individually with `EnableFilters` (for example, `extend_cache_images` alone).

### extend_cache_pdfs {#extend_cache_pdfs}

[Full guide →](/docs/filters/extend_cache_pdfs/)

**Not a CoreFilter.** Applies the same content-hash-based cache extension to PDF file links. Enable this filter if your site serves PDFs that change infrequently.

```apache
# Apache
ModPagespeedEnableFilters extend_cache_pdfs
```

```nginx
# Nginx
pagespeed EnableFilters extend_cache_pdfs;
```

### rewrite_domains {#rewrite_domains}

[Full guide →](/docs/filters/rewrite_domains/)

**Not a CoreFilter. Test before deploying.** Rewrites resource URLs to use domains specified by `MapRewriteDomain` or `ShardDomain` directives. Useful for CDN integration or domain sharding.

```apache
# Apache
ModPagespeedEnableFilters rewrite_domains
```

```nginx
# Nginx
pagespeed EnableFilters rewrite_domains;
```

This filter only affects resources that mod_pagespeed does not otherwise optimize. Resources already rewritten by other filters ([`rewrite_css`](/docs/css-filters/#rewrite_css), [`rewrite_images`](/docs/image-filters/#rewrite_images), etc.) already have their domains set by those filters.

See [Domain configuration](/docs/domain-configuration/) for `MapRewriteDomain` and `ShardDomain` setup.

### local_storage_cache {#local_storage_cache}

[Full guide →](/docs/filters/local_storage_cache/)

**Retired from 2.7.0.** From 2.7.0, `local_storage_cache` is accepted and ignored: the name still works in every configuration syntax, in `EnableFilters` and in query parameters, enabling it logs one warning per process, and nothing changes in the page. Disabling or forbidding it is silent, so a configuration that still lists it keeps loading; remove the line when convenient. A rewritten page carries no local-storage cookie, script or `data-pagespeed-lsc-*` attribute, and the filter no longer adds a `Vary: User-Agent` token or a `noscript` redirect.

The filter moved the bytes of inlined images and CSS into the browser's `localStorage` and tracked them in a `_GPSLSC` cookie. That cookie grew with every stored resource until a server could start refusing requests with "400 request header too large", and `localStorage` has size limits (typically 5-10 MB per origin) and can be cleared by the user at any time. In 2.6.0 and earlier the filter still runs as described here; it is not recommended there either.

For the same repeat-view saving, use [`extend_cache`](#extend_cache): it keeps resources at external, content-hashed URLs with a one-year lifetime, with no cookie and no scripts.

## Auditing your origin

The [web console](https://we-amp.com/console/) flags URLs where the origin sends no `Cache-Control`
header. Use the URL inspector to check freshness status and identify origins that
need explicit headers.
