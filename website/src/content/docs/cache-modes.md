---
title: 'Choose a cache mode: safe vs aggressive'
description: 'Safe or aggressive Cache-Control for optimized responses in mod_pagespeed, plus the module cache reference: Cyclone, memcached, Redis, purging, IPRO.'
order: 23
group: 'Configure'
menu: true
navLabel: 'Cache modes'
lastUpdated: 2026-12-27
---

mod_pagespeed transforms your origin's content — optimizing images, minifying
CSS, and rewriting HTML. Because the output depends on mod_pagespeed's
configuration and software version, the [Cache-Control headers your origin
sends](/docs/cache-control/) don't apply verbatim to the transformed output. A misconfigured option or a software bug
can produce broken content that gets cached by browsers and CDNs.

Cache modes control how quickly you can recover from that situation. For the
reasoning behind the defaults — why `must-revalidate`, not `max-age`, is the
real safety net — see [Cache mode safety: must-revalidate vs aggressive TTL](/blog/cache-mode-safety-must-revalidate-vs-aggressive/).

Cache modes apply to the optimizer's nginx module and the ASP.NET Core
middleware. The in-process module (Apache, nginx and IIS) has no cache mode: it
serves `.pagespeed.` resources with a `max-age` of one year.

## Two modes

|                   | Safe (default)                  | Aggressive (opt-in)                           |
| ----------------- | ------------------------------- | --------------------------------------------- |
| **CSS / JS**      | `max-age=300, must-revalidate`  | `public, max-age=86400, stale-if-error=86400` |
| **Images**        | `max-age=1800, must-revalidate` | `public, max-age=86400, stale-if-error=86400` |
| **HTML**          | `no-cache` by default           | `no-cache` by default                         |
| **Recovery time** | 5–30 minutes                    | Up to 24 hours (or CDN purge)                 |
| **SWR synthesis** | Suppressed                      | Allowed                                       |
| **`immutable`**   | Stripped                        | Stripped                                      |

In the nginx module, the 300 and 1800 second lifetimes apply when the origin
sends no `Cache-Control` header. When the origin sends one, its `max-age` is
used, capped at `pagespeed_max_age` (default 86400). Safe mode
always adds `must-revalidate`. Aggressive mode adds `public` only when the
origin sent it, and adds `stale-while-revalidate` unless `pagespeed_synthesize_swr`
is off. The ASP.NET Core middleware uses the fixed values in the table and does
not synthesize `stale-while-revalidate`.

A page from the cache of the nginx module is sent with a `max-age` instead of
`no-cache` when it has a lifetime: the `max-age` the origin sent, or the value of
[`pagespeed_html_max_age`](/docs/worker-configuration/#pagespeed_html_max_age)
when the origin sent no `Cache-Control`. With `pagespeed_html_max_age 300;` that
is `must-revalidate, max-age=300` in safe mode. Browsers and shared caches can
then reuse the page for that time without asking your server. A page without a
lifetime is used from the cache only after the origin confirmed it by its `ETag`
or `Last-Modified`, and it is then sent with `no-cache`; without these headers
the page is not stored. The ASP.NET Core middleware always sends `no-cache` with
a page from its cache.

Aggressive mode lets downstream caches serve optimized content without
revalidation for the full TTL. This matches typical production CDN-backed
deployments; the tradeoff is slower recovery if a misconfiguration produces
broken output.

## Safe mode (default)

Safe mode adds `must-revalidate` to every response with a `max-age` and uses short
max-age values. After the TTL expires, downstream caches **must** revalidate
with the origin — they cannot serve stale content.

This means:

- With the default lifetimes, broken CSS self-corrects within 5 minutes and
  broken images within 30 minutes.
- Browsers ask your server for HTML on every visit, unless the origin or
  `pagespeed_html_max_age` gives it a lifetime.
- If the origin is unreachable after TTL expiry, caches return 504 rather than
  serving stale content. This is intentional — a visible error is better than
  silently serving corrupted content.

Revalidation costs little: mod_pagespeed generates ETags on all cache hits, so
most revalidation requests return 304 Not Modified with no body transfer.

## Aggressive mode

Aggressive mode uses long TTLs with `public` and `stale-if-error=86400`. CDN
edges and browsers cache content for up to 24 hours. If the origin is
unreachable, stale content is served for up to 24 hours before returning 504.

`stale-while-revalidate` synthesis is enabled by default in aggressive mode,
allowing browsers to serve stale content while revalidating in the background.

Switch to aggressive mode when:

- You have run in safe mode for at least a week without issues.
- Your optimization configuration is stable and tested.
- You have CDN purge capability for emergency corrections.
- Cache efficiency matters more than instant recovery.

## Configuration

### nginx

Safe mode is the default:

```nginx
pagespeed_cache_mode safe;
```

To opt in to aggressive mode, use this line instead. nginx accepts one
`pagespeed_cache_mode` line per block:

```nginx
pagespeed_cache_mode aggressive;
```

**Context:** `http`, `server`, `location`
**Default:** `safe`

The per-type max-age defaults change based on the active mode:

| Directive                 | Safe default  | Aggressive default |
| ------------------------- | ------------- | ------------------ |
| `pagespeed_css_max_age`   | 300 (5 min)   | 86400 (1 day)      |
| `pagespeed_image_max_age` | 1800 (30 min) | 86400 (1 day)      |

You can override these in either mode:

```nginx
pagespeed_cache_mode safe;
pagespeed_css_max_age 600;     # 10 min instead of 5
pagespeed_image_max_age 3600;  # 1 hour instead of 30 min
```

In safe mode, the response includes `must-revalidate` regardless of your
max-age value. The safety mechanism is `must-revalidate`, not the TTL.

### ASP.NET Core

```json
{
  "PageSpeed": {
    "CacheMode": "Safe",
    "CssMaxAgeSeconds": 300,
    "ImageMaxAgeSeconds": 1800
  }
}
```

| Option               | Type   | Default                          | Description                                      |
| -------------------- | ------ | -------------------------------- | ------------------------------------------------ |
| `CacheMode`          | string | `Safe`                           | `Safe` or `Aggressive`.                          |
| `CssMaxAgeSeconds`   | int    | 300 (safe) / 86400 (aggressive)  | Max-age for CSS and JS cache hits.               |
| `ImageMaxAgeSeconds` | int    | 1800 (safe) / 86400 (aggressive) | Max-age for image cache hits.                    |
| `HtmlMaxAgeSeconds`  | int    | 0                                | How long a page without a stated lifetime may be used from the cache. 0: such a page is not stored. Browsers always get `no-cache` for HTML. |

## What about `immutable`?

mod_pagespeed strips `immutable` from all transformed content in both modes.
Your origin may send `Cache-Control: immutable` for fingerprinted assets, but
mod_pagespeed's output depends on mutable state (configuration, software version,
capability detection). The long TTL from `pagespeed_immutable_max_age` is
preserved in aggressive mode — you get the cache performance without a false
immutability claim.

