---
title: 'Configure the cache: file, memcached and Redis'
seoTitle: 'Configure the PageSpeed cache: file, memcached and Redis'
description: 'Set up the mod_pagespeed cache on Apache, nginx and IIS: cache path and size, shared memory, memcached, Redis, flushing, purging and sizing.'
order: 23.5
group: 'Configure'
lastUpdated: 2026-12-26
---

This guide is for the administrator who sets up the cache of the in-process
module on Apache, nginx or IIS: where the cache lives and how big it is, the
shared-memory metadata cache, memcached and Redis, how to flush or purge it, and
how to tell whether it is big enough. Every directive named here links to its
entry in the [configuration reference](/docs/configuration/#area-caching), which
lists the syntax, default and context of each one.

The optimizer worker (the Docker image, the Helm chart, or the worker beside a
thin nginx) keeps its own cache volume with its own size flags: see
[Sizing the cache](/docs/worker-configuration/#sizing-the-cache) on the worker
page. For the `Cache-Control` headers the module sends to browsers and CDNs, see
[Cache modes](/docs/cache-modes/).

## What the module keeps, and where

The module caches the resources it fetches, the optimized versions it builds,
and metadata: the results of earlier optimizations, so a page can be rewritten
without optimizing its resources again. It stores them in up to four places:

| Layer                                                     | Directives                                                                                                                            | On by default |
| --------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------- | ------------- |
| Cache file on disk (Cyclone Cache), memory-mapped         | [`FileCachePath`](/docs/configuration/#filecachepath), [`FileCacheSizeKb`](/docs/configuration/#filecachesizekb)                       | Yes, 1 GB     |
| Shared-memory metadata cache                              | [`DefaultSharedMemoryCacheKB`](/docs/configuration/#defaultsharedmemorycachekb)                                                       | Yes, 50 MB (5 MB on IIS) |
| Per-process RAM tier in front of the cache file           | [`CycloneRamCacheKb`](/docs/configuration/#cycloneramcachekb)                                                                         | No            |
| External cache shared between servers: memcached or Redis | [`MemcachedServers`](/docs/configuration/#memcachedservers), [`RedisServer`](/docs/configuration/#redisserver)                         | No            |

The cache file is always there, also when an external cache is configured:
the flush and purge files live next to it, and with memcached it holds the
entries that are too large for memcached.

The admin console calls the module's cache the rewrite cache: its rewrite
results are the metadata cache, kept in shared memory and in the cache file
under `FileCachePath`. With memcached or Redis, part of it is kept in that
external cache. The optimizer worker's cache is a separate cache, which the
console calls the optimizer's cache.

## Cache path and size

Set the directory and the size of the cache file in the server configuration.
On a server with several customers, give each of them an own `FileCachePath`:
sites that share a directory also share the cache space and the
[list of files with an `integrity` hash](/docs/troubleshooting/#integrity).

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
http {
    pagespeed FileCachePath /var/cache/ngx_pagespeed;
    pagespeed FileCacheSizeKb 2097152;   # 2 GB
}
```

`FileCachePath` is required wherever the module is on: without it `nginx -t`
fails with an error that `FileCachePath` must be set. The path must start with `/`. When the
directory does not exist, nginx creates it while reading the configuration and,
when it starts as root, gives it to the worker user. `/var/cache/ngx_pagespeed`
is the path the package's sample configuration uses.

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedFileCachePath /var/cache/mod_pagespeed/
ModPagespeedFileCacheSizeKb 2097152
```

The path must start with `/`. Apache creates the directory when it is missing and
gives it to the Apache user. The packaged `pagespeed.conf` already sets
`/var/cache/mod_pagespeed/`.

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed FileCachePath "C:\ProgramData\We-Amp\PageSpeed\cache"
pagespeed FileCacheSizeKb 2097152
```

This is the path the installed `pagespeed.config` sets, and the installer
creates that directory. A site that does not set its own `FileCachePath` gets a
directory of its own below it, `<FileCachePath>/<site id>`, so sites do not share
a cache file on IIS. A missing directory strictly below
`C:\ProgramData\We-Amp\PageSpeed\cache\` is created for you
([`AutoCreateCachePath`](/docs/configuration/#autocreatecachepath), on by
default); a directory anywhere else must exist and be writable by the app pool
identity. With no `FileCachePath` at all the module does not start, and logs
`FileCachePath is empty in pagespeed.config`.

</div>

What you will find in the directory:

- `cyclone.dat` is the cache file. [`FileCacheSizeKb`](/docs/configuration/#filecachesizekb)
  (default `1048576`, 1 GB) is its target size: the cache evicts entries to stay
  within it, so there is no cleaning job to schedule. The cache file is written
  as a ring: when it is full, the oldest entries are overwritten first.
- `cyclone.dat.small` holds the metadata and page properties (with the
  shared-memory metadata cache on and no external cache, the default), apart
  from the optimized images and other large responses, so large files churning
  through the cache cannot evict them. It takes
  [`FileCacheSmallTierPercent`](/docs/configuration/#filecachesmalltierpercent)
  percent of `FileCacheSizeKb` (default `10`, at most `50`, `0` turns it off), so
  it is part of the total, not added to it. Below roughly 256 MB of total cache it
  is not used, and everything shares `cyclone.dat`.
- `cache.flush` or `cache.purge`, when you flush or purge (see
  [below](#flush-and-purge)).

Entries in the cache file survive a restart of the web server.

On Apache and nginx, virtual hosts that name the same `FileCachePath` share one
cache file. Give them the same cache settings (`FileCacheSizeKb`,
`EnableCachePurge`, `CacheFlushFilename`). To keep the entries of servers with
different host names apart in a shared cache, or to let them share entries on
purpose, see [`CacheFragment`](/docs/configuration/#cachefragment). On IIS each
site has its own cache directory unless it sets its own `FileCachePath` (see the
IIS tab above).

**If the cache file cannot be opened**, for example because the directory is not
writable, the log says `CycloneCache failed to start at <path>. Falling back to
LRU-only cache.` The module then keeps a cache in the memory of each process
only, of [`LRUCacheKbPerProcess`](/docs/configuration/#lrucachekbperprocess) KB
(50 MB when that is `0`, the default on Apache and nginx; IIS defaults to
`10240`, 10 MB), which is lost on restart and not shared
between processes. Fix the permissions and restart.

**The old cleaning directives are gone.** `FileCacheCleanIntervalMs` and
`FileCacheInodeLimit` belonged to the file-per-entry cache of the original
mod_pagespeed. All three servers still accept the names, log a warning that they
have no effect, and ignore them; remove them from your configuration.

## Shared-memory metadata cache

On Apache and nginx the module keeps the metadata in a shared-memory segment
that every process of the server reads, in front of the cache file. Its size is
[`DefaultSharedMemoryCacheKB`](/docs/configuration/#defaultsharedmemorycachekb)
(default `51200`, 50 MB); `0` turns it off.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
http {
    pagespeed DefaultSharedMemoryCacheKB 102400;
}
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDefaultSharedMemoryCacheKB 102400
```

Set it in the server configuration.

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed DefaultSharedMemoryCacheKB 102400
```

On IIS the same cache lives inside the worker process: its threads share it, but
two worker processes of one app pool each have their own. Its default size on
IIS is `5120` (5 MB).

</div>

Without an external cache, every metadata entry and page property is also
written to the cache file, so after a restart the module reads them back instead
of optimizing everything again. An entry too large for the segment skips it and
is kept in the cache file only. With memcached or Redis configured, the segment
sits in front of the external cache instead (see [below](#memcached)).

A size that is too small to be useful (a few megabytes) is refused: the log says
`Shared memory cache unusably small` and the module runs without the segment.

To give one group of virtual hosts its own segment, create a named one on
Apache or nginx with
[`CreateSharedMemoryMetadataCache`](/docs/configuration/#createsharedmemorymetadatacache)
in the server configuration (Apache) or the `http` block (nginx). The name is
the `FileCachePath` of those virtual hosts, spelled exactly the same, trailing
slash included; the size is in KB:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
http {
    pagespeed CreateSharedMemoryMetadataCache /var/cache/ngx_pagespeed 102400;
}
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedCreateSharedMemoryMetadataCache /var/cache/mod_pagespeed/ 102400
```

</div>

IIS accepts the directive, logs that it is not supported there, and ignores it.
[`ShmMetadataCacheCheckpointIntervalSec`](/docs/configuration/#shmmetadatacachecheckpointintervalsec)
is still accepted but no longer read: writing through to the cache file replaced
the checkpoint.

## Per-process memory: the RAM tier and the LRU directives

There is no separate in-memory LRU cache per process. Reads come from the
memory-mapped cache file, and the operating system keeps the parts in use in RAM.
How that shows up in `top` and in container memory limits is explained in
[Memory usage and monitoring](/docs/cache-modes/#memory-usage-and-monitoring).

[`CycloneRamCacheKb`](/docs/configuration/#cycloneramcachekb) adds a RAM tier in
each process, in front of the cache file: `0` (the default) leaves it off, a
positive value is its size in KB per process, and `-1` takes the size from
`LRUCacheKbPerProcess`. Because the operating system already keeps hot entries
in memory, a RAM tier mostly holds a second copy of them, once per process. With
it on, the start-up log line reads `CycloneCache enabled with <n> byte RAM cache`.

[`LRUCacheKbPerProcess`](/docs/configuration/#lrucachekbperprocess) (default
`0`, `10240` on IIS) is used in two cases only: as the RAM tier size when `CycloneRamCacheKb` is
`-1`, and as the size of the in-memory fallback when the cache file cannot be
opened. [`LRUCacheByteLimit`](/docs/configuration/#lrucachebytelimit) has no
effect.

## Memcached

memcached lets several servers share one cache. Support for it is built into the
Linux packages for Apache and nginx only. The IIS module is built without it, so
on IIS `MemcachedServers` has no effect: use [Redis](#redis) there.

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

| Directive                                                           | Default  | Notes                                                                                                                |
| ------------------------------------------------------------------- | -------- | -------------------------------------------------------------------------------------------------------------------- |
| [`MemcachedServers`](/docs/configuration/#memcachedservers)         | (empty)  | Comma-separated list of `host[:port]` (the port defaults to `11211`) or Unix sockets, `unix:/path/to/memcached.sock`. A socket path cannot contain a comma.                                                    |
| [`MemcachedTimeoutUs`](/docs/configuration/#memcachedtimeoutus)     | `500000` | Time limit for each memcached operation, in microseconds.                                                            |
| [`MemcachedThreads`](/docs/configuration/#memcachedthreads)         | `1`      | `0` runs memcached operations without a background thread; a value above `1` is reduced to `1` with a warning. |

How the module uses it:

- The resources and optimized versions go to memcached. An entry larger than
  1,000,000 bytes goes to the local cache file instead, so `FileCachePath` and
  `FileCacheSizeKb` still matter.
- The metadata goes to memcached too, with the shared-memory segment in front of
  it on each server.
- When memcached fails four times within 30 seconds, the module treats it as
  unhealthy: lookups miss and resources are not rewritten, so pages are served
  with their original resources. After 30 seconds it tries again and logs
  `MemcachedCache::IsHealthy: Attempting to recover`.
- Configure memcached or Redis for a virtual host, not both. With both set the
  module uses Redis, ignores memcached and logs `Redis and Memcached are enabled
  simultaneously, will use Redis and ignore Memcached`.

## Redis

Redis is available on Apache, nginx and IIS.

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

| Directive                                                                  | Default | Notes                                                                                                                                                   |
| -------------------------------------------------------------------------- | ------- | ------------------------------------------------------------------------------------------------------------------------------------------------------- |
| [`RedisServer`](/docs/configuration/#redisserver)                          | (empty) | One server, as `host[:port]` (the port defaults to `6379`) or as a Unix socket, `unix:/path/to/redis.sock`, without a port. Unix sockets are not available on Windows.                              |
| [`RedisTimeoutUs`](/docs/configuration/#redistimeoutus)                    | `50000` | Time limit for connecting and for each operation, in microseconds.                                                                                      |
| [`RedisReconnectionDelayMs`](/docs/configuration/#redisreconnectiondelayms) | `1000`  | Wait after a failed reconnection before the next attempt.                                                                                               |
| [`RedisDatabaseIndex`](/docs/configuration/#redisdatabaseindex)            | `0`     | When set, the module selects this database after connecting. Not for Redis Cluster, which uses database 0.                                              |
| [`RedisTTLSec`](/docs/configuration/#redisttlsec)                          | `-1`    | `-1` stores keys without an expiry. A positive value stores every key with that expiry, so Redis can reclaim memory on its own.                        |
| [`RedisUser`](/docs/configuration/#redisuser)                              | (empty) | Redis ACL user, used together with `RedisPassword`.                                                                                                     |
| [`RedisPassword`](/docs/configuration/#redispassword)                      | (empty) | Sent with `AUTH` after every connect: alone, or with `RedisUser` when that is set. It is shown redacted where the module prints its configuration.       |

How the module uses it:

- Everything the module caches goes to Redis: resources, optimized versions and
  metadata, with the shared-memory segment in front of the metadata on each
  server. Unlike memcached there is no size cut-off to the local file, so Redis
  holds large images too, up to
  [`MaxCacheableContentLength`](/docs/configuration/#maxcacheablecontentlength)
  (16 MB by default) each. Give Redis the memory for that, or set `RedisTTLSec`.
- **Redis Cluster:** name one node in `RedisServer`. The module reads the
  cluster's slot map and follows its redirections to the other nodes.
- The connection is plain TCP or a Unix socket; the module has no TLS for Redis.
  Keep Redis on the same host or a private network, and set a password.
- While Redis cannot be reached, the module reconnects every
  `RedisReconnectionDelayMs` and does not wait for it on each request.

### Redis with a password or its own user {#redis-auth}

Set `RedisPassword` to log in as the default Redis user. To give the module a
Redis user of its own (Redis 6 or newer), create one that may run only the
commands the module needs:

```bash
redis-cli ACL SETUSER pagespeed on '>your-password' '~*' -@all \
  +get +set +setex +del +select +info +cluster +asking
```

`SELECT` is used only with `RedisDatabaseIndex`, `CLUSTER` and `ASKING` only with
Redis Cluster, and `INFO` only to show the state of Redis. A user made this way is
gone when Redis restarts, unless you also store it in the Redis configuration or
ACL file. This does not close the default Redis user: give that one a password
too, or turn it off.

Then name the user and the password:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RedisServer "cache.example.com:6379";
pagespeed RedisUser "pagespeed";
pagespeed RedisPassword "your-password";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRedisServer "cache.example.com:6379"
ModPagespeedRedisUser "pagespeed"
ModPagespeedRedisPassword "your-password"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RedisServer "cache.example.com:6379"
pagespeed RedisUser "pagespeed"
pagespeed RedisPassword "your-password"
```

</div>

- `RedisUser` without `RedisPassword` has no effect.
- When Redis refuses the login, the module does not use that connection, logs
  `Redis AUTH rejected by <server>` with the reason, and tries again after
  `RedisReconnectionDelayMs`. This also happens when you set only
  `RedisPassword` and the Redis server has no password.
- The password is sent unencrypted, and it is in the configuration file: limit
  who can read that file.

## Flush and purge {#flush-and-purge}

How you clear the cache depends on
[`EnableCachePurge`](/docs/configuration/#enablecachepurge). Off (the default)
gives you one switch for the whole cache, the flush file. On lets you purge a
single URL as well, at the cost of some
[extra work in the metadata cache](/blog/single-url-cache-purge-optimizing-proxy/).

**On IIS the installed `pagespeed.config` sets `EnableCachePurge on`.** You purge
through the admin page, as described under
[Purge with EnableCachePurge on](#purge-with-enablecachepurge-on). From 2.14.0
you can also touch `cache.flush`.

After you add an access rule, or remove a file that was public, purge the
affected addresses, or the whole cache.

### What a purge clears

- Purging a URL clears everything the cache holds for that URL: its rewritten
  copy and rewrite results, and, with the optimizer, its stored page and its
  optimized CSS, JavaScript and images, on every host that uses the optimizer.
- Purge entire cache clears the rewrite cache and the stored pages for every
  host that shares the console's cache path. Optimized files are not removed
  at once, but a page or file stored before the purge is never served again.
- A purge reaches every server process within one poll interval
  ([`CacheFlushPollIntervalSec`](/docs/configuration/#cacheflushpollintervalsec),
  default 5 seconds).
- After a purge, a file is served without its optimized copy until the
  optimizer has checked it again and made a new one. When the origin is behind
  a cache that sends `Age`, a file that visitors request is optimized again once
  that cache's copy is newer than the purge. The module does not look at `Age`
  for the files it downloads itself to rewrite a page.
- The module keeps the most recent few hundred URL purges. After more than
  that, optimized files stored before the oldest purge it still keeps are
  refreshed once, as after a purge of the entire cache.
- On a server without the optimizer a purge clears the rewrite cache; there are
  no stored pages or optimized files.
- A purge from a console reaches the hosts that share its cache path. For a
  host on another cache path, purge from that host's console.
- A purge does not reach a CDN or a browser. Behind a CDN,
  [purge the CDN first, then the module](/docs/cdn-integration/#purging-behind-a-cdn).
- A purge takes one URL, not a pattern. From the whole-server console, a URL
  ending in `*` purges the entire cache.
- A purged URL can stay in the console's URL list for a while after the purge.

The admin console's purge result says what each part did. For a URL: its
rewritten copy and rewrite results cleared, then its stored page and optimized
files cleared, none stored, not cleared, or could not be cleared. When the
URL's host is on another cache path of the server, the result says so and
sends you to that host's console. For the entire cache: the rewrite cache and
the stored pages cleared, and optimized files not removed yet, though a file
stored before the purge is not served again. For the HTML cache's own rules,
see [Purging](/docs/html-cache/#purging) on the HTML cache page.

Where a purge may not make room in a full record, such as from the admin page of
a single site, it fails instead. See
[Refuse purges over the network](/docs/cache-modes/#block-purges).

### Flush everything with EnableCachePurge off

Touch `cache.flush` in the `FileCachePath` directory:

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

The module checks the file's modification time every
[`CacheFlushPollIntervalSec`](/docs/configuration/#cacheflushpollintervalsec)
seconds (default `5`; `0` turns the check off) and then treats everything cached
before that time as expired. The `cache_flush_count` statistic counts the
flushes. To use another file, set
[`CacheFlushFilename`](/docs/configuration/#cacheflushfilename): a name that does
not start with `/` is taken relative to `FileCachePath`.

### Purge with EnableCachePurge on

With `EnableCachePurge on` the module keeps its purge records in `cache.purge`
in the `FileCachePath` directory (or in the file `CacheFlushFilename` names). You
purge through the admin pages. In 2.13.0 and earlier, touching `cache.flush` does
nothing with this setting; from 2.14.0 it empties the whole cache. A purge is a `POST` with the header
`X-Requested-With: XMLHttpRequest`, sent from a client your
[admin access rules](/docs/admin-console/#setup) allow; a `GET` is answered with
`405` and a `POST` without the header with `403`. The examples use the paths
`/pagespeed_admin` and `/pagespeed_global_admin`; use the admin paths your
configuration sets.

```bash
# One URL, from the admin page of the site it belongs to
curl -X POST -H 'X-Requested-With: XMLHttpRequest' \
  'http://example.com/pagespeed_admin/cache?purge=http://example.com/style.css'

# The entire cache: only from the global admin page
curl -X POST -H 'X-Requested-With: XMLHttpRequest' \
  'http://example.com/pagespeed_global_admin/cache?purge=*'
```

The per-site admin page purges URLs of its own host only: a URL on another host,
and `*`, are refused with `403`. With `EnableCachePurge` off, a purge request is
answered with a JSON body that says `"success":false` and names the directive to
add, so a script should check that field and not only the status code.

From 2.14.0, touching `cache.flush` in the `FileCachePath` directory also empties
the cache with `EnableCachePurge on`, unless `CacheFlushFilename` names that same
file. The file is then checked every 5 seconds. If an old `cache.flush` in that
directory has a time in the future, remove it before you upgrade. See
[Flush the entire cache](/docs/cache-modes/#flush-the-entire-cache).

[`BlockPurges`](/docs/cache-modes/#block-purges) refuses purges over the network
with `403`: all of them, or only those by the purge method, from the admin pages
or of the entire cache. It never applies to `cache.flush`.

### Purge with an HTTP method

To purge a URL by sending a request for it with a method such as `PURGE`, set
both `EnableCachePurge on` and [`PurgeMethod`](/docs/configuration/#purgemethod)
(empty by default, which leaves this off):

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

```bash
curl -X PURGE http://example.com/style.css
```

The purge method is not covered by the admin access settings (`StrictAdminAccess`, `AdminDomains` and the other `*Domains` options) on Apache and nginx: a request with that method is answered whatever those settings say, so web-server rules must restrict it, as in the examples above. A URL ending in `*` purges the entire cache, for every virtual host that uses the same `FileCachePath`, as described under [What a purge clears](#what-a-purge-clears). On IIS a request with the purge method follows the admin access rules (`InfoUrlsLocalOnly`, `AdminDomains`): by default only requests from the server itself are accepted, and a refused purge is answered `403`.

### Several servers

A flush or purge applies to the server that receives it: the flush and purge
files are on that server's disk, also when the servers share memcached or Redis.
Run it on every server.

## Size the cache

Start with the default 1 GB cache file and measure. The Storage view of the
admin console's Cache page (`/pagespeed_admin/#/caches?view=storage`, see
[Cache page](/docs/admin-console/#cache-page)) shows for each cache file the
size the cache file reports and whether it has wrapped; its raw counters list
**Current size bytes** and **Evictions**. The Statistics page has the hit and
miss counters per layer:

| Statistics                                     | Layer                           |
| ---------------------------------------------- | ------------------------------- |
| `file_cache_hits`, `file_cache_misses`         | Cache file                      |
| `file_cache_small_hits`, `file_cache_small_misses` | Metadata part of the cache file |
| `shm_cache_hits`, `shm_cache_misses`           | Shared-memory metadata cache    |
| `memcached_async_hits`, `memcached_async_misses` | memcached                     |
| `redis_async_hits`, `redis_async_misses`       | Redis                           |

- **Cache file:** when Current size bytes stays at the configured size while
  Evictions keep climbing and the hit rate drops, raise `FileCacheSizeKb`. The file never grows past
  `FileCacheSizeKb`, so that number is the disk space to reserve.
- **Memory:** the parts of the cache file in use are held in the operating
  system's page cache, which the kernel reclaims under memory pressure. You do
  not need RAM for the whole file; see
  [Memory usage and monitoring](/docs/cache-modes/#memory-usage-and-monitoring).
- **Shared memory:** if `shm_cache_misses` keeps growing against
  `shm_cache_hits` on a busy server, raise `DefaultSharedMemoryCacheKB`. The
  misses are then served from the cache file (or the external cache), so a small
  segment slows lookups but does not change the output.
- **Redis:** plan for whole responses of up to `MaxCacheableContentLength` each,
  for every site that uses the server.

## Related

- [Cache modes](/docs/cache-modes/): the `Cache-Control` the module sends, and
  the cache reference for zero-copy serving and IPRO
- [Configuration reference: caching](/docs/configuration/#area-caching): every
  cache directive with syntax, default and context
- [Admin console](/docs/admin-console/#cache-page): the Cache page and its
  Summary, Purge and Storage views
- [Troubleshooting](/docs/troubleshooting/#native-module-issues): a cache that
  never warms, files that are not picked up