## CDN considerations

`must-revalidate` in safe mode means CDN edges must revalidate after TTL expiry.
If the origin is unreachable, the CDN returns 504 instead of serving stale
content. This is by design.

In aggressive mode, `stale-if-error=86400` allows CDN edges to serve stale
content for up to 24 hours during origin outages.

Some CDN configurations can override origin cache headers (e.g., Cloudflare
"Cache Everything" page rules with edge TTL). These CDN-level overrides take
precedence over mod_pagespeed's headers.

For CDN-specific guidance including Vary header recommendations, see
[CDN Integration](/docs/cdn-integration/).

<a id="cyclone-cache"></a>

## Native module cache storage

For a step-by-step setup of this cache (path, size, memcached, Redis, purging
and sizing), see [Configure the cache](/docs/cache-configuration/).

The in-process module (Apache, nginx, IIS) and the reverse-proxy worker both
build on Cyclone Cache, the memory-mapped cache backend (open source:
[cyclone-cache on GitHub](https://github.com/We-Amp/cyclone-cache)). The worker's own
cache path, sizing and threading flags are in the
[worker configuration](/docs/worker-configuration/); the rest of this page is the
in-process module's cache reference:
[cache path and size](#native-module-file-cache),
[memory usage](#memory-usage-and-monitoring), the
[RAM tier](#ram-cache-tier) and [legacy LRU directives](#legacy-lru-directives),
[zero-copy serving](#zero-copy-serving), the
[shared memory metadata cache](#shared-memory-metadata-cache),
external cache backends ([memcached](#memcached) and [Redis](#redis)),
cache flushing and purging ([the flush file](#flush-the-entire-cache),
[the admin page](#purge-via-admin-page), [the PURGE method](#purge-via-http-purge-method),
and [multi-server scope](#multi-server-deployments)),
[cache sizing](#cache-sizing),
[IPRO](#in-place-resource-optimization-ipro-considerations),
[fetch and performance](#fetch-and-performance) and
[additional cache directives](#additional-cache-directives).

Key properties:

- **Fixed-size cache file:** the cache never grows beyond the configured size. It is written as a ring, so when it is full the oldest entries are overwritten first.
- **Lock-free reads** — concurrent requests read from the cache without blocking each other.
- **Memory-mapped I/O** — the operating system manages which parts of the cache file are held in RAM. Frequently accessed entries stay in memory without a separate in-process cache layer.
- **Shared across processes** — nginx worker processes and Apache prefork children all share the same cache file. No duplication, no coordination overhead.

### Cache path and size {#native-module-file-cache}

`FileCachePath` sets the directory of the cache. On nginx it is required wherever
the module is on or in standby. Cyclone Cache keeps its own file inside that
directory. Set the path and size:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed FileCachePath /var/cache/pagespeed;
pagespeed FileCacheSizeKb 2097152;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedFileCachePath /var/cache/pagespeed
ModPagespeedFileCacheSizeKb 2097152
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed FileCachePath %ProgramData%\We-Amp\PageSpeed\Cache
pagespeed FileCacheSizeKb 2097152
```

The installed `pagespeed.config` sets `C:\ProgramData\We-Amp\PageSpeed\cache`. The IIS app pool identity must have write access to this directory. The installer configures permissions automatically.

On IIS, a site that does not set its own `FileCachePath` gets its own directory below the configured one, `<FileCachePath>/<site id>`, so sites do not share a cache file. On IIS the shared-memory metadata cache lives inside each worker process, which is why its default size is smaller there (`DefaultSharedMemoryCacheKB` `5120`), and `LRUCacheKbPerProcess` defaults to `10240`.

</div>

The default cache size is sufficient for most sites. See [Cache sizing](#cache-sizing) below for guidance on larger deployments.

### Memory usage and monitoring

Because Cyclone Cache is memory-mapped, standard per-process memory metrics
can be misleading. Pages of the cache file that a worker has touched are
counted in that worker's resident memory (`RSS` in `top`/`htop`,
`VmRSS`/`VmHWM` in `/proc`), so a busy server can show workers whose resident
size approaches the size of the cache file. This is expected and healthy:

- The cache pages are **shared** — there is one copy in the operating
  system's page cache, no matter how many workers show it in their RSS.
  Summing RSS across workers counts that one copy once per worker.
- The pages are **reclaimable** — they are clean, file-backed memory, the
  first thing the kernel drops under memory pressure, with no writeback cost.
  They never contribute to out-of-memory conditions the way private
  allocations do.

To monitor actual per-worker memory consumption on Linux:

- **`RssAnon`** in `/proc/<pid>/status` is the private (anonymous) memory a
  worker really owns — this is the number to alert on and to compare across
  releases or configurations.
- **`Pss` / `Pss_File`** in `/proc/<pid>/smaps_rollup` give a deduplicated
  view if you need a single per-process figure that fairly splits shared
  pages.
- **Memory pressure** (`/proc/pressure/memory`, or `memory.pressure` in
  cgroup v2) tells you whether the system is actually short on memory —
  rising cache RSS with flat pressure means the OS is simply making good use
  of free RAM.

When setting container or cgroup memory limits, remember that the page cache
for the cache file counts against the limit but is evicted automatically as
the limit is approached. You do not need to reserve the full cache file size
as RAM; size limits for the application's private memory plus your desired
hot working set.

On Windows/IIS the same principle applies: shared cache file pages appear in
each worker process's working set but exist once in system file cache, and
are trimmed automatically under memory pressure.

### RAM cache tier

Cyclone Cache is memory-mapped, so cache hits are served straight from the mapped cache file and the operating system decides which entries stay in RAM. There is no separate per-process LRU cache layer.

Cyclone can additionally keep a per-process RAM tier in front of the mapped file, controlled by `CycloneRamCacheKb`:

| Value    | Effect                                                                                         |
| -------- | ---------------------------------------------------------------------------------------------- |
| `0`      | RAM tier off — reads come from the memory-mapped cache file. Default.                                                |
| positive | RAM tier of that size in KB, per process.                                                      |
| `-1`     | Sizes the RAM tier from `LRUCacheKbPerProcess`. Not the default.                                |

Leave the RAM tier off unless a measurement says otherwise: the memory-mapped file already keeps hot entries in RAM through the page cache, so a RAM tier mostly duplicates those bytes — once per worker process.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed CycloneRamCacheKb 8192;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedCycloneRamCacheKb 8192
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed CycloneRamCacheKb 8192
```

</div>

### Legacy LRU directives

`LRUCacheKbPerProcess` and `LRUCacheByteLimit` are accepted for compatibility. With the Cyclone backend, `LRUCacheKbPerProcess` matters in two cases only: it sizes the RAM tier when `CycloneRamCacheKb` is `-1`, and it sizes the in-memory fallback cache when the Cyclone Cache file cannot be created (for example, an unwritable cache directory). `LRUCacheByteLimit` has no effect with the Cyclone backend.

### Zero-copy serving

Two related options reduce or skip the per-request copy of cached response bodies. Zero-copy serving is **opt-in on all three platforms**.

**`CycloneZeroCopy`** reads cached hits directly from the memory-mapped cache file without copying the payload. It is off by default on every platform and is the switch that opts a server in.

**`CycloneZeroCopyServe`** then carries those memory-mapped bytes into the server's output buffer by reference (aliased) instead of copying them, with a safe copy-out before a cache eviction could overwrite the bytes. It only engages once `CycloneZeroCopy` maps cache values. On nginx it applies as soon as `CycloneZeroCopy` is on; on Apache and IIS the aliased serve activates only when the option is set explicitly.

To enable zero-copy serving:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed CycloneZeroCopy on;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedCycloneZeroCopy on
ModPagespeedCycloneZeroCopyServe on
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed CycloneZeroCopy on
pagespeed CycloneZeroCopyServe on
```

</div>

Not every response is eligible for the aliased serve. A response is served by reference only when it is delivered verbatim — on Apache that means a plain-HTTP/1.x main-request `200` of at least 16&nbsp;KB with no `Range` request and no transforming output filter (`deflate`, TLS, HTTP/2). Anything else — for example a response that must be re-compressed for the client — automatically falls back to the regular copying path, and bytes an output filter holds for a slow client are copied out at that point.

Three [statistics](/docs/admin-console/) make the behavior observable: `zerocopy_serve_aliased` (responses served by reference), `zerocopy_serve_copied_out` (aliased bytes safely copied out before reuse), and `zerocopy_serve_ineligible` (requests that fell back to copied serving). The first fallback also logs a one-time message explaining why; on Apache that message needs `LogLevel info`, while the statistic is always on.

For the design background, see [how the optimizer worker setup serves from the same memory-mapped cache](/blog/memory-mapped-cache-zero-copy-serving/) and the [Cyclone vs. file-cache benchmark](/blog/cyclone-cache-vs-file-cache-benchmark/).

### Shared memory metadata cache

The shared memory metadata cache allows all processes on a server to share small metadata (response headers, cache invalidation records) through a shared memory segment. This avoids each process maintaining its own copy and reduces disk lookups.

| Directive                    | Default |
| ---------------------------- | ------: |
| `DefaultSharedMemoryCacheKB` |   51200 (5120 on IIS) |

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

Put this line in the `http` block, for example in `/etc/nginx/conf.d/pagespeed.conf`. nginx rejects it in a `server` block. Every `server` block then needs a `pagespeed FileCachePath`, or nginx does not start: [step 5 of the nginx install](/docs/installation-module/#native-nginx-module) sets one for all of them.

```nginx
pagespeed DefaultSharedMemoryCacheKB 100000;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDefaultSharedMemoryCacheKB 100000
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed DefaultSharedMemoryCacheKB 100000
```

</div>

Every entry stored in the shared memory cache is also written to the Cyclone Cache on disk. Shared memory serves hot reads; Cyclone holds the durable copy. After a restart, mod_pagespeed reads the metadata back from disk, so the server comes back warm instead of re-optimizing everything. Entries remain subject to normal cache capacity and eviction. `ShmMetadataCacheCheckpointIntervalSec` is a no-op, superseded by the write-through.

Page properties — beacon-collected data such as critical image and selector information — get the same treatment: they are written through to Cyclone as they are stored, so they survive restarts and do not have to be re-learned from live traffic.

This metadata and page-property data is held in a dedicated area of the cache, kept apart from optimized images and other large responses. Large files churning through the cache can no longer push this smaller, higher-value data out, so the information that lets a server come back warm after a restart stays available even under heavy image traffic. The share of the cache reserved for it is set by `FileCacheSmallTierPercent` (default 10; set it to `0` to turn the reservation off; values are capped at 50, so at most half the cache can be reserved). The reservation engages once the cache is large enough to set aside a dedicated region — roughly 256 MB or more; below that, all entries share the cache as before.

Two virtual hosts that share the same `FileCachePath` also share the same shared memory cache segment.

### External cache backends: memcached and Redis

The native module additionally supports memcached and Redis as external
cache backends — useful when multiple servers need to share cached
resources. memcached support is built into the Linux packages for Apache and
nginx only: the IIS module is built without it, so on IIS `MemcachedServers`
has no effect. Use Redis on IIS. **You cannot use both memcached and Redis for the same virtual
host.** Pick one.

#### Memcached

Point mod_pagespeed at one or more memcached servers:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MemcachedServers "cache1.example.com:11211,cache2.example.com:11211";
pagespeed MemcachedTimeoutUs 500000;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMemcachedServers "cache1.example.com:11211,cache2.example.com:11211"
ModPagespeedMemcachedTimeoutUs 500000
```

</div>

| Directive            | Default |
| -------------------- | ------: |
| `MemcachedServers`   |  (none) |
| `MemcachedTimeoutUs` |  500000 |

Health checking: if a memcached server fails four times within 30 seconds, mod_pagespeed stops performing optimization for 30 seconds rather than blocking requests on a slow cache.

#### Redis

Point mod_pagespeed at a Redis server:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RedisServer "cache.example.com:6379";
pagespeed RedisTimeoutUs 50000;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRedisServer "cache.example.com:6379"
ModPagespeedRedisTimeoutUs 50000
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RedisServer "cache.example.com:6379"
pagespeed RedisTimeoutUs 50000
```

</div>

| Directive            |        Default |
| -------------------- | -------------: |
| `RedisServer`        |         (none) |
| `RedisTimeoutUs`     |          50000 |
| `RedisDatabaseIndex` |              0 |
| `RedisTTLSec`        | -1 (no expiry) |

`RedisDatabaseIndex` selects a specific Redis database. This directive is incompatible with Redis clustering, which does not support database selection.

`RedisTTLSec` sets a TTL on all cache entries. The default of -1 means entries do not expire in Redis (mod_pagespeed manages its own expiration logic). Set a positive value if you need Redis to reclaim memory independently.

### Cache flushing and purging

What a purge clears, and what it leaves until it expires, is described under [Flush and purge](/docs/cache-configuration/#flush-and-purge).

#### Flush the entire cache

Touch a `cache.flush` file in the `FileCachePath` directory to make mod_pagespeed treat what it cached before the touch as expired. The filename is set by `CacheFlushFilename` (default `cache.flush`; a name that does not start with `/` is relative to `FileCachePath`). Use the cache directory your configuration names. The Apache package's `pagespeed.conf` sets `/var/cache/mod_pagespeed/`; the nginx package's sample configuration uses `/var/cache/ngx_pagespeed`:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```bash
sudo touch /var/cache/ngx_pagespeed/cache.flush
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```bash
sudo touch /var/cache/mod_pagespeed/cache.flush
```

</div>

mod_pagespeed checks the file's modification time every `CacheFlushPollIntervalSec` seconds (default 5), or every 5 seconds with `EnableCachePurge on`. All entries cached before that time are treated as expired.

In 2.13.0 and earlier this works only while `EnableCachePurge` is off (the default; the `pagespeed.config` that the IIS installer writes turns it on). There, with `EnableCachePurge on`, purge the entire cache through the [global admin page](#purge-via-admin-page) (`purge=*`) instead.

From 2.14.0, touching `cache.flush` in the `FileCachePath` directory also works with `EnableCachePurge on`, so on a default IIS install too. The file is then checked every 5 seconds, whatever `CacheFlushPollIntervalSec` says. A URL purged afterwards does not undo the flush. If the file's time is in the future, the flush happens when that time comes. Leave the file in place after touching it: if you delete it, entries from before the flush can be used again after a restart.

With `EnableCachePurge on` the file is always called `cache.flush`, because `CacheFlushFilename` then names the purge record. If your configuration has `CacheFlushFilename cache.flush` as well, touching the file still does nothing, and a warning in the log says so: remove that line and reload the configuration. From then on the old `cache.flush`, until then the purge record, is the flush file. The time it was last written counts as a flush at that reload or the next start, so the cache may be emptied once more.

With `EnableCachePurge on`, an old `cache.flush` that is still in the cache directory counts from 2.14.0 on. The cache starts empty after that upgrade, so the file has nothing to flush, unless its modification time is in the future. Then the cache is emptied again when that time comes, and until then the log has a warning. Remove such a file before you upgrade.

#### Purge via admin page

Purging through the admin interface is a `POST` that carries the `X-Requested-With: XMLHttpRequest` header; a command-line client such as `curl` works, as in the examples below. A plain `GET` answers `405`, and a `POST` without the header answers `403`. It also needs `EnableCachePurge` on (see [below](#purge-via-http-purge-method)): with it off, the page answers a normal response whose JSON body says `"success":false`, so a script should check that field rather than the status code alone. Send it from a client that your [access rules for the admin pages](/docs/admin-console/#setup) allow.

The per-vhost admin page (`/pagespeed_admin`) purges only URLs on the host name it was opened under, and refuses a URL on another host with `403`. Purging the entire cache is accepted from the global admin page (`/pagespeed_global_admin`) only. A purge target that ends in `*` purges the entire cache (it does not purge only the URLs that start with it), so the per-vhost page refuses it too.

```bash
# Purge a specific URL (per-vhost admin page)
curl -X POST -H 'X-Requested-With: XMLHttpRequest' \
  'http://example.com/pagespeed_admin/cache?purge=http://example.com/style.css'

# Purge the entire cache (global admin page only)
curl -X POST -H 'X-Requested-With: XMLHttpRequest' \
  'http://example.com/pagespeed_global_admin/cache?purge=*'
```

Releases up to and including 1.16.0 accepted a plain `GET` for these URLs. Scripts that purge by URL can also use the [HTTP PURGE method](#purge-via-http-purge-method) below, which is unchanged and needs no header.

#### Purge via HTTP PURGE method

When `EnableCachePurge` is on and `PurgeMethod` names the method (for example `PURGE`), mod_pagespeed purges the requested URL on a request with that method. `PurgeMethod` is empty by default, which leaves method purging off even with `EnableCachePurge on`. The purge method is not covered by the admin access settings (`StrictAdminAccess`, `AdminDomains` and the other `*Domains` options) on Apache and nginx: a request with that method is answered whatever those settings say, so web-server rules must restrict it, as in the examples below. A URL ending in `*` purges the entire cache, for every virtual host that uses the same `FileCachePath`. On IIS a request with the purge method follows the admin access rules (`InfoUrlsLocalOnly`, `AdminDomains`): by default only requests from the server itself are accepted, and a refused purge is answered `403`.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed EnableCachePurge on;
pagespeed PurgeMethod PURGE;
```

Restrict the purge method in the web server, in every `location` that can answer the request. This allows `PURGE` from this machine only. `limit_except` applies to every method not listed, so add any other method your site accepts:

```nginx
location / {
    limit_except GET HEAD POST {
        allow 127.0.0.1;
        allow ::1;
        deny all;
    }
}
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedEnableCachePurge on
ModPagespeedPurgeMethod PURGE
```

Restrict the purge method in the web server. This refuses the purge method from every address except the loopback addresses (127.0.0.1 and ::1) and leaves the access rules for all other methods as they are. Use the same method name as `PurgeMethod`:

```apache
<If "%{REQUEST_METHOD} == 'PURGE' && ! -R '127.0.0.1' && ! -R '::1'">
    Require all denied
</If>
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed EnableCachePurge on
pagespeed PurgeMethod PURGE
```

</div>

Then purge by URL:

```bash
curl -X PURGE http://example.com/style.css
```

#### Refuse purges over the network {#block-purges}

`EnableCachePurge` and `PurgeMethod` decide whether purging over the network exists. `BlockPurges` then says which of those purges are refused. It takes `none`, `all`, or a comma-separated list of these words:

| Word      | What it refuses                                                                                                                                                      |
| --------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `method`  | Every purge with the purge method                                                                                                                                    |
| `console` | Every purge and every deletion of a cache entry on the admin pages                                                                                                   |
| `whole`   | Emptying the whole cache, in any of these ways, including a purge target that ends in `*`                                                                            |
| `api`     | Nothing in the module. For the optimizer's own API, start the worker with [`--block-purges`](/docs/worker-configuration/#--block-purges), which takes the same words |

By default `BlockPurges` is not set and nothing is refused, except on a console with `PublicAdminAccess on` (see below). To refuse every purge over the network:

```nginx
# nginx
pagespeed BlockPurges all;
```

```apache
# Apache
ModPagespeedBlockPurges all
```

```text
# IIS, in pagespeed.config
pagespeed BlockPurges all
```

A refused purge is answered with `403`. With `EnableCachePurge` off there is nothing to refuse, and the setting has no effect.

**The nearest level wins, in both directions.** You can set `BlockPurges` for the server, for a site and for a directory (`.htaccess`, `<Directory>`, an nginx `location`, a match block on IIS). A directory only decides about the purge method for single URLs below it. With the purge method, emptying a cache that is shared with other sites also needs the consent of the server-wide value and, on nginx and Apache, of those sites.

**The global admin page follows the server-wide value.** For the entire cache only that value counts. For one URL, the site the URL belongs to must allow it too. `BlockPurges` of a default server, or of a site whose name is a regular expression, does not stop the global admin page for hosts that no other name matches. To keep the global admin page from emptying the cache, set `BlockPurges` at server level.

**When the record of purged URLs is full.** mod_pagespeed keeps the URLs you purge in a record that holds a few hundred of them and does not empty by itself. In a full record, a new URL can push out the oldest one, and then everything stored before that older purge counts as purged too, for every site that shares the cache. A purge of one URL does this only where the same sender may also purge the whole cache, and never from the admin page of a single site. In all other cases the purge fails, and the URL's rewritten copy stays. With the optimizer, its stored page and optimized files can still be cleared. The purge method then answers `503` with a JSON body that says `"success":false` and gives the reason. The console shows the reason; a script that purges through the admin page gets a `200` with the same kind of body, so check the `success` field.

To make room, touch [`cache.flush`](#flush-the-entire-cache), or purge the whole cache where that is allowed. Both empty the cache.

**`console` and `all` also refuse you, on the server itself.** An administrator who opens the console on the server gets the same `403` as everyone else. To empty the cache then, touch [`cache.flush`](#flush-the-entire-cache): `BlockPurges` never applies to that file.

**`BlockPurges` together with `CacheFlushFilename cache.flush`.** With `EnableCachePurge on`, that line makes `cache.flush` the purge record, so touching the file does nothing. The server starts all the same and `BlockPurges` stays in force. Until you remove the line, only a purge that `BlockPurges` allows can empty the cache. With `all`, with `whole`, or with both `method` and `console` on the list, every purge of the whole cache is refused, so nothing else empties it. The log has a warning that starts with "Touching" and names the file; Apache writes it at a start or reload, not at `configtest`. To empty the cache, remove the `CacheFlushFilename` line, reload the configuration (on IIS, recycle the application pool), and then touch `cache.flush`.

**On a console with `PublicAdminAccess on`,** the value of `BlockPurges` decides who can purge a URL or delete an entry there:

| `BlockPurges`                   | From the server itself | From elsewhere |
| ------------------------------- | ---------------------- | -------------- |
| not set                         | accepted               | refused        |
| `none`                          | accepted               | accepted       |
| a list without `console`        | accepted               | refused        |
| a list with `console`, or `all` | refused                | refused        |

"From the server itself" means over the loopback address (`127.0.0.1` or `::1`; on IIS also the server's own address) and without a forwarding header. A request to the site's public address does not count, even when you send it on the server. The console shows no purge buttons while `PublicAdminAccess` is on, so send the purge with a command such as `curl`.

With `whole` on the list, emptying the entire cache is refused from everywhere. The global admin page reads the server-wide value, so set `none` at server level to open it.

If a proxy on the same server passes visitors' requests on without a forwarding header such as `X-Forwarded-For`, those requests look as if they come from the server itself. Set `BlockPurges console` in that case.

#### Ignore reloads and other client requests {#ignore-client-directives}

A browser can ask for a fresh copy with its `Cache-Control` or `Pragma` request header, for example when a visitor presses reload. `IgnoreClientDirectives` says which of those requests have no effect. It takes `none`, `all`, or a comma-separated list of these words:

| Word           | When it is on the list                                               | When it is not                            |
| -------------- | -------------------------------------------------------------------- | ----------------------------------------- |
| `reload-html`  | A reload gets the page stored in the [HTML cache](/docs/html-cache/) | A reload gets a fresh page from your site |
| `reload-files` | A reload gets the stored stylesheet, script or image                 | A reload gets the file from your site     |
| `no-transform` | A request with `no-transform` gets the optimized response            | It gets the response as your site made it |

The default is `reload-files`. A list replaces the default, so name `reload-files` too if you want to keep it:

```nginx
# nginx
pagespeed IgnoreClientDirectives reload-html,reload-files;
```

```apache
# Apache
ModPagespeedIgnoreClientDirectives reload-html,reload-files
```

```text
# IIS, in pagespeed.config
pagespeed IgnoreClientDirectives reload-html,reload-files
```

`reload-files` is about files that the optimizer serves under their own URL. Rewritten `.pagespeed.` URLs are not affected.

You can set `IgnoreClientDirectives` for the server, a site, a directory, an nginx `location` or a match block.

**What visitors notice.** With `reload-html`, pressing reload shows the stored page again until it expires or is purged. Visitors cannot make your site build a page again by reloading, but an editor who changes a page and reloads can still see the old one: purge the page after a change. If you also set `BlockPurges all`, a stored page stays until it expires or you touch [`cache.flush`](#flush-the-entire-cache).

Cookies and `Authorization` are not affected: a signed-in visitor is treated as before. The response to a request with `Cache-Control: no-store` is never stored, whatever the setting says, but such a request can be answered from what is already stored.

`DaemonServeHonorRequestFreshness` is the older name for one part of this setting: `on` takes `reload-files` off the list and `off` puts it on. If both are set at the same level, `IgnoreClientDirectives` is used. Existing configurations keep working.

#### Multi-server deployments

Cache purge and flush operations apply only to the server that receives the request. In a multi-server deployment, run the purge on every server independently. mod_pagespeed does not propagate purge requests across servers.

Give all servers behind one address the same mod_pagespeed configuration. A `.pagespeed.` URL written by one server is often requested from another, which builds the file with its own settings. If the settings have to differ, set [`AddOptionsToUrls on`](/docs/configuration/#addoptionstourls) on all of them. The URL then carries the filters and options that shape that file, such as the image quality. It carries only options that are set in the configuration, so write an option that differs on every server, also where it has the default value.

### Cache sizing

The cache holds the resources mod_pagespeed fetched as well as the optimized variants it built from them, so it needs space for both. How much depends on the site and the filters, so size it from measurements: start from the default and watch the Storage view of the admin console's [Cache page](/docs/admin-console/#cache-page). When **Current size bytes** in its raw counters stays at the configured size while **Evictions** keep climbing, raise `FileCacheSizeKb`.

The default cache size is 1 GB. Cache files are sparse on Linux and macOS, so there the default raises the ceiling rather than reserving the space up front: disk use grows only as content is cached, and Cyclone evicts at the target. On Windows (IIS) the cache file is not created sparse, so plan for its full configured size on disk. Where disk is tight, set a lower `FileCacheSizeKb`.

This is the native module's own cache file; the reverse-proxy worker's Cyclone
volume is sized separately — see [Sizing the Cache](/docs/worker-configuration/#sizing-the-cache)
in the configuration reference.

<a id="in-place-resource-optimization-ipro"></a>

### In-place resource optimization (IPRO) considerations

IPRO optimizes resources served from your origin without changing their URLs. This is useful for resources referenced by third-party code or cached at CDN edge nodes where you cannot change the URL.

IPRO is on by default.

| Directive                     | Default |
| ----------------------------- | ------: |
| `InPlaceResourceOptimization` |      on |
| `InPlaceSMaxAgeSec`           |      10 |

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed InPlaceResourceOptimization on;
pagespeed InPlaceSMaxAgeSec 10;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedInPlaceResourceOptimization on
ModPagespeedInPlaceSMaxAgeSec 10
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed InPlaceResourceOptimization on
pagespeed InPlaceSMaxAgeSec 10
```

</div>

`InPlaceSMaxAgeSec` (default 10) is the `s-maxage` the module adds to a resource it serves before the in-place optimization is ready, so shared caches fetch it again soon and pick up the optimized version. Keep it low (the default of 10 seconds is appropriate for most sites).

Considerations when using IPRO:

- Resources keep their original URLs, so they do not benefit from content-hash-based cache extension. Browser caches and CDNs follow the original `Cache-Control` headers.
- IPRO cannot combine resources (CSS combining, JS combining) because each resource retains its own URL.
- In-place optimization does not record resources (stylesheets, scripts, images) whose responses carry `Vary: Referer` or any Vary beyond Accept-Encoding. An origin that answers differently by Referer must send `Vary: Referer`, so that such resources are not recorded.
- A response that sets a cookie (`Set-Cookie`) is served as the origin sent it, not optimized in place. When the module proxies resources, for example through `MapProxyDomain`, such a response is fetched from the origin for every request.
- On nginx and Apache, a stylesheet, script or image that states no cache lifetime and is requested with a cookie is not optimized in place. Give such resources a `max-age` or `Expires` to have them optimized for all visitors.
- The `s-maxage` from `InPlaceSMaxAgeSec` is added only to a successful response that a shared cache may keep for other visitors under the origin's own caching headers. A resource optimized with options from the request's headers or cookies is served with `private`, for no longer than the implicit cache lifetime.
- On Apache, a request answered with a local error page (`ErrorDocument`), a request that a rewrite or an internal redirect sends to another file or server, and a response to an HTTP/0.9 request are not optimized in place.
- On Apache, stylesheets and scripts that Apache gets from another server, for example with `ProxyPass`, and compresses itself, for example with `mod_deflate`, are not optimized when a browser requests them by their own address. Pages do get the optimized versions.
- In-place optimization applies only when the request's `Host` header names the host the server builds the URL from. A request whose `Host` spells the host differently (upper-case letters, a trailing dot) is served as if in-place optimization were off; on IIS this includes a request without a `Host` header, and on Apache with `UseCanonicalName On` every name other than the `ServerName`, such as a `ServerAlias`.
- A request with PageSpeed query parameters is answered from the in-place entry of the URL without them, but does not create that entry: the resource is optimized once its plain URL has been requested.
- An in-place optimized resource expires with the file it was made from. After the origin replaces a stylesheet or script, the new file is optimized in its place once the old one has expired.

### Fetch and performance

These directives control how mod_pagespeed fetches resources from your origin and how long it spends optimizing them per request.

| Directive                   |        Default | Description                                                                                                                                                                                                                       |
| --------------------------- | -------------: | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `FetcherTimeOutMs`          |           5000 | Maximum time to wait for a resource fetch from origin                                                                                                                                                                             |
| `RewriteDeadlinePerFlushMs` |             10 | Time budget per flush window for rewriting. If rewrites take longer, the original resource is served and the optimized variant is cached for subsequent requests                                                                  |
| `NegativeDeadlineFetchWaitMs` |           1000 | How long a request for a rewritten resource waits for its optimization when `RewriteDeadlinePerFlushMs` or `InPlaceRewriteDeadlineMs` is negative, before the original is served. Never more than `FetcherTimeOutMs`. Server or virtual host configuration only |
| `ImplicitCacheTtlMs`        | 300000 (5 min) | Cache TTL applied to resources that do not have explicit `Cache-Control` headers                                                                                                                                                  |
| `FetchWithGzip`             |            off | Fetch resources from origin using gzip `Accept-Encoding`. Turn this on if your origin supports gzip and the network between mod_pagespeed and the origin is a bottleneck                                                          |
| `HttpCacheCompressionLevel` |              9 | Compression level (-1 to 9; 0 = off) for storing resources in the cache. Level 9 maximizes disk space savings at the cost of slightly more CPU during cache writes; out-of-range values fail configuration load |

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

Put these lines in the `http` block, for example in `/etc/nginx/conf.d/pagespeed.conf`. nginx rejects `FetchWithGzip` in a `server` block; the other lines work there too. Every `server` block then needs a `pagespeed FileCachePath`, or nginx does not start: [step 5 of the nginx install](/docs/installation-module/#native-nginx-module) sets one for all of them.

```nginx
pagespeed FetcherTimeOutMs 10000;
pagespeed RewriteDeadlinePerFlushMs 20;
pagespeed ImplicitCacheTtlMs 600000;
pagespeed FetchWithGzip on;
pagespeed HttpCacheCompressionLevel 6;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedFetcherTimeOutMs 10000
ModPagespeedRewriteDeadlinePerFlushMs 20
ModPagespeedImplicitCacheTtlMs 600000
ModPagespeedFetchWithGzip on
ModPagespeedHttpCacheCompressionLevel 6
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed FetcherTimeOutMs 10000
pagespeed RewriteDeadlinePerFlushMs 20
pagespeed ImplicitCacheTtlMs 600000
pagespeed FetchWithGzip on
pagespeed HttpCacheCompressionLevel 6
```

The IIS module uses WinHTTP for resource fetching. WinHTTP handles SSL certificate verification using the Windows certificate store — no `SslCertDirectory` or `SslCertFile` directives are needed.

</div>

### Additional cache directives

A few more cache-related directives are covered by their one-line summary in
the [configuration reference](/docs/configuration/): `CacheFragment` (default:
empty) sets the cache partition key. When it is empty, the module derives a
separate one for each site on nginx, Apache and IIS. On Envoy it is derived
from the domain name. Set the same value on sites that should share a
cache, and only on sites you run together. `PurgeMethod` (default: none) sets the
HTTP method used for cache purge; `RateLimitBackgroundFetches` (default: on)
rate-limits background fetches; `RedisReconnectionDelayMs` (default: 1000)
sets the Redis reconnection delay. `InPlaceRewriteDeadlineMs` (default: 10)
sets the IPRO rewrite deadline per flush, alongside `InPlaceSMaxAgeSec`
above.

A negative `RewriteDeadlinePerFlushMs` or `InPlaceRewriteDeadlineMs` means
"wait for the optimization". For a page that is rewritten, it waits without
limit. For a request for a rewritten resource (a `.pagespeed.` URL or an
in-place resource) the wait is bounded by `NegativeDeadlineFetchWaitMs`
(default: 1000, never more than `FetcherTimeOutMs`). When it runs out, the
original resource is served with `Cache-Control: private` and a lifetime of at
most 5 minutes, and the optimization finishes in the background. Each
stylesheet inside a combined stylesheet request is handled the same way. A
combined script request is handled the same way too: after the same wait it is
answered with the combination of the original scripts, with
`Cache-Control: private` for at most 5 minutes and not stored, and the next
request is served the optimized file. `NegativeDeadlineFetchWaitMs` can be set in the
server or virtual host configuration only, not in `.htaccess`, per request, in
an `ExperimentSpec` or in remote configuration.

See the [configuration reference](/docs/configuration/) for the full list of native
module directives and their defaults.
