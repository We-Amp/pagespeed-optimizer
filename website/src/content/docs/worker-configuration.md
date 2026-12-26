---
title: 'Worker and reverse-proxy configuration'
description: 'Every optimizer worker flag and thin nginx module directive of mod_pagespeed (the Docker and reverse-proxy shape), generated from the source.'
order: 22
group: 'Configure'
menu: true
navLabel: 'Worker configuration'
lastUpdated: 2026-12-26
faq:
  - q: 'What is the difference between safe and aggressive cache modes?'
    a: 'Safe mode adds `must-revalidate` to responses with a `max-age`, suppresses stale-while-revalidate synthesis, and strips `immutable`. Aggressive mode adds `public` and `stale-if-error=86400` and allows SWR synthesis. HTML gets `no-cache` in both modes, unless the origin or `pagespeed_html_max_age` gives it a lifetime.'
  - q: 'How do I disable PageSpeed for specific URLs?'
    a: 'Use `pagespeed off` inside a `location` block to disable the module for that path, or `pagespeed_disallow` to skip individual URL patterns (prefix, suffix, or substring) while keeping the module active elsewhere.'
  - q: 'How do I share the cache file between nginx and the worker?'
    a: 'Point `pagespeed_cache_path` (nginx) and the worker cache at the same file (the packaged optimizer worker defaults to `--cache-dir /var/cache/pagespeed-optimizer/v4`). The optimizer worker owns the directory and every file in it (0660 `pagespeed:pagespeed`); the nginx worker user reaches them through membership in group `pagespeed`. Memory-mapped directory sharing is enabled automatically.'
  - q: 'What does the capability mask do?'
    a: 'The 32-bit mask encodes the client image format, viewport, pixel density, Save-Data, and transfer encoding into the cache key, so different optimized variants are served to different clients. Nginx derives the mask from request headers and client hints.'
  - q: 'How large should the Cyclone Cache be?'
    a: 'Small blog or portfolio sites need 256 MB–1 GB (the `--cache-size` default is 1 GB); medium sites (~1,000 pages) need 1–2 GB; large sites (10,000+ pages) need 2–4 GB; and image-heavy sites need 4–8 GB, because each source image can produce up to 37 variants when all proactive flags are enabled. See the sizing table for details.'
---

:::tip[Running the native module?]
This page is for the **Docker / reverse-proxy shape**: the thin nginx module in
front of your origin plus the optimizer worker beside it, as the
`pagespeed-nginx` and `pagespeed-worker` images and the Helm chart run them. If
you installed the in-process module into Apache or nginx from the package
repository, its directives (`ModPagespeed…` / `pagespeed …`) are on the
[configuration reference](/docs/configuration/). For Apache with the worker beside it,
see [Apache with the optimizer worker](/docs/optimizer-worker-apache/).
:::

This shape has a small configuration surface: two required nginx directives
(`pagespeed on;` and `pagespeed_cache_path`), a shared configuration file the
worker writes, and the worker's command-line flags. The reference below is
generated from the product's source, so it lists exactly what the shipped
binaries accept: the directives of the thin module from its command table,
and every flag of the worker from its own `--help` text, each as a fixed
Syntax / Default block (the directives also list their context). Everything
past the two required directives is optional tuning.

To work out which flags your own pages need, run them through a
[PageSpeed Insights test](/analyze/): every failing audit is mapped to the
transform that fixes it, so the report doubles as a configuration checklist.

## Which nginx version

Three things on this site bundle or target an nginx, and they are not the same
version. This table is the one place that says which applies to which shape; the
Docker and sidecar rows come from the version files in the source tree, the
package rows from the signed repository's distribution matrix.

<!-- generated:begin nginx-compat -->

| Shape                                                                               | nginx version                                                    | Configuration surface |
| ----------------------------------------------------------------------------------- | ---------------------------------------------------------------- | --------------------- |
| Docker / reverse proxy (`ghcr.io/we-amp/pagespeed-nginx`, the combined image, Helm) | nginx 1.30.9, bundled in the image                               | Thin module + worker  |
| Native module package, Debian 12 bookworm                                           | nginx 1.22.1 (the distribution's stock nginx; exact-version pin) | Native module         |
| Native module package, Debian 13 trixie                                             | nginx 1.26.3 (the distribution's stock nginx; exact-version pin) | Native module         |
| Native module package, Ubuntu 22.04 jammy                                           | nginx 1.18.0 (the distribution's stock nginx; exact-version pin) | Native module         |
| Native module package, Ubuntu 24.04 noble                                           | nginx 1.24.0 (the distribution's stock nginx; exact-version pin) | Native module         |
| Native module package, Ubuntu 26.04 resolute                                        | nginx 1.28.3 (the distribution's stock nginx; exact-version pin) | Native module         |
| Native module package, AlmaLinux 9 (yum)                                            | nginx 1.20.1 (stock nginx; exact-version pin)                    | Native module         |
| NuGet sidecar `WeAmp.PageSpeed.Sidecar`                                             | nginx 1.30.9, bundled in the package                             | Thin module + worker  |

<!-- generated:end nginx-compat -->

The native module is built per distribution and pinned to that distribution's
exact nginx version (nginx's `--with-compat` does not relax the check), so an
nginx version that is not in the table needs a matching pinned build. The
Docker image and the NuGet sidecar ship their own nginx, so the host's nginx
version does not matter for them.

## Thin module directives {#nginx-directives}

The thin module's directives are available in the `http`, `server` and
`location` contexts, except [`pagespeed_vouch_hosts`](#pagespeed_vouch_hosts),
which is valid in `server` only. A value set at a higher level is inherited by
nested blocks; `pagespeed_vouch_hosts` is never inherited. The module
reads everything else (the worker socket, the HTML toggle, URL normalization, the cache mode when no directive sets it) from the
[shared configuration file](#shared-configuration-file).

<!-- generated:begin thin-module-directives -->

[`pagespeed`](#pagespeed), [`pagespeed_cache_path`](#pagespeed_cache_path), [`pagespeed_disallow`](#pagespeed_disallow), [`pagespeed_hot_threshold`](#pagespeed_hot_threshold), [`pagespeed_max_age`](#pagespeed_max_age), [`pagespeed_immutable_max_age`](#pagespeed_immutable_max_age), [`pagespeed_synthesize_swr`](#pagespeed_synthesize_swr), [`pagespeed_conditional_revalidation`](#pagespeed_conditional_revalidation), [`pagespeed_stale_if_error_max_age`](#pagespeed_stale_if_error_max_age), [`pagespeed_html_compare`](#pagespeed_html_compare), [`pagespeed_html_max_age`](#pagespeed_html_max_age), [`pagespeed_css_max_age`](#pagespeed_css_max_age), [`pagespeed_image_max_age`](#pagespeed_image_max_age), [`pagespeed_ignore_client_directives`](#pagespeed_ignore_client_directives), [`pagespeed_force_refresh_html`](#pagespeed_force_refresh_html), [`pagespeed_force_refresh`](#pagespeed_force_refresh), [`pagespeed_trust_x_forwarded_proto`](#pagespeed_trust_x_forwarded_proto), [`pagespeed_cache_mode`](#pagespeed_cache_mode), [`pagespeed_agent_content_signal`](#pagespeed_agent_content_signal), [`pagespeed_vouch_hosts`](#pagespeed_vouch_hosts)

#### pagespeed {#pagespeed}

- **Syntax:** `pagespeed on | off;`
- **Default:** `off`
- **Context:** http, server, location

When on, the module intercepts responses, serves optimized variants from the
cache, notifies the worker on a miss and adds the `X-PageSpeed` response header
(`HIT` or `MISS`). `pagespeed off;` inside a `location` block switches the module
off for that path; see [Disabling per location](#disabling-pagespeed-per-location).
The thin module's switch is a plain flag; the native module's `on`, `standby` and
`unplugged` states are on the
[configuration reference](/docs/configuration/#modpagespeed).

```nginx
pagespeed on;
```

#### pagespeed_cache_path {#pagespeed_cache_path}

- **Syntax:** `pagespeed_cache_path path;`
- **Default:** `(empty)`
- **Context:** http, server, location

Path of the Cyclone Cache volume file.

```nginx
pagespeed_cache_path /var/lib/pagespeed/cache.vol;
```

Caching is disabled while this is unset. The path must be the same file the
worker opens (`--cache-path`, or the volume stem inside `--cache-dir`). Both
processes open the file with memory-mapped directory sharing, so writes from
either side are immediately visible to the other.

The worker creates the file if it does not exist. For sharing to work the file
must be readable and writable by both the nginx worker processes and the
optimizer worker. The packaged worker takes care of this: it runs as the
unprivileged `pagespeed` user and sets every shared file to 0660 owner+group,
so the only setup the web side needs is membership in group `pagespeed` (the
module package's postinst adds it).

The module also checks that the worker beside this path uses the same cache
format, by comparing its own cache-directory generation with the
`cache_dir_generation` the worker publishes in the
[shared configuration file](#shared-configuration-file). See
[Cache-directory generation check](#cache-directory-generation-check).

#### pagespeed_disallow {#pagespeed_disallow}

- **Syntax:** `pagespeed_disallow pattern;`
- **Default:** —
- **Context:** http, server, location

Excludes URLs from caching and optimization while the module stays active for
everything else. Repeatable; the first matching pattern wins.

```nginx
pagespeed_disallow /api/;       # prefix match
pagespeed_disallow *.woff2;     # suffix match
pagespeed_disallow admin;       # substring match
```

A pattern starting with `/` matches a URL prefix, a pattern starting with `*`
matches a suffix, any other pattern matches as a substring. See
[URL pattern exclusions](#url-pattern-exclusions).

#### pagespeed_hot_threshold {#pagespeed_hot_threshold}

- **Syntax:** `pagespeed_hot_threshold count;`
- **Default:** `5`
- **Context:** http, server, location

Number of fallback hits before a URL counts as "hot" and triggers a warmup
notification to the worker. Only relevant when the worker runs with
[`--enable-warmup`](#--enable-warmup).

#### pagespeed_max_age {#pagespeed_max_age}

- **Syntax:** `pagespeed_max_age seconds;`
- **Default:** `86400`
- **Context:** http, server, location

Cap in seconds on the `max-age` taken from the origin's `Cache-Control`. See the
[cache-control guide](/docs/cache-control/).

#### pagespeed_immutable_max_age {#pagespeed_immutable_max_age}

- **Syntax:** `pagespeed_immutable_max_age seconds;`
- **Default:** `604800`
- **Context:** http, server, location

Cap in seconds for responses the origin marks `Cache-Control: immutable`.

#### pagespeed_synthesize_swr {#pagespeed_synthesize_swr}

- **Syntax:** `pagespeed_synthesize_swr on | off;`
- **Default:** `on`
- **Context:** http, server, location

Synthesizes `stale-while-revalidate` on cache-served (`HIT`) responses. Safe
mode suppresses the synthesis regardless of this flag; see
[`pagespeed_cache_mode`](#pagespeed_cache_mode).

#### pagespeed_conditional_revalidation {#pagespeed_conditional_revalidation}

- **Syntax:** `pagespeed_conditional_revalidation on | off;`
- **Default:** `on`
- **Context:** http, server, location

When a cached entry is stale and has an `ETag` or `Last-Modified` value, asks the
origin with `If-None-Match` or `If-Modified-Since` instead of fetching the whole
file again. On a `304` the cached content is kept and refreshed.

#### pagespeed_stale_if_error_max_age {#pagespeed_stale_if_error_max_age}

- **Syntax:** `pagespeed_stale_if_error_max_age seconds;`
- **Default:** `86400`
- **Context:** http, server, location

Window in seconds during which a stale cached response may be served when the
origin fails; `0` disables it. The default matches the `stale-if-error=86400`
that aggressive mode advertises to downstream caches.

#### pagespeed_html_compare {#pagespeed_html_compare}

- **Syntax:** `pagespeed_html_compare on | off;`
- **Default:** `off`
- **Context:** http, server, location

For HTML that the origin sends without a lifetime above zero and without an
`ETag` or `Last-Modified` header. When on, the module waits for the end of the
origin's response and compares it with the page it stored earlier. If the page
and its headers are the same, the visitor gets the optimized copy, with
`X-PageSpeed: REVALIDATED` and `X-PageSpeed-Revalidation: compare`. If anything
differs, the visitor gets the origin's response unchanged.

- This is not a page cache: every request still goes to the origin.
- The first visits to a page are not optimized. A page is stored after two
  responses in a row were the same, and pages that differ on every request (a
  token or a timestamp in the HTML) are never optimized.
- A response that needs more than 50 ms from its first to its last byte, or is
  larger than 1 MB, is passed on as it arrives. Each nginx worker process holds
  at most 16 MB of responses.
- Measure your own pages before you leave it on. In our page load test with a
  WordPress shop, the compressed HTML was 15 to 20% smaller, but the pages did
  not appear sooner, also not with the origin on the same machine. On a slow
  connection, the largest element of two pages appeared 20 to 30 ms later.
- With an origin at a distance, leave it off: the visitor waits for the last
  byte from the origin before the first byte is sent, up to 50 ms later than
  without it.
- Needs `proxy_buffering` (or its FastCGI counterpart), which is on by default.
- Use one front end per cache volume.

#### pagespeed_html_max_age {#pagespeed_html_max_age}

- **Syntax:** `pagespeed_html_max_age seconds;`
- **Default:** `0`
- **Context:** http, server, location

Default `max-age` in seconds for HTML the origin serves without a
`Cache-Control` header, for [HTML caching](#html-caching). A page from the cache
is sent with this `max-age`, so browsers and shared caches can reuse it for that
time without asking your server. With `0`, a page without a lifetime is used from
the cache only after the origin confirmed it by its `ETag` or `Last-Modified`, and
it is then sent with `no-cache`. A page without these headers is not stored, and it
is passed on without HTML optimization.

When nginx gets your pages through a CDN or another cache, set a longer lifetime
than the time that cache keeps a page. The `Age` it sends counts too: with
`pagespeed_html_max_age 300;`, a page that arrives with `Age: 600` is checked with
the site on every request. See [cache control](/docs/cache-control/#modpagespeed-directives).

#### pagespeed_css_max_age {#pagespeed_css_max_age}

- **Syntax:** `pagespeed_css_max_age seconds;`
- **Default:** `300 (safe) / 86400 (aggressive)` (depends on the resolved cache mode)
- **Context:** http, server, location

Default `max-age` in seconds for CSS and JavaScript the origin serves without a
`Cache-Control` header. The default follows the cache mode.

#### pagespeed_image_max_age {#pagespeed_image_max_age}

- **Syntax:** `pagespeed_image_max_age seconds;`
- **Default:** `1800 (safe) / 86400 (aggressive)` (depends on the resolved cache mode)
- **Context:** http, server, location

Default `max-age` in seconds for images the origin serves without a
`Cache-Control` header. The default follows the cache mode.

#### pagespeed_ignore_client_directives {#pagespeed_ignore_client_directives}

- **Syntax:** `pagespeed_ignore_client_directives none | all | word[,word ...];`
- **Default:** `reload-files,no-transform`
- **Context:** http, server, location

What a client asks for in its own `Cache-Control` or `Pragma` request header and
the module ignores: `none`, `all`, or a comma-separated list of these words.

- `reload-html`: a reload (`no-cache`, `max-age=0`, or `Pragma: no-cache` without
  a `Cache-Control` header) of a page.
- `reload-files`: the same for every other type, such as stylesheets, scripts and
  images.
- `no-transform`: accepted so the list reads the same as in the native module.
  This module never acts on a client's `no-transform`; leaving the word out
  changes nothing and is logged once.

A list replaces the inherited one. With the default, a reload of a page is
checked at the origin and a reload of any other file is answered from the cache.
The response to a request with `Cache-Control: no-store` is never stored,
whatever this is set to. An unknown word stops nginx from starting. See
[Browser force-refresh](/docs/cache-control/#browser-force-refresh).

#### pagespeed_force_refresh_html {#pagespeed_force_refresh_html}

- **Syntax:** `pagespeed_force_refresh_html on | off;`
- **Default:** `on`
- **Context:** http, server, location

Revalidates HTML at the origin when the browser force-refreshes (Ctrl+F5 /
`Cache-Control: no-cache` on the request).

This is an older name for one word of `pagespeed_ignore_client_directives`: `on`
takes `reload-html` off the inherited list, `off` puts it on. Where both names
are set at one level, the newer one wins and nginx logs a warning.

#### pagespeed_force_refresh {#pagespeed_force_refresh}

- **Syntax:** `pagespeed_force_refresh on | off;`
- **Default:** `off`
- **Context:** http, server, location

Revalidates every non-HTML type at the origin on a browser force-refresh.

This is an older name for one word of `pagespeed_ignore_client_directives`: `on`
takes `reload-files` off the inherited list, `off` puts it on. Where both names
are set at one level, the newer one wins and nginx logs a warning.

#### pagespeed_trust_x_forwarded_proto {#pagespeed_trust_x_forwarded_proto}

- **Syntax:** `pagespeed_trust_x_forwarded_proto on | off;`
- **Default:** `off`
- **Context:** http, server, location

Reads the `X-Forwarded-Proto` request header to decide the request scheme
(`http` or `https`) instead of connection-level TLS detection. Use it when
nginx sits behind a TLS-terminating reverse proxy, load balancer or CDN that
sets the header. Only lowercase `http` and `https` values are accepted; any
other value falls back to connection-level detection.

:::caution
Only enable this when the upstream proxy strips and re-sets the
`X-Forwarded-Proto` header. If clients can set the header directly, they can
manipulate scheme detection.
:::

```nginx
# Upstream nginx (TLS termination)
server {
    listen 443 ssl;
    ssl_certificate     /etc/ssl/certs/example.com.pem;    # your certificate
    ssl_certificate_key /etc/ssl/private/example.com.key;  # and its key
    location / {
        proxy_set_header Host $host;
        proxy_set_header X-Forwarded-Proto $scheme;
        proxy_pass http://backend;
    }
}

# Backend nginx (PageSpeed)
server {
    listen 80;
    server_name example.com;
    pagespeed on;
    pagespeed_trust_x_forwarded_proto on;
    pagespeed_cache_path /var/lib/pagespeed/cache.vol;
}
```

#### pagespeed_cache_mode {#pagespeed_cache_mode}

- **Syntax:** `pagespeed_cache_mode safe | aggressive;`
- **Default:** `safe` (unless the worker shared configuration sets aggressive)
- **Context:** http, server, location

Controls how `Cache-Control` headers are assembled on optimized responses.

Safe mode, the default, uses short TTLs and `must-revalidate`:

```nginx
pagespeed_cache_mode safe;
```

Aggressive mode uses long TTLs, `public` and `stale-if-error`. Set it instead of
the line above; nginx accepts one `pagespeed_cache_mode` line per block:

```nginx
pagespeed_cache_mode aggressive;
```

In safe mode, `must-revalidate` is added to every response with a `max-age`, SWR
synthesis is suppressed, and `immutable` is stripped from transformed content.
In aggressive mode, `public` and `stale-if-error=86400` are added, and SWR
synthesis is allowed. HTML gets `no-cache` in both modes, unless the origin or
[`pagespeed_html_max_age`](#pagespeed_html_max_age) gives it a lifetime: a page
from the cache is then sent with that `max-age`. The per-type
defaults of [`pagespeed_css_max_age`](#pagespeed_css_max_age) and
[`pagespeed_image_max_age`](#pagespeed_image_max_age) follow the mode. See
[Cache modes](/docs/cache-modes/) for the full reference.

#### pagespeed_agent_content_signal {#pagespeed_agent_content_signal}

- **Syntax:** `pagespeed_agent_content_signal value | off;`
- **Default:** `(empty)`
- **Context:** http, server, location

The `content-signal` header sent with a Markdown response for agents (the
page's Markdown copy and `/llms.txt`), in the
[Content Signals](https://contentsignals.org/) format. Unset, no header is
sent; `off` stops an inherited value.

```nginx
pagespeed_agent_content_signal "search=yes, ai-input=yes, ai-train=no";
```

The value must be printable ASCII on one line, up to 512 bytes; nginx refuses
to start with any other value. See
[Serve Markdown to AI agents](/docs/agent-optimize/).

#### pagespeed_vouch_hosts {#pagespeed_vouch_hosts}

- **Syntax:** `pagespeed_vouch_hosts host [host ...];`
- **Default:** —
- **Context:** server

Takes one or more host names: `pagespeed_vouch_hosts host [host ...];`. Each is
an exact name, or a leading-wildcard form (`*.example.com` or `.example.com`).
The block vouches for those names in addition to its `server_name` values. Use it
when the block's `server_name` entries are regular expressions or trailing
wildcards. A regular expression, a trailing wildcard, `_`, `*` or an empty name
fails the configuration load. The directive is valid in `server` only and is
never inherited, so an entry vouches only in the block that lists it.

<!-- generated:end thin-module-directives -->

### Cache-Control directives {#cache-control-directives}

`pagespeed_max_age`, `pagespeed_immutable_max_age`, the per-type
`pagespeed_*_max_age` directives, `pagespeed_synthesize_swr`,
`pagespeed_conditional_revalidation` and the two `pagespeed_force_refresh*`
directives together decide the `Cache-Control` and `Age` headers on
cache-served responses. The [cache-control guide](/docs/cache-control/) walks
through the resulting headers per content type, and
[Cache modes](/docs/cache-modes/) through `pagespeed_cache_mode`.

`pagespeed_ignore_client_directives` replaces the two `pagespeed_force_refresh*`
directives, which keep working.

### Cache-directory generation check

A cache directory holds one cache format, and the format is part of the
volume file's name. A module and a worker built for different formats would
open two different files in the same directory and never share a cache. So
the module compares its compiled-in generation with the worker's
`cache_dir_generation`: at start, on every reload, and whenever the worker
rewrites its shared config (the ~1s poll).

| Result     | What the module does                                                                                                                                                                       |
| ---------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `match`    | Uses the cache as normal.                                                                                                                                                                  |
| `mismatch` | Keeps serving with its cache **off**: requests go to the origin, nothing is read or stored, and the worker is not notified. Logs one `[error]` naming both generations and the older side. |
| `retired`  | The configured directory is one the worker has left for a newer one. Serves with its cache **off**, as for `mismatch`, and logs one `[error]` naming the path to set.                          |
| `unknown`  | The worker publishes no generation (older than 2.1.0), or there is no shared config yet. Uses the cache as before and logs one `[warn]`.                                                   |

A mismatch clears itself: once the worker publishes the matching generation,
the module turns its cache back on without a reload and logs "now matches".
The module and the worker are versioned separately, so their version numbers
can differ. The fix is to upgrade or roll back both together, from packages or
from one image tag. For `retired`, set the cache path to the one the error
names and reload nginx.

Three variables expose the result, as this nginx worker last saw it:

| Variable                                | Value                                             |
| --------------------------------------- | ------------------------------------------------- |
| `$pagespeed_cache_generation`           | `match`, `mismatch`, `retired` or `unknown`       |
| `$pagespeed_cache_generation_module`    | The module's generation                           |
| `$pagespeed_cache_generation_optimizer` | The worker's published generation (empty if none) |

Put `log_format` in the `http` block and the `location` in a `server` block:

```nginx
log_format pagespeed_gen '$remote_addr "$request" $status '
                         'cache_generation=$pagespeed_cache_generation';

location = /pagespeed-generation {
    allow 127.0.0.1;
    deny all;
    return 200 "$pagespeed_cache_generation module=$pagespeed_cache_generation_module optimizer=$pagespeed_cache_generation_optimizer\n";
}
```

## Shared configuration file

The worker writes a `pagespeed-shared.conf` file next to the cache file
(in the parent directory of `--cache-path`). Nginx reads this file automatically
using `pagespeed_cache_path` to locate it. The file is polled every ~1 second
for changes.

**Format:** `key=value` (one per line)

**Fields:**

| Key                    | Description                                                                                                                                 | Worker flag      |
| ---------------------- | ------------------------------------------------------------------------------------------------------------------------------------------- | ---------------- |
| `socket_path`          | Unix socket path for nginx-to-worker notifications                                                                                          | `--socket PATH`  |
| `disable_html`         | Whether HTML optimization is disabled (`true`/`false`)                                                                                      | `--disable-html` |
| `html_mode` | `off`, `markdown-static`, `markdown-rendered` or `full` (absent = `full`). Wins over `disable_html`, which is still written (`true` exactly when the mode is `off`) for older readers | `--html-mode MODE` |
| `cache_dir_generation` | Cache-directory generation N (skew = loud handshake failure; nginx turns its cache off, see [the check](#cache-directory-generation-check)) | (compiled in)    |
| `cache_mode` | `safe` or `aggressive`; the module uses it when no `pagespeed_cache_mode` directive sets one | `cache_mode` config key |
| `strip_query_extensions` | Extensions whose query string is dropped from cache keys, with `--strip-query-groups` already expanded into the list | `--strip-query-extensions`, `--strip-query-groups` |
| `strip_query_params` | Query parameters dropped from cache keys | `--strip-query-params` |
| `derives_module_markdown` | `true` when the worker derives the Markdown copy of pages a web-server module stores (`--agent-optimize` on and `html_mode` not `off`), otherwise `false`. The module gates its HTML cache on it; absent means a worker that predates it, and the module then asks for a `markdown-*` mode as before | `--agent-optimize`, `--html-mode MODE` |

The file also carries other keys the module reads (version, process id,
Markdown and Web Bot Auth settings, RSL-CAP settings and the volume size).
Host aliases are published in a separate file next to the cache. The file is
written atomically at mode 0640 `pagespeed:pagespeed`: readable
by the worker and its group-`pagespeed` peers, not by the world.

The shared config file is written on worker startup and whenever settings change
via `PATCH /v1/config`. This eliminates the need to duplicate configuration
between the nginx config and worker flags.

When nginx cannot read the file after a change, or finds it incomplete, it keeps
the settings it read before, reads the file again every second, and logs each
reason once: `cannot use the shared config at ...; keeping the settings read
before`. A file with a newer format version than the module knows is handled the
same way.

A running worker process keeps its settings until it can read the file again.
After a reload, or when a worker process is replaced, nginx uses the settings
from its last start or reload with a usable file, which can be older; without
any, the defaults. Web Bot Auth and RSL-CAP are off by default, so check the
error log for this message before you reload. If you rely on their rules, run
`nginx -s reload` once after you change them in the optimizer, so that the nginx
master process has the change too.

To turn a rule off, restart the optimizer without its flag. To make nginx forget
the settings of an optimizer you removed, restart nginx: a reload keeps them.

On a cache miss, nginx reads the `socket_path` from the shared config and sends
a fire-and-forget notification to the worker. If the socket is not available
(worker not running, socket not yet created), the notification is silently
dropped. The original content continues to be served from the cache.

## Configuration file keys {#config-file-keys}

Settings that can change while the worker runs are stored in `pagespeed.json`, in the same directory as the cache file: `/var/cache/pagespeed-optimizer/v4/pagespeed.json` with the packages, `/data/pagespeed.json` in the container images, unless you set `DATA_DIR`. The same keys are read and written by `GET /v1/config` and `PATCH /v1/config` (see the [HTTP API](/docs/http-api/)). Most keys have a matching [worker flag](#worker-flags). A few keys, such as `avif_speed`, have no flag and are set in the file or through the API only.

Startup-only settings (socket path, cache path and size, thread count, connection limits, query-string stripping, host aliases and the Web Bot Auth and RSL-CAP settings) are not keys: a `PATCH` that names one is answered with "Cannot change at runtime" and the setting is left as it was. A value outside its accepted range is rejected or clamped, as the table says, and `PATCH` reports each outcome in `applied`, `rejected` and `warnings`. Where a flag starts with `--no-` or `--disable-`, the key is its positive or `disable_` counterpart, so `--no-lazy-load-images` is `"disable_lazy_load": true` and `--no-content-analysis` is `"content_analysis": false`.

<!-- generated:begin config-keys -->

| Key                             | Type    | Accepted values                                         | Default    | Worker flag                        | Description                                                                                                                                                                                                      |
| ------------------------------- | ------- | ------------------------------------------------------- | ---------- | ---------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `jpeg_quality`                  | integer | 1 to 100 (out-of-range values are clamped)              | `85`       | `--jpeg-quality`                   | JPEG output quality.                                                                                                                                                                                             |
| `webp_quality`                  | integer | 0 to 100 (out-of-range values are clamped)              | `75`       | `--webp-quality`                   | WebP output quality.                                                                                                                                                                                             |
| `avif_quality`                  | integer | 0 to 100 (out-of-range values are clamped)              | `60`       | `--avif-quality`                   | AVIF output quality.                                                                                                                                                                                             |
| `avif_speed`                    | integer | 0 to 10 (out-of-range values are clamped)               | `6`        | none                               | AVIF encoder speed. 0 is the slowest setting with the best compression, 10 the fastest. Set in `pagespeed.json` or with `PATCH /v1/config` only; there is no command-line flag.                                  |
| `savedata_jpeg_quality`         | integer | 1 to 100 (out-of-range values are clamped)              | `60`       | `--savedata-jpeg-quality`          | JPEG quality for visitors who send the Save-Data header.                                                                                                                                                         |
| `savedata_webp_quality`         | integer | 0 to 100 (out-of-range values are clamped)              | `50`       | `--savedata-webp-quality`          | WebP quality for Save-Data visitors.                                                                                                                                                                             |
| `savedata_avif_quality`         | integer | 0 to 100 (out-of-range values are clamped)              | `45`       | `--savedata-avif-quality`          | AVIF quality for Save-Data visitors.                                                                                                                                                                             |
| `mobile_width`                  | integer | 0 or 160-10000                                          | `480`      | `--mobile-width`                   | Width in pixels that images are resized to for mobile viewports. 0 turns the mobile size off.                                                                                                                    |
| `tablet_width`                  | integer | 0 or 160-10000                                          | `768`      | `--tablet-width`                   | Width in pixels that images are resized to for tablet viewports. 0 turns the tablet size off.                                                                                                                    |
| `desktop_width`                 | integer | 0 or 160-10000                                          | `0`        | `--desktop-width`                  | Width in pixels that images are resized to for desktop viewports. 0 means no resize.                                                                                                                             |
| `proactive_image_variants`      | boolean | true or false                                           | `false`    | `--proactive-image-variants`       | Generate the other image formats ahead of the first request for them.                                                                                                                                            |
| `proactive_viewport_variants`   | boolean | true or false                                           | `true`     | `--no-proactive-viewport-variants` | Generate the other viewport sizes ahead of the first request. `false` is the same as the flag.                                                                                                                   |
| `proactive_savedata_variants`   | boolean | true or false                                           | `true`     | `--no-proactive-savedata-variants` | Generate the Save-Data variants ahead of the first request. `false` is the same as the flag.                                                                                                                     |
| `proactive_density_variants`    | boolean | true or false                                           | `true`     | `--no-proactive-density-variants`  | Generate the pixel-density variants ahead of the first request. `false` is the same as the flag.                                                                                                                 |
| `content_analysis`              | boolean | true or false                                           | `true`     | `--no-content-analysis`            | Choose quality presets from the content of each image. `false` is the same as the flag.                                                                                                                          |
| `quality_verify`                | boolean | true or false                                           | `true`     | `--no-quality-verify`              | Check each encoded image against the SSIMULACRA2 target. `false` is the same as the flag.                                                                                                                        |
| `learned_quality`               | boolean | true or false                                           | `true`     | `--no-learned-quality`             | Predict the quality setting with the learned model. `false` is the same as the flag.                                                                                                                             |
| `learned_quality_jpeg`          | boolean | true or false                                           | `true`     | `--no-learned-quality-jpeg`        | Use the learned model for JPEG. `false` is the same as the flag.                                                                                                                                                 |
| `learned_quality_webp`          | boolean | true or false                                           | `true`     | `--no-learned-quality-webp`        | Use the learned model for WebP. `false` is the same as the flag.                                                                                                                                                 |
| `learned_quality_avif`          | boolean | true or false                                           | `true`     | `--no-learned-quality-avif`        | Use the learned model for AVIF. `false` is the same as the flag.                                                                                                                                                 |
| `cache_mode`                    | string  | 'safe' or 'aggressive'                                  | `safe`     | none                               | Cache behavior the module uses when no `pagespeed_cache_mode` directive sets one. Config file only; there is no command-line flag.                                                                               |
| `html_mode`                     | string  | `off`, `markdown-static`, `markdown-rendered` or `full` | `full`     | `--html-mode`                      | What the worker does with HTML: `off`, `markdown-static`, `markdown-rendered` or `full`. Wins over `disable_html` when both are given.                                                                           |
| `disable_html`                  | boolean | true or false                                           | `false`    | `--disable-html`                   | Legacy form of `html_mode`: `true` is `off`, `false` is `full`. The worker still writes it for older readers.                                                                                                    |
| `disable_css`                   | boolean | true or false                                           | `false`    | `--disable-css`                    | Turn CSS minification off.                                                                                                                                                                                       |
| `disable_js`                    | boolean | true or false                                           | `false`    | `--disable-js`                     | Turn JavaScript minification off.                                                                                                                                                                                |
| `disable_image`                 | boolean | true or false                                           | `false`    | `--disable-image`                  | Turn image transcoding off.                                                                                                                                                                                      |
| `disable_lazy_load`             | boolean | true or false                                           | `false`    | `--no-lazy-load-images`            | Turn off `loading="lazy"` injection.                                                                                                                                                                             |
| `disable_image_dimensions`      | boolean | true or false                                           | -          | `--no-image-dimensions`            | Former name of `enable_image_dimensions`, with the opposite value: `true` turns width and height injection off.                                                                                                  |
| `enable_image_dimensions`       | boolean | true or false                                           | `false`    | `--enable-image-dimensions`        | Add missing image width and height. Can stretch images your CSS sizes in one direction (see [Image dimensions](#image-dimensions)). New after 2.13.0; before, on unless `disable_image_dimensions` is `true`.    |
| `disable_lcp_preload`           | boolean | true or false                                           | `false`    | `--no-lcp-preload`                 | Turn off the LCP image preload hint.                                                                                                                                                                             |
| `disable_preconnect_injection`  | boolean | true or false                                           | `false`    | `--no-preconnect-injection`        | Turn off preconnect hint injection.                                                                                                                                                                              |
| `enable_speculation_rules`      | boolean | true or false                                           | `false`    | `--enable-speculation-rules`       | Inject speculation rules.                                                                                                                                                                                        |
| `enable_font_preload`           | boolean | true or false                                           | `false`    | none                               | Preload the web fonts visible text above the fold uses (experimental; see [Font preload](#font-preload)). Config file only; there is no command-line flag.                                                       |
| `disable_async_css`             | boolean | true or false                                           | `false`    | `--no-async-css`                   | Keep stylesheets render-blocking and inline no above-the-fold CSS.                                                                                                                                               |
| `disable_script_deferral`       | boolean | true or false                                           | -          | `--no-script-deferral`             | Former name of `enable_script_deferral`, with the opposite value: `true` turns script deferral off.                                                                                                              |
| `enable_script_deferral`        | boolean | true or false                                           | `false`    | `--enable-script-deferral`         | Add `defer` to scripts browser analysis found idle (see [Script deferral](#script-deferral)). New after 2.13.0; up to 2.13.0 the feature is on with browser analysis unless `disable_script_deferral` is `true`. |
| `disable_css_import_flattening` | boolean | true or false                                           | `false`    | `--no-css-import-flattening`       | Turn CSS `@import` flattening off.                                                                                                                                                                               |
| `async_css_min_coverage`        | number  | 0.0-1.0                                                 | `0.10`     | `--async-css-min-coverage`         | Minimum share of a stylesheet that is critical before it is deferred. 0 turns the check off.                                                                                                                     |
| `async_css_min_deferred_bytes`  | integer | >= 0                                                    | `15000`    | `--async-css-min-deferred-bytes`   | Stylesheets smaller than this many bytes are always deferred, whatever their coverage.                                                                                                                           |
| `target_ssimulacra2`            | number  | 0-100                                                   | `70.0`     | `--target-ssimulacra2`             | Target SSIMULACRA2 score.                                                                                                                                                                                        |
| `denoise_threshold`             | any     | -                                                       | -          | `--denoise-threshold`              | Deprecated and ignored. Accepted so an existing file keeps loading; a warning is returned.                                                                                                                       |
| `denoise_sigma_spatial`         | any     | -                                                       | -          | `--denoise-sigma-spatial`          | Deprecated and ignored. Accepted so an existing file keeps loading; a warning is returned.                                                                                                                       |
| `denoise_sigma_range`           | any     | -                                                       | -          | `--denoise-sigma-range`            | Deprecated and ignored. Accepted so an existing file keeps loading; a warning is returned.                                                                                                                       |
| `savedata_score_reduction`      | number  | 0-50                                                    | `15.0`     | `--savedata-score-reduction`       | How far the SSIMULACRA2 target drops for Save-Data visitors.                                                                                                                                                     |
| `enable_warmup`                 | boolean | true or false                                           | `false`    | `--enable-warmup`                  | Warm up variants of frequently requested URLs.                                                                                                                                                                   |
| `ssimulacra2_tolerance`         | number  | 0-50                                                    | `5.0`      | `--ssimulacra2-tolerance`          | Accepted deviation from the SSIMULACRA2 target.                                                                                                                                                                  |
| `gzip_level`                    | integer | 0 to 9 (out-of-range values are clamped)                | `6`        | `--gzip-level`                     | Gzip compression level. 0 turns gzip off.                                                                                                                                                                        |
| `brotli_level`                  | integer | 0 to 11 (out-of-range values are clamped)               | `6`        | `--brotli-level`                   | Brotli compression level. 0 turns Brotli off.                                                                                                                                                                    |
| `svg_mode`                      | string  | detect, preview, or auto                                | `detect`   | `--svg-mode`                       | SVG auto-vectorization mode.                                                                                                                                                                                     |
| `svg_candidacy_threshold`       | integer | 0 to 100 (out-of-range values are clamped)              | `50`       | `--svg-candidacy-threshold`        | Candidacy score threshold for vectorization.                                                                                                                                                                     |
| `svg_max_pixels`                | integer | 1-16777216                                              | `65536`    | `--svg-max-pixels`                 | Maximum decoded size, in pixels, of an image considered for vectorization.                                                                                                                                       |
| `svg_preset`                    | integer | 0-2                                                     | `1`        | `--svg-preset`                     | Vectorizer preset: 0 black and white, 1 poster, 2 photo. Reserved.                                                                                                                                               |
| `svg_color_precision`           | integer | 0-8                                                     | `0`        | `--svg-color-precision`            | Color precision: 0 adaptive, 1 to 8 fixed.                                                                                                                                                                       |
| `svg_filter_speckle`            | integer | 0-1000                                                  | `4`        | `--svg-filter-speckle`             | Minimum cluster area kept.                                                                                                                                                                                       |
| `svg_max_paths`                 | integer | 1-100000                                                | `500`      | `--svg-max-paths`                  | Maximum number of `<path>` elements in a generated SVG.                                                                                                                                                          |
| `svg_max_svg_bytes`             | integer | 1KB-16MB                                                | `262144`   | `--svg-max-svg-bytes`              | Maximum uncompressed size, in bytes, of a generated SVG.                                                                                                                                                         |
| `svg_fidelity_threshold`        | number  | 0-100                                                   | `55.0`     | `--svg-fidelity-threshold`         | Minimum SSIMULACRA2 score for a vectorized result. Reserved.                                                                                                                                                     |
| `svg_exclude_lcp`               | boolean | true or false                                           | `true`     | `--svg-exclude-lcp`                | Skip LCP images.                                                                                                                                                                                                 |
| `svg_timeout_ms`                | integer | 10-60000                                                | `500`      | `--svg-timeout-ms`                 | Vectorization time limit in milliseconds. Reserved.                                                                                                                                                              |
| `quality_cap_margin`            | integer | 0 to 50 (out-of-range values are clamped)               | `10`       | none                               | Deprecated and ignored: it no longer changes the quality cap. Use `no_quality_cap`.                                                                                                                              |
| `no_quality_cap`                | boolean | true or false                                           | `false`    | none                               | Turn off the cap that keeps a same-format JPEG re-encode at the detected source quality. Config file only; there is no command-line flag.                                                                        |
| `max_url_length`                | integer | 64-65536                                                | `8192`     | `--max-url-length`                 | Maximum URL length, in bytes.                                                                                                                                                                                    |
| `max_html_size`                 | integer | 1KB-64MB                                                | `5242880`  | `--max-html-size`                  | Maximum HTML size, in bytes.                                                                                                                                                                                     |
| `max_css_size`                  | integer | 1KB-64MB                                                | `2097152`  | `--max-css-size`                   | Maximum CSS size, in bytes.                                                                                                                                                                                      |
| `max_js_size`                   | integer | 1KB-64MB                                                | `2097152`  | `--max-js-size`                    | Maximum JavaScript size, in bytes.                                                                                                                                                                               |
| `max_image_size`                | integer | 1KB-256MB                                               | `10485760` | `--max-image-size`                 | Maximum image size, in bytes.                                                                                                                                                                                    |

<!-- generated:end config-keys -->

## Worker flags

The `factory_worker` binary accepts the flags below. The blocks are generated
from the worker's own usage text, so a flag listed here is a flag the shipped
binary accepts, and `--help` on your installed version shows the same list.
Boolean `--no-…` flags switch a transform off, and
`--enable-…` flags switch on one that is off by default; the
`(default: …)` in a description is the worker's own wording.

<!-- generated:begin worker-flags -->

Sections: [General options](#flags-general-options) (94) · [Windows service](#flags-windows-service) (2) · [Cache key normalization](#flags-cache-key-normalization) (4) · [SVG auto-vectorization](#flags-svg-auto-vectorization) (11) · [Agent optimize (experimental, off by default)](#flags-agent-optimize-experimental-off-by-default) (9) · [Web Bot Auth (observe-only, off by default)](#flags-web-bot-auth-observe-only-off-by-default) (4) · [RSL-CAP enforcement (experimental, off by default)](#flags-rsl-cap-enforcement-experimental-off-by-default) (5).

### General options {#flags-general-options}

[`--socket`](#--socket), [`--cache-dir`](#--cache-dir), [`--cache-path`](#--cache-path), [`--cache-size`](#--cache-size), [`--ram-cache-size`](#--ram-cache-size), [`--read-lease-duration`](#--read-lease-duration), [`--lease-wrap-ceiling`](#--lease-wrap-ceiling), [`--num-threads`](#--num-threads), [`--max-connections`](#--max-connections), [`--max-buffer-size`](#--max-buffer-size), [`--connection-timeout`](#--connection-timeout), [`--shutdown-timeout`](#--shutdown-timeout), [`--html-mode`](#--html-mode), [`--disable-html`](#--disable-html), [`--disable-css`](#--disable-css), [`--disable-js`](#--disable-js), [`--disable-image`](#--disable-image), [`--proactive-image-variants`](#--proactive-image-variants), [`--no-proactive-viewport-variants`](#--no-proactive-viewport-variants), [`--no-proactive-savedata-variants`](#--no-proactive-savedata-variants), [`--no-proactive-density-variants`](#--no-proactive-density-variants), [`--enable-warmup`](#--enable-warmup), [`--no-lazy-load-images`](#--no-lazy-load-images), [`--enable-image-dimensions`](#--enable-image-dimensions), [`--no-image-dimensions`](#--no-image-dimensions), [`--no-lcp-preload`](#--no-lcp-preload), [`--no-preconnect-injection`](#--no-preconnect-injection), [`--no-async-css`](#--no-async-css), [`--async-css-min-coverage`](#--async-css-min-coverage), [`--async-css-min-deferred-bytes`](#--async-css-min-deferred-bytes), [`--enable-script-deferral`](#--enable-script-deferral), [`--no-script-deferral`](#--no-script-deferral), [`--enable-speculation-rules`](#--enable-speculation-rules), [`--no-content-analysis`](#--no-content-analysis), [`--no-preserve-c2pa`](#--no-preserve-c2pa), [`--c2pa-carry`](#--c2pa-carry), [`--denoise-threshold`](#--denoise-threshold), [`--denoise-sigma-spatial`](#--denoise-sigma-spatial), [`--denoise-sigma-range`](#--denoise-sigma-range), [`--no-quality-verify`](#--no-quality-verify), [`--target-ssimulacra2`](#--target-ssimulacra2), [`--ssimulacra2-tolerance`](#--ssimulacra2-tolerance), [`--no-learned-quality`](#--no-learned-quality), [`--no-learned-quality-jpeg`](#--no-learned-quality-jpeg), [`--no-learned-quality-webp`](#--no-learned-quality-webp), [`--no-learned-quality-avif`](#--no-learned-quality-avif), [`--savedata-score-reduction`](#--savedata-score-reduction), [`--gzip-level`](#--gzip-level), [`--brotli-level`](#--brotli-level), [`--no-css-import-flattening`](#--no-css-import-flattening), [`--mobile-width`](#--mobile-width), [`--tablet-width`](#--tablet-width), [`--desktop-width`](#--desktop-width), [`--jpeg-quality`](#--jpeg-quality), [`--webp-quality`](#--webp-quality), [`--avif-quality`](#--avif-quality), [`--savedata-jpeg-quality`](#--savedata-jpeg-quality), [`--savedata-webp-quality`](#--savedata-webp-quality), [`--savedata-avif-quality`](#--savedata-avif-quality), [`--max-url-length`](#--max-url-length), [`--max-html-size`](#--max-html-size), [`--max-css-size`](#--max-css-size), [`--max-js-size`](#--max-js-size), [`--max-image-size`](#--max-image-size), [`--log-level`](#--log-level), [`--log-format`](#--log-format), [`--api-socket`](#--api-socket), [`--api-port`](#--api-port), [`--api-bind`](#--api-bind), [`--api-allow-remote`](#--api-allow-remote), [`--api-no-auth`](#--api-no-auth), [`--api-token`](#--api-token), [`--api-read-open`](#--api-read-open), [`--block-purges`](#--block-purges), [`--no-security-headers`](#--no-security-headers), [`--console-dir`](#--console-dir), [`--enable-browser-analysis`](#--enable-browser-analysis), [`--browser-sandbox`](#--browser-sandbox), [`--browser-user-data-dir`](#--browser-user-data-dir), [`--chrome-binary`](#--chrome-binary), [`--chrome-recycle-interval`](#--chrome-recycle-interval), [`--chrome-page-timeout`](#--chrome-page-timeout), [`--chrome-max-memory`](#--chrome-max-memory), [`--chrome-startup-timeout`](#--chrome-startup-timeout), [`--no-browser-critical-css`](#--no-browser-critical-css), [`--no-browser-lazy-loading`](#--no-browser-lazy-loading), [`--no-browser-lcp-preload`](#--no-browser-lcp-preload), [`--no-browser-image-sizing`](#--no-browser-image-sizing), [`--browser-queue-size`](#--browser-queue-size), [`--browser-profile-ttl`](#--browser-profile-ttl), [`--allow-private-urls`](#--allow-private-urls), [`--reset-serve-counters`](#--reset-serve-counters), [`--version`](#--version), [`--help`](#--help)

#### --socket {#--socket}

- **Syntax:** `--socket PATH`
- **Default:** `/run/pagespeed-optimizer/notify.sock`

Unix socket path (default: /run/pagespeed-optimizer/notify.sock)

```bash
factory_worker --socket /run/pagespeed-optimizer/notify.sock
```

The socket path reaches nginx automatically through the
[shared configuration file](#shared-configuration-file); no nginx directive is
needed. The worker creates the socket at startup with an explicit 0660
owner+group mode, never umask-derived, so the web side reaches it through group
`pagespeed` membership rather than world permissions. The directory must exist
and be writable by the worker's user (the packaged unit uses a systemd
`RuntimeDirectory`, 0750 `pagespeed:pagespeed`).

#### --cache-dir {#--cache-dir}

- **Syntax:** `--cache-dir DIR`
- **Default:** `/var/cache/pagespeed-optimizer/v4`

Cache directory; the volume, shared config and serve-stats live inside it (default: /var/cache/pagespeed-optimizer/v4)

```bash
factory_worker --cache-dir /var/cache/pagespeed-optimizer/v4
```

The `v4` in the default is the compiled-in cache-directory generation; from
2.5.0 to 2.13.0 it was `v3`. The
directory must exist, be writable by the worker, and the volume files and
shared configuration there must be owned by the worker's user and a per-site
record must be a regular file; otherwise the worker refuses to start and names the
cause. Other files in the directory are ignored.
The packaged tmpfiles.d drop-in creates the default as 3770
`pagespeed:pagespeed` (setgid so the group is inherited, sticky so one group
member cannot remove another's files).

#### --cache-path {#--cache-path}

- **Syntax:** `--cache-path PATH`
- **Default:** —

Expert override: full cache volume file STEM (deliberately extensionless); wins over --cache-dir

```bash
factory_worker --cache-path /var/cache/pagespeed-optimizer/v4/cache
```

Must match the nginx [`pagespeed_cache_path`](#pagespeed_cache_path) directive.
The worker reads original content from this file and writes optimized variants
back to it.

#### --cache-size {#--cache-size}

- **Syntax:** `--cache-size BYTES`
- **Default:** `1073741824`

Cache size in bytes (default: 1073741824)

```bash
factory_worker --cache-size 536870912  # 512 MB
```

Total size of the Cyclone Cache volume. The volume is written as a ring: when it
is full, the oldest entries are overwritten first. See [Sizing the cache](#sizing-the-cache).

After you change the size, restart the optimizer and then reload nginx: a
running nginx keeps using the volume of the old size until it is reloaded.

**Sizes with a unit.** From 2.14.0, every flag that takes `BYTES` also accepts a whole number
followed by K, M or G, counted in steps of 1024: `--cache-size 2G` is
2147483648 bytes. `KB`, `KiB` and `Ki` mean the same as `K`, and so on for M and G;
upper and lower case are the same, and there is no space before the unit. The
`CACHE_SIZE` environment variable of the packages and the container images takes
the same values. In the [configuration file](#config-file-keys), write such a
size as a string: `"max_html_size": "6M"`.

A number that is not quite right does not stop the worker. It ignores other text
after a number, and it replaces a cache size that no cache fits in by its
default: 512 MiB in the packages and the container images, 1 GiB otherwise. A
size just below the smallest possible one, from 512 KiB, becomes 1 MiB. All are
logged as a warning at startup that names the setting and
the value in use. A value that does not start with a number stops the worker
with an error that names the setting.

#### --ram-cache-size {#--ram-cache-size}

- **Syntax:** `--ram-cache-size BYTES`
- **Default:** `67108864`

RAM cache size in bytes, 0 to disable (default: 67108864)

The RAM tier uses write-around semantics: writes go to the volume, reads
populate the RAM cache on a miss, so nginx and the worker never see stale copies
of each other's writes. See [Threading and memory](#threading).

#### --read-lease-duration {#--read-lease-duration}

- **Syntax:** `--read-lease-duration MS`
- **Default:** `5000`

Cache read-lease duration for wrap deferral, 0 to disable leases (default: 5000)

```bash
factory_worker --read-lease-duration 0  # disable read leases
```

While a lease is live the cache defers overwriting that region, so in-flight
zero-copy responses are never served corrupted bytes. `0` disables leases
(writes are never deferred). On a full cache under sustained read traffic,
leases can delay new writes to a hot region; lowering or disabling them favors
write throughput over zero-copy read protection.

#### --lease-wrap-ceiling {#--lease-wrap-ceiling}

- **Syntax:** `--lease-wrap-ceiling MS`
- **Default:** `60000`

Max continuous wrap deferral before a wrap is forced (default: 60000)

```bash
factory_worker --lease-wrap-ceiling 30000
```

Only relevant when read leases are enabled. Lower values favor write admission
at a full cache; responses that hold cache content longer than this ceiling fall
back to copying.

#### --num-threads {#--num-threads}

- **Syntax:** `--num-threads N`
- **Default:** `auto`

Thread pool size for notification processing (default: auto)

`auto` sizes the pool from the CPUs the worker may use, following the CPU limit of its container or cgroup. See
[Threading and memory](#threading).

The limit is also followed when it is set on a systemd service, with
`CPUQuota=`, or on a slice above it. The worker starts at least two threads.

:::next-release{after="2.14.0"}
With a memory limit of 512 MiB or less, it starts one.
:::

#### --max-connections {#--max-connections}

- **Syntax:** `--max-connections N`
- **Default:** `128`

Max simultaneous connections (default: 128)

```bash
factory_worker --max-connections 256
```

When the limit is reached, new connections are accepted and immediately closed.
Monitor the [health check](#health-check) to track connection usage.

#### --max-buffer-size {#--max-buffer-size}

- **Syntax:** `--max-buffer-size BYTES`
- **Default:** `1048576`

Max per-client buffer size (default: 1048576)

```bash
factory_worker --max-buffer-size 2097152  # 2 MB
```

Connections exceeding this buffer size are disconnected, so a malformed or
oversized message cannot exhaust memory.

#### --connection-timeout {#--connection-timeout}

- **Syntax:** `--connection-timeout MS`
- **Default:** `30000`

Idle connection timeout in ms (default: 30000)

```bash
factory_worker --connection-timeout 60000  # 60 seconds
```

Connections that send no data within the timeout are closed.

#### --shutdown-timeout {#--shutdown-timeout}

- **Syntax:** `--shutdown-timeout MS`
- **Default:** `5000`

Graceful shutdown timeout in ms (default: 5000)

```bash
factory_worker --shutdown-timeout 10000  # 10 seconds
```

On SIGTERM or SIGINT the worker stops accepting new connections and waits up to
this long for active connections to drain before force-closing them.

#### --html-mode {#--html-mode}

- **Syntax:** `--html-mode MODE`
- **Default:** `full`

What the worker does with HTML: off, markdown-static, markdown-rendered or full (default: full)

`off` ignores HTML notifications, like `--disable-html`. `full` is today's
behaviour: optimized HTML variants, plus the Markdown copy for agents when
`--agent-optimize` is on. `markdown-static` and `markdown-rendered` write no
optimized HTML variant; the Markdown copy for agents is the only output derived
from a page. On pages the nginx front stores, the two `markdown-*` modes
currently build the agent copy the same way. HTML variants stored under `full`
keep being served after a switch until the page changes or is refreshed; purge
after switching to drop them at once. When both `--html-mode` and `--disable-html` are given,
`--html-mode` wins. The same setting is `html_mode` in `pagespeed.json` and
`PATCH /v1/config`, where the legacy `disable_html` (`true` = `off`, `false` =
`full`) is still accepted and still reported. Restoring a configuration saved by
an older console, which carries only `disable_html`, therefore sets `off` or
`full`; set `--html-mode` again after restoring one.

For pages a web-server module stores itself, both `markdown-*` modes derive the
Markdown copy from the stored page alone, with `--agent-optimize` on: no browser
runs and no request leaves the worker. From 2.12.0,
`full` derives those copies too. With `--agent-optimize` on, a page a web-server
module stores gets its Markdown copy in every mode but `off`, and nothing else
runs for it: no optimized HTML variant, no browser, no request. `--html-mode`
then governs only the pages the nginx front stores, so a worker that serves both
can stay in `full`. The worker publishes this in its shared config
(`derives_module_markdown`), and a module that reads it no longer asks for a
Markdown mode.

When upgrading, restart the optimizer before reloading the web server: an older
optimizer refuses the module's notifications for stored pages.

#### --disable-html {#--disable-html}

- **Syntax:** `--disable-html`
- **Default:** —

Disable HTML optimization

HTML notifications from nginx are ignored: no critical-CSS inlining, no HTML
transforms, no HTML caching.

#### --disable-css {#--disable-css}

- **Syntax:** `--disable-css`
- **Default:** —

Disable CSS minification

CSS notifications are ignored.

#### --disable-js {#--disable-js}

- **Syntax:** `--disable-js`
- **Default:** —

Disable JS minification

JavaScript notifications are ignored.

#### --disable-image {#--disable-image}

- **Syntax:** `--disable-image`
- **Default:** —

Disable image transcoding

Image notifications are ignored.

#### --proactive-image-variants {#--proactive-image-variants}

- **Syntax:** `--proactive-image-variants`
- **Default:** `off`

Enable proactive multi-format image generation (default: off)

Without this flag the worker writes WebP, AVIF and an optimized original for
the one client profile (viewport, pixel density and Save-Data) the notification
asked for. With it, the same decode also covers the other viewports, densities
and Save-Data states. See [Proactive variant generation](#proactive-variant-generation).

#### --no-proactive-viewport-variants {#--no-proactive-viewport-variants}

- **Syntax:** `--no-proactive-viewport-variants`
- **Default:** —

Disable proactive viewport sibling generation

By default variants for all three viewport classes (mobile, tablet, desktop) are
generated from one decode, resized to each viewport's target width. With this
flag only the viewport in the notification is produced.

#### --no-proactive-savedata-variants {#--no-proactive-savedata-variants}

- **Syntax:** `--no-proactive-savedata-variants`
- **Default:** —

Disable proactive Save-Data sibling generation

By default both normal-quality and Save-Data (lower-quality) variants are
generated from each decode. With this flag only the notification's Save-Data
preference is produced. The Save-Data quality levels are the `--savedata-*-quality`
flags.

#### --no-proactive-density-variants {#--no-proactive-density-variants}

- **Syntax:** `--no-proactive-density-variants`
- **Default:** —

Disable proactive pixel density sibling generation

By default variants for both 1x and 2x+ pixel density are generated from each
decode; for 2x+ the viewport target width is doubled before resizing (a
mobile/2x variant targets 960px instead of 480px). With this flag only the
density in the notification is produced.

#### --enable-warmup {#--enable-warmup}

- **Syntax:** `--enable-warmup`
- **Default:** `off`

Enable hot URL variant warmup (default: off)

When nginx detects a URL exceeding [`pagespeed_hot_threshold`](#pagespeed_hot_threshold)
it sends a warmup sentinel to the worker. With warmup enabled, the worker
pre-generates all missing variants for that URL; without it, warmup
notifications are ignored.

#### --no-lazy-load-images {#--no-lazy-load-images}

- **Syntax:** `--no-lazy-load-images`
- **Default:** —

Disable loading="lazy" injection

See [Lazy load images](#lazy-load-images) for what is skipped (the LCP
candidate, the first body images, the first iframe, invisible images).

#### --enable-image-dimensions {#--enable-image-dimensions}

- **Syntax:** `--enable-image-dimensions`
- **Default:** `off`

Add width/height to images that have neither (default: off; can change the layout)

This stretches images that your stylesheet sizes in only one direction, and the
optimizer cannot detect that. Check your stylesheet before you switch it on: see
[Image dimensions](#image-dimensions).

#### --no-image-dimensions {#--no-image-dimensions}

- **Syntax:** `--no-image-dimensions`
- **Default:** —

Do not add width/height to images, whatever the config file says

See [Image dimensions](#image-dimensions).

#### --no-lcp-preload {#--no-lcp-preload}

- **Syntax:** `--no-lcp-preload`
- **Default:** —

Disable LCP image preload injection

See [LCP preload](#lcp-preload).

#### --no-preconnect-injection {#--no-preconnect-injection}

- **Syntax:** `--no-preconnect-injection`
- **Default:** —

Disable preconnect hint injection

See [Preconnect injection](#preconnect-injection).

#### --no-async-css {#--no-async-css}

- **Syntax:** `--no-async-css`
- **Default:** —

Disable async CSS loading (keep stylesheets render-blocking and inline no above-the-fold CSS)

Enabled does not mean applied: see [Async CSS](#async-css) for the per-page
conditions deferral requires.

#### --async-css-min-coverage {#--async-css-min-coverage}

- **Syntax:** `--async-css-min-coverage F`
- **Default:** `0.10`

Min critical/total CSS coverage to defer a stylesheet, 0-1 (default: 0.10; 0 disables the gate)

A stylesheet is deferred only when the critical rules cover at least this share
of it; `0` disables the gate. See [Async CSS](#async-css).

#### --async-css-min-deferred-bytes {#--async-css-min-deferred-bytes}

- **Syntax:** `--async-css-min-deferred-bytes N`
- **Default:** `15000`

Sheets below this size always defer regardless of coverage (default: 15000)

Stylesheets below this size defer regardless of coverage. See
[Async CSS](#async-css).

#### --enable-script-deferral {#--enable-script-deferral}

- **Syntax:** `--enable-script-deferral`
- **Default:** `off`

Add defer to scripts that browser analysis saw idle before first paint (default: off; can break scripts that depend on each other)

Needs [`--enable-browser-analysis`](#--enable-browser-analysis). See
[Script deferral](#script-deferral) for what it cannot check.

#### --no-script-deferral {#--no-script-deferral}

- **Syntax:** `--no-script-deferral`
- **Default:** —

Do not add defer to scripts, whatever the config file says

See [Script deferral](#script-deferral).

#### --enable-speculation-rules {#--enable-speculation-rules}

- **Syntax:** `--enable-speculation-rules`
- **Default:** `off`

Enable speculation rules injection (default: off)

#### --no-content-analysis {#--no-content-analysis}

- **Syntax:** `--no-content-analysis`
- **Default:** —

Disable content-aware quality presets

Falls back to the `Unknown` content class for every image. See
[Content analysis](#content-analysis-and-denoising).

#### --no-preserve-c2pa {#--no-preserve-c2pa}

- **Syntax:** `--no-preserve-c2pa`
- **Default:** —

Disable C2PA/Content Credentials provenance preservation (on by default)

#### --c2pa-carry {#--c2pa-carry}

- **Syntax:** `--c2pa-carry`
- **Default:** —

Recompress manifest-bearing PNGs and re-splice C2PA chunks (PNG only; default: off, serve original)

#### --denoise-threshold {#--denoise-threshold}

- **Syntax:** `--denoise-threshold LEVEL`
- **Default:** —

Deprecated and ignored (accepted so existing command lines keep working)

Removed: noisy images are no longer smoothed before encoding. The flag is
still accepted and ignored.

#### --denoise-sigma-spatial {#--denoise-sigma-spatial}

- **Syntax:** `--denoise-sigma-spatial F`
- **Default:** —

Deprecated and ignored

Removed. Still accepted and ignored.

#### --denoise-sigma-range {#--denoise-sigma-range}

- **Syntax:** `--denoise-sigma-range F`
- **Default:** —

Deprecated and ignored

#### --no-quality-verify {#--no-quality-verify}

- **Syntax:** `--no-quality-verify`
- **Default:** —

Disable SSIMULACRA2 quality verification

Skips the SSIMULACRA2 measurement pass entirely, saving CPU at the risk of
inconsistent visual quality.

#### --target-ssimulacra2 {#--target-ssimulacra2}

- **Syntax:** `--target-ssimulacra2 SCORE`
- **Default:** `70`

Target SSIMULACRA2 score 0-100 (default: 70)

Range 0-100. See [SSIMULACRA2 quality tuning](#ssimulacra2-quality-tuning).

#### --ssimulacra2-tolerance {#--ssimulacra2-tolerance}

- **Syntax:** `--ssimulacra2-tolerance F`
- **Default:** `5.0`

Acceptable score deviation (default: 5.0)

Range 0-50; a value outside it makes the worker refuse to start. The band is
asymmetric: `[target - 0.6 * tolerance, target + 1.6 * tolerance]`.
See [SSIMULACRA2 quality tuning](#ssimulacra2-quality-tuning).

#### --no-learned-quality {#--no-learned-quality}

- **Syntax:** `--no-learned-quality`
- **Default:** —

Disable ML quality prediction

Falls back to the heuristic quality calculation for every format. See
[Learned quality prediction](#learned-quality-prediction).

#### --no-learned-quality-jpeg {#--no-learned-quality-jpeg}

- **Syntax:** `--no-learned-quality-jpeg`
- **Default:** —

Disable ML prediction for JPEG

See [Learned quality prediction](#learned-quality-prediction).

#### --no-learned-quality-webp {#--no-learned-quality-webp}

- **Syntax:** `--no-learned-quality-webp`
- **Default:** —

Disable ML prediction for WebP

See [Learned quality prediction](#learned-quality-prediction).

#### --no-learned-quality-avif {#--no-learned-quality-avif}

- **Syntax:** `--no-learned-quality-avif`
- **Default:** —

Disable ML prediction for AVIF

See [Learned quality prediction](#learned-quality-prediction).

#### --savedata-score-reduction {#--savedata-score-reduction}

- **Syntax:** `--savedata-score-reduction F`
- **Default:** `15.0`

Target SSIMULACRA2 reduction for Save-Data (default: 15.0)

SSIMULACRA2 points subtracted from the target for Save-Data variants. Range
0-50; a value outside it makes the worker refuse to start.

#### --gzip-level {#--gzip-level}

- **Syntax:** `--gzip-level N`
- **Default:** `6`

Gzip compression level 1-9 (default: 6, 0=disable)

Range 1-9; `0` disables gzip alternates. See
[Pre-compressed text variants](#pre-compressed-text-variants).

#### --brotli-level {#--brotli-level}

- **Syntax:** `--brotli-level N`
- **Default:** `6`

Brotli compression quality 1-11 (default: 6, 0=disable)

Range 1-11; `0` disables brotli alternates. See
[Pre-compressed text variants](#pre-compressed-text-variants).

#### --no-css-import-flattening {#--no-css-import-flattening}

- **Syntax:** `--no-css-import-flattening`
- **Default:** —

Disable CSS @import flattening

See [CSS import flattening](#css-import-flattening).

#### --mobile-width {#--mobile-width}

- **Syntax:** `--mobile-width PIXELS`
- **Default:** `480`

Mobile viewport resize width (default: 480, 0=disable)

Images wider than the target are downscaled, preserving aspect ratio; images
already smaller are not resized. `0` disables resizing for the
viewport; any other value must be 160-10000. This holds on the command line, in
the config file (`pagespeed.json`) and for `PATCH /v1/config`. See
[Viewport resize widths](#viewport-resize-widths).

#### --tablet-width {#--tablet-width}

- **Syntax:** `--tablet-width PIXELS`
- **Default:** `768`

Tablet viewport resize width (default: 768, 0=disable)

`0` disables resizing for the viewport; any other value must be 160-10000, on
the command line and in the config file. See
[Viewport resize widths](#viewport-resize-widths).

#### --desktop-width {#--desktop-width}

- **Syntax:** `--desktop-width PIXELS`
- **Default:** `0 (no resize)`

Desktop viewport resize width (default: 0=no resize)

The default `0` means desktop images are not resized. `0` is accepted on the
command line and in the config file; any other value must be 160-10000. See
[Viewport resize widths](#viewport-resize-widths).

#### --jpeg-quality {#--jpeg-quality}

- **Syntax:** `--jpeg-quality N`
- **Default:** `85`

JPEG output quality 1-100 (default: 85)

Range 1-100. See [Image quality](#image-quality-flags).

#### --webp-quality {#--webp-quality}

- **Syntax:** `--webp-quality N`
- **Default:** `75`

WebP output quality 0-100 (default: 75)

Range 0-100. See [Image quality](#image-quality-flags).

#### --avif-quality {#--avif-quality}

- **Syntax:** `--avif-quality N`
- **Default:** `60`

AVIF output quality 0-100 (default: 60)

Range 0-100. See [Image quality](#image-quality-flags).

#### --savedata-jpeg-quality {#--savedata-jpeg-quality}

- **Syntax:** `--savedata-jpeg-quality N`
- **Default:** `60`

Save-Data JPEG quality (default: 60)

Used when the request carries `Save-Data: on`. Range 1-100.

#### --savedata-webp-quality {#--savedata-webp-quality}

- **Syntax:** `--savedata-webp-quality N`
- **Default:** `50`

Save-Data WebP quality (default: 50)

Used when the request carries `Save-Data: on`. Range 0-100.

#### --savedata-avif-quality {#--savedata-avif-quality}

- **Syntax:** `--savedata-avif-quality N`
- **Default:** `45`

Save-Data AVIF quality (default: 45)

Used when the request carries `Save-Data: on`. Range 0-100.

#### --max-url-length {#--max-url-length}

- **Syntax:** `--max-url-length BYTES`
- **Default:** `8192`

Max URL length (default: 8192)

Notifications with longer URLs are rejected.

#### --max-html-size {#--max-html-size}

- **Syntax:** `--max-html-size BYTES`
- **Default:** `5242880`

Max HTML size (default: 5242880)

Larger HTML documents are skipped. Above 10 MB, a page with one very large
item (such as an inline script or a `data:` URI) is held in memory several
times while it is processed.

#### --max-css-size {#--max-css-size}

- **Syntax:** `--max-css-size BYTES`
- **Default:** `2097152`

Max CSS size (default: 2097152)

#### --max-js-size {#--max-js-size}

- **Syntax:** `--max-js-size BYTES`
- **Default:** `2097152`

Max JS size (default: 2097152)

#### --max-image-size {#--max-image-size}

- **Syntax:** `--max-image-size BYTES`
- **Default:** `10485760`

Max image size (default: 10485760)

#### --log-level {#--log-level}

- **Syntax:** `--log-level LEVEL`
- **Default:** `info`

Log level: debug|info|warning|error (default: info)

```bash
factory_worker --log-level warning
```

#### --log-format {#--log-format}

- **Syntax:** `--log-format FORMAT`
- **Default:** `text`

Log format: text|json (default: text)

```bash
factory_worker --log-format json
```

`text` is human-readable (`[INFO] message text`); `json` is one object per line
(`{"timestamp":"...","level":"INFO","message":"..."}`) and is the better choice
with log aggregation.

#### --api-socket {#--api-socket}

- **Syntax:** `--api-socket [PATH]`
- **Default:** `off`

Serve the management API over a unix socket, mode 0660 (default: off; a bare --api-socket uses /run/pagespeed-optimizer/api.sock)

The recommended local transport: filesystem permission (group `pagespeed`) is
the credential, the worker binds no TCP port, and no bearer token is asked for
on the socket. See [HTTP management API](#http-management-api).

#### --api-port {#--api-port}

- **Syntax:** `--api-port PORT`
- **Default:** `0 (disabled)`

HTTP management API TCP port (default: 0=disabled)

`0` keeps the TCP API off. `--api-socket` and `--api-port` are mutually
exclusive: the worker serves exactly one transport. See
[HTTP management API](#http-management-api).

#### --api-bind {#--api-bind}

- **Syntax:** `--api-bind ADDRESS`
- **Default:** `127.0.0.1`

API bind address (default: 127.0.0.1)

An IPv4 literal; `localhost`, `::1` and other IPv6 forms are rejected by name.
A non-loopback bind also needs `--api-allow-remote` and a token.

#### --api-allow-remote {#--api-allow-remote}

- **Syntax:** `--api-allow-remote`
- **Default:** —

Permit a non-loopback --api-bind (a token is still required)

Confirms a deliberate non-loopback bind. Remote is never unauthenticated: a
token is still required. See
[One invariant, enforced at startup](#one-invariant-enforced-at-startup).

#### --api-no-auth {#--api-no-auth}

- **Syntax:** `--api-no-auth`
- **Default:** —

Permit a tokenless API on loopback or the unix socket

Confirms a deliberate tokenless API on loopback or the unix socket; the worker
prints a warning banner at startup.

#### --api-token {#--api-token}

- **Syntax:** `--api-token TOKEN`
- **Default:** —

API auth token (or set PAGESPEED_API_TOKEN env var)

Prefer the `PAGESPEED_API_TOKEN` environment variable: anything on the command
line is readable by any local user through `/proc/<pid>/cmdline`. Package
installs generate a token into `/etc/pagespeed-optimizer/daemon.env`.

#### --api-read-open {#--api-read-open}

- **Syntax:** `--api-read-open`
- **Default:** —

Allow unauthenticated access to the allow-listed GET routes and the stats/events streams (public console reads; the log stays token-only)

Opens an explicit allow-list of GET endpoints and WebSocket streams (the
cached-URL inventory, origin hosts, the cooldown table, the live stats and
events streams) without the token; the log endpoint and stream stay token-only.
Query values of URLs stay hidden without the token.
Use it only behind a reverse proxy that does its own authentication.

#### --block-purges {#--block-purges}

- **Syntax:** `--block-purges LIST`
- **Default:** `none`

Purges the management API refuses, even with a valid token: none, all, or a list of method,console,api,whole (default: none). api: every purge and reprocess; whole: only purges of the whole cache. method and console are accepted and do nothing in the worker. The management socket's PURGE and PURGE-ALL keep working

The words are those of the module's `BlockPurges` setting, so one value can be
used in both places. A refused request gets `403` with `Cache-Control: no-store`
and the body
`{"success":false,"error":"purge_blocked","kind":"api","setting":"--block-purges"}`
(`"kind":"whole"` when only purges of the whole cache are refused). This holds
over TCP and over the unix socket. Use
[`PURGE` and `PURGE-ALL`](/docs/worker-configuration/#purge-command) on the
management socket instead; they need `PAGESPEED_PURGE_TOKEN`, and the worker
warns at startup when purges are blocked and no token is set. The setting is
read at startup: restart the worker after changing it.

#### --no-security-headers {#--no-security-headers}

- **Syntax:** `--no-security-headers`
- **Default:** —

Omit security headers on console responses (reverse proxy handles them)

Omit the security headers the worker otherwise adds to console responses, for
deployments where a reverse proxy sets them.

#### --console-dir {#--console-dir}

- **Syntax:** `--console-dir PATH`
- **Default:** —

Web console SPA directory (optional)

Path of the web console's static files. See [the admin console](/docs/admin-console/).

#### --enable-browser-analysis {#--enable-browser-analysis}

- **Syntax:** `--enable-browser-analysis`
- **Default:** `off`

Enable browser-based analysis (default: off)

Chrome (or `chrome-headless-shell`) must be available at `--chrome-binary`. See
[Browser analysis](#browser-analysis) and the
[browser analysis guide](/docs/browser-analysis/).

#### --browser-sandbox {#--browser-sandbox}

- **Syntax:** `--browser-sandbox MODE`
- **Default:** `require`

Headless Chrome sandbox: require|off (default: require; `require` refuses browser analysis rather than running an unsandboxed browser -- the worker keeps serving)

There is no `auto`. With `require` the worker probes at startup and refuses
browser analysis, rather than running an unsandboxed browser, when the sandbox
is unavailable; the worker keeps serving without it. `off` is a deliberate
opt-out and logs a warning at startup and on every browser start. See
[Headless browser sandbox](#headless-browser-sandbox).

#### --browser-user-data-dir {#--browser-user-data-dir}

- **Syntax:** `--browser-user-data-dir PATH`
- **Default:** `<runtime dir>/chrome`

Chrome profile directory (default: &lt;runtime dir&gt;/chrome)

Chrome profile directory; defaults to a `chrome` directory under the worker's
runtime directory.

#### --chrome-binary {#--chrome-binary}

- **Syntax:** `--chrome-binary PATH`
- **Default:** `/usr/bin/chrome-headless-shell`

Chrome executable path (default: /usr/bin/chrome-headless-shell)

#### --chrome-recycle-interval {#--chrome-recycle-interval}

- **Syntax:** `--chrome-recycle-interval N`
- **Default:** `100`

Pages before Chrome restart (default: 100)

Chrome is restarted after this many pages to bound memory growth. See
[Chrome memory management](#chrome-memory-management).

#### --chrome-page-timeout {#--chrome-page-timeout}

- **Syntax:** `--chrome-page-timeout MS`
- **Default:** `60000`

Per-page CDP timeout (default: 60000)

#### --chrome-max-memory {#--chrome-max-memory}

- **Syntax:** `--chrome-max-memory MB`
- **Default:** `512`

Chrome RSS kill threshold (default: 512)

On Linux the worker watches Chrome's RSS through `/proc` and kills the process
above this threshold; elsewhere only page-count recycling applies.

#### --chrome-startup-timeout {#--chrome-startup-timeout}

- **Syntax:** `--chrome-startup-timeout MS`
- **Default:** `10000`

Chrome startup timeout (default: 10000)

#### --no-browser-critical-css {#--no-browser-critical-css}

- **Syntax:** `--no-browser-critical-css`
- **Default:** —

Disable browser CSS (keep heuristic)

Keeps the heuristic critical-CSS extraction even when browser analysis runs.

#### --no-browser-lazy-loading {#--no-browser-lazy-loading}

- **Syntax:** `--no-browser-lazy-loading`
- **Default:** —

Deprecated and ignored (accepted so existing command lines keep working)

Accepted for compatibility, but it currently has no effect: no optimization
reads this setting.

#### --no-browser-lcp-preload {#--no-browser-lcp-preload}

- **Syntax:** `--no-browser-lcp-preload`
- **Default:** —

Deprecated and ignored

Accepted for compatibility, but it currently has no effect: no optimization
reads this setting.

#### --no-browser-image-sizing {#--no-browser-image-sizing}

- **Syntax:** `--no-browser-image-sizing`
- **Default:** —

Deprecated and ignored

Accepted for compatibility, but it currently has no effect: no optimization
reads this setting.

#### --browser-queue-size {#--browser-queue-size}

- **Syntax:** `--browser-queue-size N`
- **Default:** `1000`

Max pending analysis items (default: 1000)

#### --browser-profile-ttl {#--browser-profile-ttl}

- **Syntax:** `--browser-profile-ttl SEC`
- **Default:** `86400`

Profile expiry in seconds (default: 86400)

Optimization profiles expire after this many seconds and are re-analyzed.

#### --allow-private-urls {#--allow-private-urls}

- **Syntax:** `--allow-private-urls`
- **Default:** —

Deprecated and ignored

This option is deprecated and ignored: page captures are removed, and nothing
else read it. The optimizer still starts with it and prints one warning; remove
it, or `PAGESPEED_ALLOW_PRIVATE_URLS`, from your configuration.

#### --reset-serve-counters {#--reset-serve-counters}

- **Syntax:** `--reset-serve-counters`
- **Default:** —

Reset the serve savings and the other counters of the serve statistics file in the cache directory, then exit. Safe while the worker runs

```bash
sudo -u pagespeed pagespeed-optimizer --reset-serve-counters
```

Run it as the user the service runs as: `pagespeed` in the packages. This is a
one-shot command, not a setting: do not add it to the service's options. It
resets the counters of the serve statistics file and leaves everything else in
the cache directory alone. The counters survive a restart of the worker, and
[`GET /v1/stats`](/docs/http-api/#get-v1stats) says since when they count. Add
`--cache-dir` when yours is not the default.

#### --version {#--version}

- **Syntax:** `--version`
- **Default:** —

Show version and exit

#### --help {#--help}

- **Syntax:** `--help`
- **Default:** —

Show this help

### Windows service {#flags-windows-service}

[`--service`](#--service), [`--log-file`](#--log-file)

#### --service {#--service}

- **Syntax:** `--service`
- **Default:** —
- **Platform:** Windows service only

Run under the Service Control Manager

Runs the worker under the Windows Service Control Manager; used by the IIS
installer's service registration.

#### --log-file {#--log-file}

- **Syntax:** `--log-file PATH`
- **Default:** —
- **Platform:** Windows service only

With --service: append the log to PATH

With `--service`: appends the log to the given file instead of standard error.

### Cache key normalization {#flags-cache-key-normalization}

[`--strip-query-extensions`](#--strip-query-extensions), [`--strip-query-groups`](#--strip-query-groups), [`--strip-query-params`](#--strip-query-params), [`--host-alias`](#--host-alias)

#### --strip-query-extensions {#--strip-query-extensions}

- **Syntax:** `--strip-query-extensions EXT`
- **Default:** —

Comma-separated extensions (e.g., .jpg,.png,.css)

```bash
factory_worker --strip-query-extensions .css,.js,.png,.jpg,.webp
```

Each entry needs its leading dot and is matched against the lowercased
extension of the URL path, so write entries in lowercase. Consolidates cache entries for static assets that differ only by a cache-busting
query string. The whole query string is dropped for every listed extension, on
every site the worker serves, so list an extension only when no site's server
returns different content for it depending on the query string. See
[URL normalization](#url-normalization).

#### --strip-query-groups {#--strip-query-groups}

- **Syntax:** `--strip-query-groups GROUPS`
- **Default:** —

Comma-separated group names (e.g., images,static)

```bash
factory_worker --strip-query-groups static
```

A group stands for a fixed list of extensions (`images`, `static`) and works
exactly like listing them with
[`--strip-query-extensions`](#--strip-query-extensions), on every site the
worker serves. See [URL normalization](#url-normalization).

#### --strip-query-params {#--strip-query-params}

- **Syntax:** `--strip-query-params PARAMS`
- **Default:** —

Comma-separated param names (e.g., utm_source,fbclid)

```bash
factory_worker --strip-query-params utm_source,utm_medium,fbclid
```

Removes only the named parameters and keeps the rest of the query string, on
every site the worker serves. This is the right setting for tracking parameters
such as `utm_source` or `fbclid`: list only parameters that no site's server
uses to choose what it returns. See [URL normalization](#url-normalization).

#### --host-alias {#--host-alias}

- **Syntax:** `--host-alias SRC=DST`
- **Default:** —

Host alias mapping (repeatable)

```bash
factory_worker --host-alias www.example.com=example.com
```

Requests for the source host are treated as the destination host in cache
lookups. Repeatable.

With the same name on both sides it changes no lookup, but it tells the nginx
module in the Docker images which host name belongs to your site. See
[The name of your site](/docs/browser-analysis/#site-name).

### SVG auto-vectorization {#flags-svg-auto-vectorization}

[`--svg-mode`](#--svg-mode), [`--svg-candidacy-threshold`](#--svg-candidacy-threshold), [`--svg-max-pixels`](#--svg-max-pixels), [`--svg-max-paths`](#--svg-max-paths), [`--svg-max-svg-bytes`](#--svg-max-svg-bytes), [`--svg-fidelity-threshold`](#--svg-fidelity-threshold), [`--svg-exclude-lcp`](#--svg-exclude-lcp), [`--svg-timeout-ms`](#--svg-timeout-ms), [`--svg-preset`](#--svg-preset), [`--svg-color-precision`](#--svg-color-precision), [`--svg-filter-speckle`](#--svg-filter-speckle)

#### --svg-mode {#--svg-mode}

- **Syntax:** `--svg-mode MODE`
- **Default:** `detect`

detect, preview, or auto (default: detect)

Start with `detect` to see which images qualify, move to `preview` to inspect
the stored SVGs, then `auto` to serve them. See
[SVG auto-vectorization](#svg-auto-vectorization).

#### --svg-candidacy-threshold {#--svg-candidacy-threshold}

- **Syntax:** `--svg-candidacy-threshold N`
- **Default:** `50`

Score threshold 0-100 (default: 50)

#### --svg-max-pixels {#--svg-max-pixels}

- **Syntax:** `--svg-max-pixels N`
- **Default:** `65536`

Max decoded pixels (default: 65536)

#### --svg-max-paths {#--svg-max-paths}

- **Syntax:** `--svg-max-paths N`
- **Default:** `500`

Max &lt;path&gt; elements (default: 500)

#### --svg-max-svg-bytes {#--svg-max-svg-bytes}

- **Syntax:** `--svg-max-svg-bytes N`
- **Default:** `262144`

Max uncompressed SVG bytes (default: 262144)

#### --svg-fidelity-threshold {#--svg-fidelity-threshold}

- **Syntax:** `--svg-fidelity-threshold F`
- **Default:** `55.0`

SSIMULACRA2 minimum (default: 55.0) [reserved]

Reserved for a later release; accepted but not yet applied.

#### --svg-exclude-lcp {#--svg-exclude-lcp}

- **Syntax:** `--svg-exclude-lcp BOOL`
- **Default:** `true`

Skip LCP images (default: true)

Enabled by default because SVG render cost (path tessellation in the browser)
can regress LCP for hero images. Set it to `false` when your LCP images are
simple graphics that benefit from vectorization. On the command line only `true`
or `1` turn it on; any other value is read as `false`.

#### --svg-timeout-ms {#--svg-timeout-ms}

- **Syntax:** `--svg-timeout-ms N`
- **Default:** `500`

Vectorization timeout (default: 500) [reserved]

Reserved for a later release; accepted but not yet applied.

#### --svg-preset {#--svg-preset}

- **Syntax:** `--svg-preset N`
- **Default:** `1`

0=bw, 1=poster, 2=photo (default: 1) [reserved]

Reserved for a later release; accepted but not yet applied.

#### --svg-color-precision {#--svg-color-precision}

- **Syntax:** `--svg-color-precision N`
- **Default:** `0`

0=adaptive, 1-8=fixed (default: 0)

`0` picks a value from the number of colors in the image.

A fixed value applies to every image: higher values keep similar colors apart,
lower values merge them. `1` acts as `2`, because a real `1` would merge every
color into one. Up to 2.13.0, a fixed value was ignored for most images.

#### --svg-filter-speckle {#--svg-filter-speckle}

- **Syntax:** `--svg-filter-speckle N`
- **Default:** `4`

Min cluster area (default: 4)

### Agent optimize (experimental, off by default) {#flags-agent-optimize-experimental-off-by-default}

[`--agent-optimize`](#--agent-optimize), [`--agent-optimize-paths`](#--agent-optimize-paths), [`--agent-optimize-llms-txt`](#--agent-optimize-llms-txt), [`--agent-optimize-sitemap-url`](#--agent-optimize-sitemap-url), [`--[no-]agent-optimize-respect-ai-directives`](#--no-agent-optimize-respect-ai-directives), [`--agent-optimize-llms-summary-fetch-cap`](#--agent-optimize-llms-summary-fetch-cap), [`--agent-optimize-cache-ttl`](#--agent-optimize-cache-ttl), [`--agent-render-allow-hosts`](#--agent-render-allow-hosts), [`--agent-render-private-origins`](#--agent-render-private-origins)

#### --agent-optimize {#--agent-optimize}

- **Syntax:** `--agent-optimize`
- **Default:** —

Serve a rendered-markdown variant to AI agents (Accept: text/markdown). Behavior may change.

Experimental; behavior may change between releases. See
[Agent optimize](/docs/agent-optimize/).

#### --agent-optimize-paths {#--agent-optimize-paths}

- **Syntax:** `--agent-optimize-paths LIST`
- **Default:** `all`

Comma-separated path prefixes; only sitemap URLs under them are listed in /llms.txt (default: all). Does not limit which pages get the markdown variant

#### --agent-optimize-llms-txt {#--agent-optimize-llms-txt}

- **Syntax:** `--agent-optimize-llms-txt`
- **Default:** —

Publish a synthesized /llms.txt site index (requires --agent-optimize)

#### --agent-optimize-sitemap-url {#--agent-optimize-sitemap-url}

- **Syntax:** `--agent-optimize-sitemap-url PATH`
- **Default:** `/sitemap.xml`

Sitemap to build /llms.txt from, an own-origin path (default: /sitemap.xml)

#### --[no-]agent-optimize-respect-ai-directives {#--no-agent-optimize-respect-ai-directives}

- **Syntax:** `--[no-]agent-optimize-respect-ai-directives`
- **Default:** `on`

Honor robots AI rules (default: on)

#### --agent-optimize-llms-summary-fetch-cap {#--agent-optimize-llms-summary-fetch-cap}

- **Syntax:** `--agent-optimize-llms-summary-fetch-cap N`
- **Default:** `200`

Max summary fetches (default: 200)

#### --agent-optimize-cache-ttl {#--agent-optimize-cache-ttl}

- **Syntax:** `--agent-optimize-cache-ttl SEC`
- **Default:** `86400`

/llms.txt cache TTL (default: 86400)

#### --agent-render-allow-hosts {#--agent-render-allow-hosts}

- **Syntax:** `--agent-render-allow-hosts HOSTS`
- **Default:** `none`

Third-party hosts the agent render may fetch: comma-separated, exact host names (no wildcards), still SSRF-guarded (default: none)

#### --agent-render-private-origins {#--agent-render-private-origins}

- **Syntax:** `--agent-render-private-origins ORIGINS`
- **Default:** `none`

Own origins the agent render may fetch at a loopback or private address: comma-separated scheme://host[:port] or host[:port], no wildcards; repeatable (default: none)

### Web Bot Auth (observe-only, off by default) {#flags-web-bot-auth-observe-only-off-by-default}

[`--web-bot-auth`](#--web-bot-auth), [`--web-bot-auth-key-directory`](#--web-bot-auth-key-directory), [`--web-bot-auth-verified-bots`](#--web-bot-auth-verified-bots), [`--web-bot-auth-public-counter`](#--web-bot-auth-public-counter)

#### --web-bot-auth {#--web-bot-auth}

- **Syntax:** `--web-bot-auth`
- **Default:** —

Classify RFC 9421-signed agent requests (label + counter only; never changes request handling)

Observe-only: labels and counts signed agent requests and never changes request
handling. See [Web Bot Auth](/docs/web-bot-auth/).

#### --web-bot-auth-key-directory {#--web-bot-auth-key-directory}

- **Syntax:** `--web-bot-auth-key-directory URL`
- **Default:** —

https JWKS key-directory URL to warm-fetch periodically (repeatable)

#### --web-bot-auth-verified-bots {#--web-bot-auth-verified-bots}

- **Syntax:** `--web-bot-auth-verified-bots LIST`
- **Default:** —

keyid=name pairs (comma-separated) promoting a verified signature to a named bot; keyid is the keyid the signer sends. With more than one key directory, an unqualified entry applies only to a JWK-thumbprint keyid; otherwise write keyid@host=name (host of the directory URL). For two directories on one host, use thumbprints

#### --web-bot-auth-public-counter {#--web-bot-auth-public-counter}

- **Syntax:** `--web-bot-auth-public-counter MODE`
- **Default:** `off`

opt-in verified-crawl counter (experimental): off | private | public (default: off). Enabling a non-off mode publishes a discoverable marker at /.well-known/webbotauth-counter. The exact doc is gated by a bearer token that nginx reads from PAGESPEED_WEB_BOT_AUTH_COUNTER_TOKEN (set it for nginx, not for the worker), and add env PAGESPEED_WEB_BOT_AUTH_COUNTER_TOKEN; to the main context of nginx.conf so nginx passes it to its worker processes.

### RSL-CAP enforcement (experimental, off by default) {#flags-rsl-cap-enforcement-experimental-off-by-default}

[`--rsl-cap-enforcement`](#--rsl-cap-enforcement), [`--rsl-cap-key-directory`](#--rsl-cap-key-directory), [`--rsl-cap-requested-license`](#--rsl-cap-requested-license), [`--rsl-cap-requested-scope`](#--rsl-cap-requested-scope), [`--rsl-cap-issuer`](#--rsl-cap-issuer)

#### --rsl-cap-enforcement {#--rsl-cap-enforcement}

- **Syntax:** `--rsl-cap-enforcement`
- **Default:** —

Validate Authorization: License capability tokens and answer 401, 402 or pass (status codes only; never settles or meters payment)

Experimental. In the container image, `PAGESPEED_RSL_CAP_ENFORCEMENT=true` sets
this flag. See [RSL-CAP enforcement](/docs/rsl-cap/).

#### --rsl-cap-key-directory {#--rsl-cap-key-directory}

- **Syntax:** `--rsl-cap-key-directory URL`
- **Default:** —

https JWKS key-directory URL of a token issuer to warm-fetch periodically (repeatable)

#### --rsl-cap-requested-license {#--rsl-cap-requested-license}

- **Syntax:** `--rsl-cap-requested-license ID`
- **Default:** —

License id a token must grant (empty: every valid token is refused with 402)

#### --rsl-cap-requested-scope {#--rsl-cap-requested-scope}

- **Syntax:** `--rsl-cap-requested-scope SCOPE`
- **Default:** —

Scope a token must grant (empty: every valid token is refused with 402)

#### --rsl-cap-issuer {#--rsl-cap-issuer}

- **Syntax:** `--rsl-cap-issuer ISSUER`
- **Default:** —

Accept tokens from this issuer only; others are rejected as an unknown issuer (401). Empty: any issuer in the key directories. With more than one key directory, write ISSUER@host (host of that issuer's key directory URL); an unqualified pin, or a host that serves more than one of the directories, accepts no token

<!-- generated:end worker-flags -->

## Proactive variant generation

When the worker receives an image notification, it can generate multiple
variants from a single decode pass. This avoids decoding the same image
repeatedly for different client types. Each dimension can be independently
enabled or disabled:
[`--proactive-image-variants`](#--proactive-image-variants),
[`--no-proactive-viewport-variants`](#--no-proactive-viewport-variants),
[`--no-proactive-savedata-variants`](#--no-proactive-savedata-variants) and
[`--no-proactive-density-variants`](#--no-proactive-density-variants).

Save-Data variants use lower compression quality to reduce bandwidth:

| Format | Normal quality | Save-Data quality |
| ------ | -------------- | ----------------- |
| JPEG   | 85             | 60                |
| WebP   | 75             | 50                |
| AVIF   | 60             | 45                |

These quality levels can be overridden at runtime with the
[image quality flags](#image-quality-flags).

### Variant matrix

With all proactive flags enabled, a single image notification can produce up to:

- 3 formats (WebP, AVIF, optimized original)
- 3 viewports (Mobile, Tablet, Desktop)
- 2 Save-Data states (off, on)
- 2 pixel densities (1x, 2x+)

That is up to **37 variants** (36 raster plus 1 SVG for eligible images) from a
single decode pass. In practice, many of these already exist in the cache and
are skipped, so the actual number of new writes is typically much smaller.

### Viewport resize widths

[`--mobile-width`](#--mobile-width), [`--tablet-width`](#--tablet-width) and
[`--desktop-width`](#--desktop-width) set the target width for viewport-based
image resizing. Images wider than the target are downscaled (preserving aspect
ratio). Images already smaller than the target are not resized. Each flag, and
each key in the config file (`pagespeed.json` or `PATCH /v1/config`), accepts `0`,
which turns resizing off for that viewport class, or a value from 160 to 10000.

```bash
factory_worker --mobile-width 480 --tablet-width 768
```

## URL normalization

[`--strip-query-extensions`](#--strip-query-extensions),
[`--strip-query-groups`](#--strip-query-groups),
[`--strip-query-params`](#--strip-query-params) and
[`--host-alias`](#--host-alias) normalize the cache key: query strings that only
bust caches and host aliases that serve the same content collapse onto one
cache entry.

The query-string settings apply to every site the worker serves, not to one
site, and requests whose URLs differ only in what a setting removes share one
cache entry. Choose them with that in mind:

- Prefer [`--strip-query-params`](#--strip-query-params) for tracking
  parameters (`utm_source`, `utm_medium`, `fbclid`): it removes only the
  parameters you name.
- Use [`--strip-query-extensions`](#--strip-query-extensions) or
  [`--strip-query-groups`](#--strip-query-groups) only for file types whose
  query strings are cache-busters on every site the worker serves, such as a
  version number after a stylesheet or image URL.
- Leave out any parameter or file type for which a site's server returns
  different content depending on the query string, such as a theme, language or
  size parameter.

All three settings are empty by default: nothing is removed until you list it.

## Image quality {#image-quality-flags}

[`--jpeg-quality`](#--jpeg-quality), [`--webp-quality`](#--webp-quality) and
[`--avif-quality`](#--avif-quality) override the default encoding quality at
runtime for all image transcoding the worker performs;
[`--savedata-jpeg-quality`](#--savedata-jpeg-quality),
[`--savedata-webp-quality`](#--savedata-webp-quality) and
[`--savedata-avif-quality`](#--savedata-avif-quality) are used when the request
includes `Save-Data: on`.

```bash
factory_worker --cache-path /data/cache.vol \
  --jpeg-quality 80 --webp-quality 70 --avif-quality 55 \
  --savedata-jpeg-quality 55 --savedata-webp-quality 40 --savedata-avif-quality 40
```

## Learned quality prediction

Per-format ML models predict the optimal encoder quality parameter for a target
SSIMULACRA2 score. The models are trained LightGBM decision trees compiled to C
at build time — zero runtime dependencies, ~5 microsecond inference per format.

When enabled, the worker extracts 17 image features (edge density, noise level,
color entropy, spatial frequency, luminance, etc.) from the decoded pixels and
predicts the encoder quality that hits the configured `target_ssimulacra2` score.
SSIMULACRA2 verification still runs as a safety net: if the predicted quality
produces a score outside the tolerance band, the worker re-encodes.

When disabled ([`--no-learned-quality`](#--no-learned-quality), or per format
with [`--no-learned-quality-jpeg`](#--no-learned-quality-jpeg),
[`--no-learned-quality-webp`](#--no-learned-quality-webp) and
[`--no-learned-quality-avif`](#--no-learned-quality-avif)) or when a model
returns an invalid prediction, the worker falls back to the existing heuristic
quality calculation based on content class and base quality. [`--savedata-score-reduction`](#--savedata-score-reduction)
sets how many SSIMULACRA2 points Save-Data variants give up.

```bash
# Disable learned quality for AVIF only, keep JPEG and WebP
factory_worker --cache-path /data/cache.vol --no-learned-quality-avif

# Disable all learned quality, fall back to heuristic
factory_worker --cache-path /data/cache.vol --no-learned-quality
```

## SSIMULACRA2 quality tuning

The worker uses SSIMULACRA2 perceptual quality scoring to verify that encoded
images meet a target visual quality. [`--target-ssimulacra2`](#--target-ssimulacra2)
sets the target score and [`--ssimulacra2-tolerance`](#--ssimulacra2-tolerance)
the band around it.

When verification is enabled (the default), the worker encodes at the predicted
or configured quality level, then measures the actual SSIMULACRA2 score. If the
score falls outside the asymmetric tolerance band
`[target - 0.6*tolerance, target + 1.6*tolerance]`, the worker re-encodes with
adjusted quality.

Disabling verification ([`--no-quality-verify`](#--no-quality-verify)) skips the
SSIMULACRA2 measurement pass entirely, reducing CPU cost at the risk of
inconsistent visual quality.

## Content analysis {#content-analysis-and-denoising}

The worker classifies image content (photo, screenshot, illustration, noisy) and
applies content-aware encoding presets. Images are not smoothed before
encoding. The flag is [`--no-content-analysis`](#--no-content-analysis); the
`--denoise-*` flags are deprecated and ignored.

Content analysis is fast (runs on the already-decoded pixel buffer) and feeds
into the learned quality model. Disabling it
falls back to the `Unknown` content class for all images.

## HTML transforms {#html-optimization-flags}

Most HTML transforms are on by default and switched off individually with
[`--no-lazy-load-images`](#--no-lazy-load-images),
[`--no-lcp-preload`](#--no-lcp-preload),
[`--no-preconnect-injection`](#--no-preconnect-injection),
[`--no-async-css`](#--no-async-css) and
[`--no-css-import-flattening`](#--no-css-import-flattening).
[`--enable-speculation-rules`](#--enable-speculation-rules) switches on
speculation rules, which are off by default.

Two transforms that can break pages are off by default since 2.14.0 and need a setting to
switch them on: [image dimensions](#image-dimensions) and
[script deferral](#script-deferral). Both have a flag, an environment variable
for the container images, and a key in `pagespeed.json`:

| Transform        | Flag                                                         | Container variable                        | Key in `pagespeed.json`          |
| ---------------- | ------------------------------------------------------------ | ----------------------------------------- | -------------------------------- |
| Image dimensions | [`--enable-image-dimensions`](#--enable-image-dimensions) | `PAGESPEED_ENABLE_IMAGE_DIMENSIONS=true` | `"enable_image_dimensions": true` |
| Script deferral  | [`--enable-script-deferral`](#--enable-script-deferral)   | `PAGESPEED_ENABLE_SCRIPT_DEFERRAL=true`  | `"enable_script_deferral": true`  |

The keys also work in `PATCH /v1/config`, and the web console has a switch for
each, which asks for confirmation. When the optimizer starts, a flag, or a
variable set to `true`, wins over the key in `pagespeed.json`. A variable set to
`false` does nothing.

**The former names.** `disable_image_dimensions` and `disable_script_deferral`
are still accepted and keep their meaning: `true` switches the transform off,
and `false` in a file you wrote, or in a `PATCH`, switches it on. When a file
has both names, the `enable_...` name wins. There is one exception. Earlier
releases wrote every setting to `pagespeed.json` as soon as one was changed in
the web console or through the API, so `false` stands in those files without
anyone having chosen it. The optimizer recognizes such a file, also when you
removed a line or two from it. It ignores `false` there and logs a warning; use
the `enable_...` name to switch the transform on.

**After you switch one of them off**, purge the cache. Pages stored while it was
on keep the added attributes until they are optimized again.

Lazy loading skips the LCP candidate image (which gets `fetchpriority="high"`
instead), the first 3 body images when an LCP candidate is identified, and the
first iframe in the document body (typically an above-the-fold video or media
embed). Invisible images — 1x1 tracking pixels, `hidden` or `display:none`
elements — are left untouched entirely: never promoted, never lazy-loaded.

LCP preload injects a `<link rel="preload" as="image" fetchpriority="high">`
tag in the `<head>` and writes the URL to the Early Hints cache sentinel, so
nginx can emit `103 Early Hints` or `Link` response headers on subsequent
requests.

Preconnect injection detects third-party origins from external resources in the
HTML and writes `preconnect:` hints to the Early Hints sentinel. The hint
carries `crossorigin` exactly when the resource that motivated it is fetched in
CORS mode (fonts, `crossorigin`-marked resources, ES modules), so the warmed
connection is the one the browser actually reuses.

Async CSS loading makes render-blocking `<link rel="stylesheet">` tags
non-blocking. Each link is switched to `rel="preload" as="style"` so it
downloads at normal priority without blocking first paint; a small same-origin
loader script turns it back into a stylesheet, with its original media, once
the sheet has loaded. Because it is a standard preload, the deferred stylesheet
is also announced in early hints. The loader is served at a content-hashed path under
`/pagespeed_static/` (for example `/pagespeed_static/async_css.<hash>.js`; the
hash changes whenever the loader script changes, so the front-end serves it with
an immutable, year-long cache and a loader update lands as a fresh URL). It is
referenced with an external `<script defer src>`, not an inline `onload`
handler, so it works under a strict `script-src 'self'` Content-Security-Policy.
A `<noscript>` copy
preserves the stylesheet for clients without JavaScript. The inlined critical CSS
renders the page above the fold while the full sheet loads.

Because a stylesheet deferred behind an above-the-fold block that does not
actually cover the fold would flash unstyled content, this transform activates
only for a page whose above-the-fold appearance has been confirmed unchanged
with the stylesheet deferred, and only while that page still serves the exact
stylesheet the confirmation was made against — publish new styles and the check
runs again before deferral resumes. Everywhere the confirmation does not apply,
including a page whose browser analysis has not completed, the stylesheet stays
render-blocking and no above-the-fold CSS is inlined next to it. Disable the
transform entirely with `--no-async-css`.

A page whose Content-Security-Policy (response header or `<meta>` tag) would
block the loader keeps its stylesheets render-blocking, and no above-the-fold
CSS is inlined there. That is the case when `script-src` allows neither
`'self'` nor the site's own host, or uses `'strict-dynamic'`. A source with a
path (`https://www.example.com/js/`) does not count as allowing the loader. A
policy that a proxy adds after the optimizer's front end is not visible to it:
turn async CSS off (`--no-async-css`) if such a policy blocks the loader.

When you switch it on, script deferral adds the `defer` attribute to `<script src="...">` tags that
browser script analysis has identified as safe to defer. Scripts already marked
with `async`, `defer`, or `type="module"` are left unchanged. The worker uses
path-boundary suffix matching to map analysis results to script URLs across
pages.

### Font preload (experimental) {#font-preload}

Font preload is experimental and off by default, and has no flag. Turn it on
with `"enable_font_preload": true` in `pagespeed.json` or through
`PATCH /v1/config`. The setting takes effect without a restart. It needs
browser analysis
([`--enable-browser-analysis`](#--enable-browser-analysis)). While it is off,
browser analysis does not measure fonts, so a page analyzed then gets font
preloads only after its next analysis.

For each viewport (mobile, tablet, desktop), browser analysis records the web
fonts that visible text above the fold is set in, as the browser requested
them while it rendered the page. The worker then adds at most two
`<link rel="preload" as="font" type="font/woff2" crossorigin>` tags to the
page, before its first stylesheet. A font is preloaded only when all of these
hold:

- It is a WOFF2 font on the page's own origin.
- It is named in an `@font-face` rule of the page's current stylesheets,
  and those stylesheets were all available to the worker.
- The page has text in the font's `unicode-range`.
- The page's Content-Security-Policy allows it (`font-src`, else
  `default-src`, with no `sandbox` that leaves out `allow-same-origin`), and
  the page's response headers were recorded, so a CSP header cannot be
  missed.
- The preload can name the font in the same form the stylesheet does. A
  root-relative `src` gets a root-relative preload, so it resolves against
  whichever host (including a host alias) serves the page. This needs a
  page without `<base href>` whose stylesheets are linked by relative or
  root-relative URLs; otherwise such a font is not preloaded. An absolute
  `src` gets the same absolute URL.
- The page does not preload it already.

Preloads the page already has for fonts count toward the limit of two. A page
with two or more of its own adds none.

A page already optimized keeps its font preloads until it is processed again,
after the option is turned off or the stylesheet changes. Until then a
visitor may fetch at most two fonts the page no longer uses.

Browser analysis reads fonts from the stylesheets the worker gathers for the
page. Fonts that only stylesheets loaded by scripts declare, `@font-face`
rules in a page's own `<style>` elements, and text in pseudo-elements are not
measured. Text is matched as written, without `text-transform`: where a
`unicode-range` subset is needed only for transformed text, the preload can
name a font the browser does not use. Such a preload only costs a download;
it does not change how the page renders.

## Transforms

Per-transform reference. Each entry names the optimizer worker's control
surface and the matching module filter(s), so operators coming from a
filter-based configuration can find the new knob and `/analyze` filter chips
can deep-link to a specific transform.

Toggleable transforms are on by default and expose a `factory_worker
--no-<name>` flag, except those marked "Off by default", which have an
`--enable-<name>` flag. Always-on transforms run from the master switch
(`pagespeed on;`) and cannot be turned off individually; the only way to
suppress them is the coarse `--disable-html` / `--disable-css` /
`--disable-js` / `--disable-image` family or per-location `pagespeed off;`.

### Image pipeline {#image-pipeline}

Decodes source images, applies content-aware quality, and
re-encodes to modern formats (WebP, AVIF). Emits viewport, density, and
Save-Data variants. Metadata (EXIF, ICC profiles other than sRGB) is
stripped. Always-on baseline under `pagespeed on;`; there is no
per-transform off switch. Use `--disable-image` to skip the image pipeline
entirely, or [`pagespeed_disallow`](#pagespeed_disallow) to exclude
specific URL patterns. The proactive variant family is tuned via the
[Proactive Variant Generation](#proactive-variant-generation) flags.
(module equivalent: `rewrite_images`, `convert_jpeg_to_webp`,
`convert_to_webp_lossless`, `recompress_jpeg`, `recompress_png`,
`recompress_webp`, `resize_images`, `resize_rendered_image_dimensions`,
`responsive_images`, `jpeg_subsampling`, `strip_image_meta_data`.)

### Image dimensions {#image-dimensions}

Adds `width` and `height` attributes to `<img>` tags that are missing
them, reserving layout space before the image loads and improving CLS.
Dimensions are read from the headers of the cached image file, for JPEG, PNG, GIF
and WebP images.
(module equivalent: `insert_image_dimensions`.)

Off by default. Switch it on with
[`--enable-image-dimensions`](#--enable-image-dimensions) or one of the
[other ways](#html-optimization-flags). In the ASP.NET Core package it is
[`EnableImageDimensions`](/docs/aspnet-configuration/#html-processing-pagespeedhtml).

:::warning[No effect with the optimizer nginx module and ASP.NET Core]
With versions 2.10.0 through 2.14.0 of that module, also in the Docker images and
the Helm chart, this adds nothing to images that go through the module. In 2.14.0 of
the ASP.NET Core package, `EnableImageDimensions` adds nothing either. Put `width` and
`height` in the page yourself.
:::

It is off because the attributes also set the size of an image that your
stylesheet sizes in only one direction, and the image is stretched. The
optimizer does not check your stylesheet for this. Before you switch it on,
give every rule that sizes images in one direction the other one too:

- a rule with only a width (`width: 300px`, `max-width: 100%`) needs
  `height: auto`. One `img { height: auto; }` covers these rules
- a rule with only a height (`height: 60px`, `max-height: 4em`) needs
  `width: auto`, in that rule itself

Then look at pages with logos, and with images in narrow columns.

The size always comes from the image file. These images are left alone:

- an image that already has a `width` or a `height`
- an image with a `style` attribute
- an image with `srcset` or `sizes`, and the image inside a `<picture>`
- a placeholder of a lazy-loading script: an image with a lazy-loading data
  attribute, a file named like `blank.gif` or `spacer.png`, or a file of 1x1
  pixel

It cannot see that a script puts another file in the `src` later, as in some
image galleries: the image then keeps the proportions of the first file.

### Lazy load images {#lazy-load-images}

Adds `loading="lazy"` to images and iframes that are below the
predicted fold. The LCP candidate is excluded (it gets
`fetchpriority="high"` instead), the first three body images are
skipped when an LCP candidate is identified, and the first iframe in
the document body is skipped, to avoid demoting above-the-fold
content. Invisible images (1x1 tracking pixels, hidden elements) are
never promoted and never lazy-loaded. Toggleable via
[`--no-lazy-load-images`](#--no-lazy-load-images). (module equivalent:
`lazyload_images`.)

### LCP preload {#lcp-preload}

Injects `<link rel="preload" as="image" fetchpriority="high">` in
`<head>` for the predicted LCP image and writes the URL to the Early
Hints cache sentinel, so nginx can emit `103 Early Hints` or `Link`
response headers on subsequent requests. Toggleable via
[`--no-lcp-preload`](#--no-lcp-preload). (The nearest module filter is
`prioritize_critical_images`, which raises the image's fetch priority but
does not preload it.)

### Preconnect injection {#preconnect-injection}

Detects third-party origins referenced from external resources in the
HTML and writes `preconnect:` hints to the Early Hints sentinel, so
browsers can open TCP and TLS connections in parallel with the HTML
download. The hint carries `crossorigin` when the motivating resource
fetches in CORS mode (fonts, `crossorigin`-marked resources, ES
modules), matching the connection pool the browser will reuse.
Toggleable via
[`--no-preconnect-injection`](#--no-preconnect-injection). (module
equivalent: `insert_dns_prefetch`.)

### Critical CSS {#critical-css}

Extracts the CSS rules used by above-the-fold content and inlines them
in a `<style>` tag in `<head>`, so the browser can render the visible
viewport without waiting for external stylesheets. In the Docker and Helm
reverse proxy it needs
[browser analysis](#browser-analysis), which is off by default: the critical
set comes from the CSS Coverage API at three viewport sizes, and the block is
used together with [async CSS](#async-css) so the remaining stylesheets stop
blocking render. Without browser analysis a heuristic computes the critical
set from cached stylesheet structure, but the stylesheets stay
render-blocking and the `<style>` block is usually left out. The ASP.NET Core
middleware works differently: it adds the heuristic block
[by default](/docs/aspnet-configuration/#html-processing-pagespeedhtml), and the stylesheets stay
render-blocking unless you turn on `EnableAsyncCss`. (module
equivalent: `prioritize_critical_css`.)

Browser analysis looks only at pages with a lifetime above zero, stated by
the site or set with [`pagespeed_html_max_age`](#pagespeed_html_max_age) or
[`HtmlMaxAgeSeconds`](/docs/aspnet-configuration/).

:::caution[Critical-CSS inlining can break dark mode]
Critical-CSS extraction analyses the page in its rendered state at extraction
time. That render happens without a `.dark` class on `<html>` (or whatever
toggles your dark theme), so the extractor never sees the `.dark` / `dark:`
selectors and never inlines them as critical CSS. Any dark-mode style on an
above-the-fold element then flashes the light value (or a missing element)
until the full stylesheet finishes loading. The fix is to add an inline
dark-mode override in the page `<head>` — a small `<style>` block that
hard-sets the dark values for critical-render-path elements, for example:

```html
<style>
  html.dark {
    background: #0c0a09;
  }
</style>
```

Add one override per dark-mode utility that lands on a critical element
(background, header/nav colors, logo `dark:hidden`/`dark:block` swaps, card
backgrounds). This is required whenever you ship both critical-CSS inlining and
a class-based dark theme.
:::

### Async CSS {#async-css}

Makes render-blocking `<link rel="stylesheet">` tags non-blocking by switching
each to `rel="preload" as="style"` and turning it back into a stylesheet, with
its real media, once it loads — driven by a
CSP-safe external loader served at a content-hashed path under
`/pagespeed_static/` (for example `/pagespeed_static/async_css.<hash>.js`, no
inline `onload` handler, so it works under `script-src 'self'`). A `<noscript>`
fallback preserves the stylesheet for clients without JavaScript. The inlined
critical CSS paints above the fold while the full sheet loads. Activates only
for a page whose above-the-fold appearance has been confirmed unchanged with the
stylesheet deferred, against the stylesheet it is currently serving; otherwise
the stylesheet stays render-blocking and the above-the-fold CSS is usually
not inlined. Toggleable via
[`--no-async-css`](#--no-async-css); the coverage gate is tuned with
[`--async-css-min-coverage`](#--async-css-min-coverage) and
[`--async-css-min-deferred-bytes`](#--async-css-min-deferred-bytes). (module
equivalent: `move_css_to_head`, `move_css_above_scripts`.)

### CSS import flattening {#css-import-flattening}

Inlines `@import` chains so the browser does not have to discover and
fetch each stylesheet sequentially. Flattening happens during CSS
processing and the resulting stylesheet is cached and served as a
single resource. Toggleable via
[`--no-css-import-flattening`](#--no-css-import-flattening). (module
equivalent: `flatten_css_imports`.)

### Script deferral {#script-deferral}

Adds the `defer` attribute to `<script src="...">` tags that script
coverage analysis has identified as safe to defer, so they execute
after HTML parsing instead of blocking it. Scripts already marked
`async`, `defer`, or `type="module"` are left unchanged. Runs as part of
HTML optimization when [browser analysis](#browser-analysis) has produced a
script profile. (module equivalent: `defer_javascript`.)

Off by default. Switch it on with
[`--enable-script-deferral`](#--enable-script-deferral) or one of the
[other ways](#html-optimization-flags). It needs
[browser analysis](#browser-analysis) as well.

It is off because a deferred script runs later than it did, and code that
counts on the earlier moment breaks. The optimizer therefore defers a script
only when no script after it still runs while the page loads, and when no script
before it was deferred by the page itself. It defers nothing at all on a page
that has:

- a script with `async`, which can run at any moment and may use the deferred
  one. Many analytics and tag manager snippets are such scripts
- an inline event handler (`onclick="..."`, `onload="..."`) or a `javascript:`
  link

It also leaves a script alone when the file appears to call `document.write`,
under any name. In practice this means that few pages get a `defer`.

It cannot see a script that another script adds to the page, so test your pages
before you switch it on.

### CSS minification {#css-minification}

Parses CSS and emits a minified form (whitespace and comment removal,
shorthand collapsing where safe). The output is content-hashed and
served via [cache extension](#cache-extension). Always-on under
`pagespeed on;`; use `--disable-css` to skip CSS rewriting entirely.
(module equivalent: `rewrite_css`.)

### JS minification {#js-minification}

Parses JavaScript and emits a minified form (whitespace, identifier
shortening within safe scopes, dead-code removal where statically
provable). The output is content-hashed and served via
[cache extension](#cache-extension). Always-on under `pagespeed on;`;
use `--disable-js` to skip JS rewriting entirely. (module equivalent:
`rewrite_javascript`.)

### Cache extension {#cache-extension}

Rewrites references to static assets (CSS, JS, images, fonts) so they
point at content-hashed URLs the module serves with a long
`Cache-Control: max-age`. Because the URL changes when the byte content
changes, the long TTL is safe: a new deploy invalidates the old URL by
producing a new hash, and there is no need to purge intermediate
caches. Always-on under `pagespeed on;`. The TTL cap is controlled by
[`pagespeed_max_age`](#pagespeed_max_age) and the per-type
`pagespeed_*_max_age` directives. (module equivalent: `extend_cache`,
`extend_cache_css`, `extend_cache_images`, `extend_cache_scripts`,
`extend_cache_pdfs`.)

### HTML caching {#html-caching}

Caches HTML responses in the Cyclone shared-memory cache and serves
them from the memory-mapped file on a cache `HIT`. This masks
slow origin TTFB on repeat visits. The first request to a URL still
hits origin, and the origin's `Cache-Control` headers decide whether
HTML is eligible. `no-store` is always respected (the response
is not cached at all). For origins that send no `Cache-Control` on
HTML, [`pagespeed_html_max_age N;`](#pagespeed_html_max_age) sets the
lifetime; for origins that do send `Cache-Control: public,
max-age=N`, HTML caching honours the origin's max-age (capped by
[`pagespeed_max_age`](#pagespeed_max_age)).

A request that carries a cookie is served a cached page only when the
origin marked that page `public` or gave it an `s-maxage` above zero.

A request that carries a session cookie, such as the WordPress
(`wordpress_logged_in_*`), WooCommerce (`woocommerce_*`,
`wp_woocommerce_session_*`), PHP (`PHPSESSID`), Java (`JSESSIONID`) or
ASP.NET session cookies, is never served a cached page and goes to the
origin, so signed-in visitors and shoppers see their own page. Analytics
cookies such as `_ga` or `_fbp` are not session cookies: a request carrying
only those is still served a page marked `public` or `s-maxage`.

A page from the cache is sent with the `max-age` of its lifetime: the one the
origin sent, or `pagespeed_html_max_age`. Browsers and CDNs can reuse it for that
time without asking your server, so choose a value you can accept for a page that
has changed. A page without a lifetime is stored only when it has an `ETag` or
`Last-Modified`. The module then asks the origin at every visit and sends the
page with `no-cache`, so browsers and CDNs revalidate it on every navigation.
When the client's copy still matches, nginx answers with `304 Not Modified`. The
nginx module serves the cached page; the optimizer worker writes the optimized
version into the cache.

## Browser analysis

Browser analysis uses headless Chrome to generate per-template optimization
profiles. It replaces heuristic-based critical CSS extraction with
browser-validated results from the CSS Coverage API, and produces accurate
above-the-fold detection, LCP identification, and image dimension data.

Browser analysis is disabled by default. Enable it with
[`--enable-browser-analysis`](#--enable-browser-analysis). Chrome (or
`chrome-headless-shell`) must be available at the configured
[`--chrome-binary`](#--chrome-binary) path. The `--chrome-*`, `--browser-*` and
`--no-browser-*` flags above are the config-reference summary; the
[Browser Analysis guide](/docs/browser-analysis/) covers the CDP pipeline,
template profiling, and tuning in depth.

### How it works

When browser analysis is enabled, the worker spawns headless Chrome and
communicates over CDP (Chrome DevTools Protocol). For each unique HTML template
(identified by DOM structure hash), the worker:

1. Inlines cached stylesheets into the HTML (so Chrome can compute real CSS coverage)
2. Runs CSS Coverage API at three viewport sizes (Mobile 375x667, Tablet 768x1024, Desktop 1440x900)
3. Extracts above-the-fold detection, LCP candidates, and rendered image dimensions
4. Stores the result as an optimization profile in the cache

Subsequent HTML processing for pages matching the same template structure uses
the cached profile instead of heuristics. Profiles expire after
[`--browser-profile-ttl`](#--browser-profile-ttl) seconds.

### Chrome memory management

Chrome is recycled after [`--chrome-recycle-interval`](#--chrome-recycle-interval)
pages to prevent memory growth. On Linux, the worker monitors Chrome's RSS via
`/proc/pid/status` and kills the process if it exceeds
[`--chrome-max-memory`](#--chrome-max-memory) MB. On other platforms, RSS
monitoring is not available and only page-count recycling applies.

### Fallback behavior

All browser analysis failures fall back to the heuristic path. If Chrome fails
to start, crashes, or times out, the worker logs the error and continues with
heuristic-based optimization. Browser analysis is strictly additive -- it never
blocks or degrades the base optimization pipeline.

```bash
# Enable browser analysis with a custom Chrome path
factory_worker --cache-path /data/cache.vol \
  --enable-browser-analysis \
  --chrome-binary /usr/bin/chromium \
  --chrome-max-memory 768 \
  --chrome-page-timeout 30000
```

## HTTP management API

The worker embeds an HTTP/1.1 server for programmatic access and the web console.
It is **off** until you enable a transport: [`--api-socket`](#--api-socket) (the
recommended local transport) or [`--api-port`](#--api-port) with
[`--api-bind`](#--api-bind). [`--api-token`](#--api-token),
[`--api-allow-remote`](#--api-allow-remote), [`--api-no-auth`](#--api-no-auth)
and [`--api-read-open`](#--api-read-open) set the authentication posture;
[`--console-dir`](#--console-dir) serves the web console from the same server.

### One invariant, enforced at startup

**Remote is never unauthenticated, and unauthenticated is never remote.** The
worker checks this while parsing its configuration and refuses to start on any
combination that breaks it — with a message naming the flag that would make the
requested posture legal.

| Transport        | Token   | Extra flag           | Result                             |
| ---------------- | ------- | -------------------- | ---------------------------------- |
| unix socket      | either  | —                    | normal — no token is asked for     |
| TCP loopback     | present | —                    | normal                             |
| TCP loopback     | absent  | `--api-no-auth`      | allowed, WARNING banner at startup |
| TCP loopback     | absent  | —                    | **refuses to start**               |
| TCP non-loopback | present | `--api-allow-remote` | allowed, WARNING banner            |
| TCP non-loopback | present | —                    | **refuses to start**               |
| TCP non-loopback | absent  | any                  | **refuses to start**               |

Two more refusals, both at startup: `--api-socket` and `--api-port` together
(the worker serves exactly one transport), and an `--api-bind` that is not an
IPv4 literal — the API binds IPv4 only, so `localhost`, `::1` and other IPv6
forms are rejected by name rather than left to fail the bind later.

With a token configured, every endpoint except `/v1/health` requires an
`Authorization: Bearer <token>` header. `--api-read-open` opens an explicit
allow-list of GET requests and WebSocket streams while keeping mutating
operations behind the token — useful for a public demo dashboard. It is an
explicit choice: an absent token no longer opens reads for you, and nor does
a GET route added in a later release unless it is deliberately added to the
allow-list. Concretely, read-open makes the cached-URL inventory, the origin
hosts behind it, the cooldown table, and the live stats/events streams
readable without the token. The one exception is the optimizer log: `GET
/v1/logs` and the `/v1/ws/logs` stream still require the token — the stream
takes it as its first message, since a WebSocket handshake carries no header
a browser could set. Because read-open still exposes real operational data,
recommend it only behind a reverse proxy that does its own authentication,
not directly on the open internet.

### The unix socket is the recommended local transport

`--api-socket` serves the same HTTP API over
`/run/pagespeed-optimizer/api.sock`, mode 0660 `pagespeed:pagespeed`. Filesystem
permission is the credential for local peers, so nothing has to be provisioned
to your web server and nothing has to be rotated — and the worker binds no TCP
port at all, so "listens on localhost only" is something `ss -ltn` can prove.

**A connection accepted on that socket is an authenticated peer.** Reaching it
means already being in group `pagespeed` — the same boundary that governs the
cache volume — so the worker asks for no bearer token on top, including for
cache purge. A token configured alongside it (the packaged installer always
provisions one, for the TCP case) changes nothing here. That removal is the
entire reason to prefer the socket over `127.0.0.1` plus a token.

```bash
# Local: no port, no credential to distribute.
factory_worker --cache-dir /var/cache/pagespeed-optimizer/v4 \
  --api-socket \
  --console-dir /opt/pagespeed/console

# Remote, deliberately: both flags AND a token, or it will not start.
PAGESPEED_API_TOKEN="$(cat /run/secrets/api-token)" \
factory_worker --cache-dir /var/cache/pagespeed-optimizer/v4 \
  --api-port 9880 --api-bind 0.0.0.0 --api-allow-remote \
  --console-dir /opt/pagespeed/console
```

Prefer `PAGESPEED_API_TOKEN` over `--api-token`: anything on the command line is
readable by any local user through `/proc/<pid>/cmdline`. Package installs
generate a token into `/etc/pagespeed-optimizer/daemon.env` (mode 0640
`root:pagespeed`) for you, along with `PAGESPEED_PURGE_TOKEN` for cache
invalidation over the management socket.

The worker also reads these environment variables.

| Variable | Effect |
| -------- | ------ |
| `PAGESPEED_API_TOKEN` | The management API token. Surrounding whitespace is trimmed. A token shorter than 16 characters is treated as unset and the worker prints an error, so a TCP API bound to a loopback address then refuses to start unless `--api-no-auth` is set. A non-loopback bind with no token refuses to start even with `--api-no-auth`. |
| `PAGESPEED_API_SOCKET` | `0`, `false`, `off` or `no` keeps the API socket off. `1`, `true` or `default` uses the packaged path. Any other value is taken as the socket path. |
| `PAGESPEED_API_ALLOW_REMOTE`, `PAGESPEED_API_NO_AUTH`, `PAGESPEED_API_READ_OPEN` | Same as `--api-allow-remote`, `--api-no-auth` and `--api-read-open`. Only the exact value `true` enables them. |
| `PAGESPEED_SECURITY_HEADERS` | The exact value `false` acts like `--no-security-headers`: it omits the security headers on web console responses. |

## Headless browser sandbox

Browser analysis runs headless Chrome over untrusted page content, so Chrome's
own sandbox must be on. Chrome's namespace sandbox needs an unprivileged user
namespace and a non-root user; [`--browser-sandbox`](#--browser-sandbox) decides
what happens when it cannot have one.

| Value               | Behaviour                                                                                                                                                                                                                                                                        |
| ------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `require` (default) | The worker probes at startup. If the sandbox is available, Chrome runs sandboxed. If it is not, **browser analysis refuses to start**, logs one message naming the cause and the remedy, and the worker keeps serving without it. It never falls back to an unsandboxed browser. |
| `off`               | Deliberate opt-out. Chrome runs unsandboxed, a warning is logged at startup and on every browser start.                                                                                                                                                                          |

There is no `auto`. `GET /v1/health` reports the resolved state as
`browser_sandbox`: `"on"`, `"unavailable"`, `"off"` or `"disabled"` — so a
monitoring check can see an unsandboxed browser without reading logs. The
setting is also readable from the environment as `PAGESPEED_BROWSER_SANDBOX`.

The container images start as root for one setup step and then drop the
worker to the unprivileged `pagespeed` user (UID 918) before it starts, so the
non-root requirement is met inside them. What remains is the runtime's seccomp
profile: the default Docker and Kubernetes profiles filter out the namespace
flags Chrome's sandbox needs, so the probe reports `unavailable` until the
container gets a profile that allows them (the Helm chart's
`podSecurityContext` comment has the recipe). Set
`PAGESPEED_BROWSER_SANDBOX=off` only to accept an unsandboxed browser
deliberately.

If the sandbox probe is refused by a kernel syscall filter rather than by the
kernel's user-namespace policy, the message says so, so you can tell "this host
denies user namespaces" from "the syscall filter this service runs under is too
tight for Chrome".

### Syscall filter visibility

`GET /v1/health` and `GET /v1/stats` also report `syscall_filter`, read from
the kernel's view of the running process:

| Value        | Meaning                                                         |
| ------------ | --------------------------------------------------------------- |
| `"filtered"` | A kernel syscall filter is attached to the worker process.      |
| `"none"`     | No filter is attached.                                          |
| `"unknown"`  | The kernel does not report a filter state this worker can read. |

**`"filtered"` means _a_ kernel syscall filter is attached — not that any
particular hardening profile is in force.** A container runtime's default
seccomp profile counts, so a container started with stock settings reports
`"filtered"` without you configuring anything, and so does a package install on
a host, whose unit attaches a filter even when its allow-list is switched off.
Read the field as "is this process confined at all", not as "is my intended
profile applied".

This is read-only reporting, not a setting: the worker does not install the
filter. On a host the service manager applies whatever the unit specifies,
before the worker starts; in a container the container runtime's profile
applies; started by hand, the worker is unfiltered and says `"none"`. There is
no flag, because a flag naming a control the process does not own would be a
flag that lies.

## Threading and memory {#threading}

[`--num-threads`](#--num-threads) sizes the notification thread pool (the
default follows the CPU limit of the container or cgroup) and
[`--ram-cache-size`](#--ram-cache-size) the RAM cache tier (the default is
64 MB; `0` disables it). The RAM cache uses write-around semantics: writes go
directly to disk, reads populate the RAM cache on miss.
This prevents cross-process staling between nginx and the worker.

When `--num-threads` is not set, the pool size is the number of CPUs the worker
may use, between 2 and 128. That is the smallest of the CPUs the process is
allowed to run on and the CPU limit of its container (for example
`docker run --cpus=12`), so a container limited to 12 CPUs on a larger host
starts 12 threads. The worker logs the chosen size and where it came from at
startup. Setting `--num-threads` explicitly overrides this.

:::next-release{after="2.14.0"}
With a memory limit of 512 MiB or less, the worker starts one thread instead.
:::

On Linux, from 2.14.0, the worker clears the memory it requests before using it,
which costs a little extra time for each stylesheet or script.

Each thread can work on one large image at a time. If the worker has a memory
limit, allow 700 MiB per thread plus 300 MiB, and lower `--num-threads` if that
does not fit. That is enough for most large images. See
[Memory limits](/docs/deployment/#memory-limits).

## Pre-compressed text variants

The worker produces gzip and brotli pre-compressed alternates for all text
resources (HTML, CSS, JS) after optimization. This eliminates dynamic
compression CPU cost on cache HITs -- nginx serves the pre-compressed
alternate directly with the correct `Content-Encoding` header.
[`--gzip-level`](#--gzip-level) and [`--brotli-level`](#--brotli-level) set the
compression levels; `0` disables an encoding.

Bits 6-7 of the capability mask encode the transfer encoding:

| Value | Encoding | Description                |
| ----- | -------- | -------------------------- |
| `00`  | Identity | Uncompressed (fallback)    |
| `01`  | Gzip     | Pre-compressed with gzip   |
| `10`  | Brotli   | Pre-compressed with brotli |
| `11`  | Reserved | Reserved for future use    |

The default capability mask is `0x08` (Desktop, Identity encoding).

Images are always stored with identity encoding (compressed image formats
do not benefit from additional gzip/brotli compression).

```bash
factory_worker --cache-path /data/cache.vol \
  --gzip-level 6 --brotli-level 6
```

## SVG auto-vectorization

Format slot `11` (in the capability mask) is used for SVG auto-vectorization.

When the worker processes an image notification, it evaluates the raster source
for SVG candidacy before running the standard raster transcode loop. Suitable
images (simple graphics, logos, icons) are vectorized using VTracer, a Rust-based
raster-to-SVG engine integrated via FFI. A size gate ensures the resulting SVG
is smaller than the raster original; if it is not, the SVG variant is discarded.

SVG variants are resolution-independent -- a single variant serves all viewport
classes and pixel densities. The worker stores the SVG at a fixed capability mask
(`kSvg`, Desktop, 1x, Save-Data off, Identity encoding) and the cache selector
gives SVG a universal format bonus during alternate selection.

If a browser sends `image/jxl` in the `Accept` header, it maps to Original
format (no special handling). The JXL format slot in the capability mask is
fully repurposed for SVG and is never set from client headers.

### SVG operational modes

The [`--svg-mode`](#--svg-mode) flag controls how far the SVG pipeline runs:

| Mode      | Behavior                                                           |
| --------- | ------------------------------------------------------------------ |
| `detect`  | Evaluate candidacy and log scores. No vectorization. **(default)** |
| `preview` | Evaluate, vectorize, and store SVG. Not served to clients.         |
| `auto`    | Full pipeline: evaluate, vectorize, store, and serve.              |

Start with `detect` to see which images qualify, then move to `preview` for
inspection, and finally `auto` for production serving. The candidacy, size and
output gates are the `--svg-*` flags in the
[SVG auto-vectorization](#flags-svg-auto-vectorization) group of the reference;
all SVG settings are hot-reloadable via `PATCH /v1/config` on the HTTP API.

```bash
# Enable full SVG pipeline with stricter candidacy
factory_worker --cache-path /data/cache.vol \
  --svg-mode auto --svg-candidacy-threshold 65 --svg-max-paths 300
```

## Management socket

The worker exposes a management socket at `{socket_path}.mgmt`. With the default
socket that is `/run/pagespeed-optimizer/notify.sock.mgmt` (package installs);
the Docker image uses `/data/pagespeed.sock.mgmt`. The commands below use the
package path; substitute yours. This socket accepts newline-terminated
text commands and returns a response before closing the connection; the one
exception is a successful `AUTH`, which keeps the connection open for the
`PURGE` or `PURGE-ALL` that follows.

### Connecting to the management socket

```bash
# Using socat
echo "STATS" | socat - UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.mgmt

# Using Python
python3 -c "
import socket
s = socket.socket(socket.AF_UNIX)
s.connect('/run/pagespeed-optimizer/notify.sock.mgmt')
s.sendall(b'STATS\n')
print(s.recv(4096).decode())
s.close()
"
```

### `STATS` command

Returns a JSON object with worker statistics:

```json
{
  "status": "ok",
  "connections": { "active": 2, "max": 128 },
  "notifications": { "received": 1542, "skipped_dedup": 380 },
  "variants": { "written": 986, "proactive": 724 },
  "errors": 3,
  "cache": { "entries": 2048, "size": 134217728 },
  "by_type": {
    "html": { "n": 45, "us": 120000 },
    "css": { "n": 112, "us": 85000 },
    "js": { "n": 98, "us": 72000 },
    "images": { "n": 731, "us": 9500000 }
  },
  "by_format": { "webp": 320, "avif": 280, "jpeg": 85, "png": 46 },
  "timing_us": { "total": 9777000 }
}
```

The `us` fields are cumulative processing time in microseconds. Divide by
the count (`n`) to get the average processing time per item.

### `PURGE` command

Invalidates all cached variants for a URL. `PURGE` is refused unless the
connection was authenticated first: send `AUTH <token>` and then `PURGE`
followed by the hostname and URL, on the same connection. The token is the
worker's `PAGESPEED_PURGE_TOKEN` (the packages generate it into
`/etc/pagespeed-optimizer/daemon.env`; when you do not set it, the container
images generate one per start and write it to `/data/generated-tokens`, mode
0600). It is not in
your shell by itself; [Purge and re-test a specific
URL](/docs/troubleshooting/#purge-and-re-test-a-specific-url) shows how to
read it per deployment before running:

```bash
printf 'AUTH %s\nPURGE example.com /images/photo.jpg\n' "$PAGESPEED_PURGE_TOKEN" | socat - UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.mgmt
```

**Response:** `OK\n` to the `AUTH`, then `OK N entries deleted\n` where N is
the number of cache keys removed (`OK 0 entries deleted (URL not found — may
have been evicted or never cached)\n` when nothing matched). A `PURGE` without `AUTH` answers
`ERR authentication required\n` (`ERR no purge token configured\n` when the
worker has no token), and a wrong token answers `ERR invalid token\n`. The
URL's variants and its sentinel entries for Early Hints and warmup are stored
under one cache key, and PURGE removes that key for the `http` and `https`
forms of the URL and for every site the worker knows. N is the number of keys
removed.

After a PURGE, the next request for that URL will be a cache miss. Nginx will
proxy to the origin, re-cache the response, and send a new notification to the
worker.

### `PURGE-ALL` command

Empties the whole cache: the same reset as
[`POST /v1/cache/purge`](/docs/http-api/#post-v1cachepurge) with
`"scope": "all"`. It takes no argument and, like `PURGE`, needs `AUTH` first on
the same connection:

```bash
printf 'AUTH %s\nPURGE-ALL\n' "$PAGESPEED_PURGE_TOKEN" | socat -t 60 - UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.mgmt
```

The worker answers when the reset is done: `OK\n` to the `AUTH`, then
`OK cache emptied\n`, or `ERR` with the reason. `-t 60` makes `socat` wait for
that answer; a client that leaves early does not stop the reset.

`--block-purges` does not apply to this socket, so `PURGE` and `PURGE-ALL` keep
working when the HTTP API refuses purges.

Keep the purge token in the worker's environment only. nginx, Apache and the
application do not need it, and a process that can read it can purge.

### Cache invalidation

The PURGE command is the primary mechanism for cache invalidation. Common
use cases:

- **Content update:** When you deploy new CSS, JS, or images, purge the
  affected URLs so the worker re-optimizes from the updated originals.
- **Debugging:** Purge a URL to force a fresh optimization pass and observe
  the worker's processing logs.
- **Selective cache clearing:** Unlike restarting the worker or deleting the
  cache file (which loses everything), PURGE targets individual URLs.

The HTTP API's [`POST /v1/cache/purge`](/docs/http-api/#post-v1cachepurge)
does the same without the management socket; its credential is group
membership over the API's unix socket, or the bearer token over TCP where one
is configured.

For bulk invalidation, send multiple PURGE commands. Each iteration opens a
new connection to the management socket, and authentication is per
connection, so each one sends `AUTH` again:

```bash
for url in /style.css /app.js /hero.jpg; do
  printf 'AUTH %s\nPURGE example.com %s\n' "$PAGESPEED_PURGE_TOKEN" "$url" | socat - UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.mgmt
done
```

## Capability mask

The module classifies each request into a 32-bit capability mask based on
the client's capabilities. Variants are stored under the mask they were built
for, and the mask selects which stored variant a client receives, so different
clients get different optimized variants.

### Bitmask layout

| Bits | Field          | Values                                               |
| ---- | -------------- | ---------------------------------------------------- |
| 0-1  | Image Format   | `00` Original, `01` WebP, `10` AVIF, `11` SVG        |
| 2-3  | Viewport Class | `00` Mobile, `01` Tablet, `10` Desktop               |
| 4    | Pixel Density  | `0` 1x, `1` 2x+ (Retina)                             |
| 5    | Save-Data      | `0` off, `1` on                                      |
| 6-7  | Transfer Enc.  | `00` Identity, `01` Gzip, `10` Brotli, `11` Reserved |

### How classification works

The nginx module determines these values from request headers:

- **Image Format:** Parsed from the `Accept` header. `image/avif` selects
  AVIF; otherwise `image/webp`, `image/*`, `*/*` or no `Accept` header at all
  selects WebP; any other value selects the original format. See
  [Image format and the Accept header](/docs/cdn-integration/#image-format-negotiation).
- **Viewport Class:** Derived from the `Sec-CH-Viewport-Width` client hint or
  `User-Agent` heuristics (mobile vs. desktop).
- **Pixel Density:** From `Sec-CH-DPR` client hint or device heuristics.
- **Save-Data:** From the `Save-Data: on` request header.
- **Transfer Encoding:** From the `Accept-Encoding` header (br > gzip > identity).

### Cache key format

Variants are stored as alternates within one cache key per URL, a SHA-256
digest of the scheme, hostname and URL (see
[Cache key format](/docs/api-reference/#cache-key-format)).
The capability mask determines which alternate a client receives. For example,
a WebP-capable desktop client with brotli requesting `/style.css` gets a different
variant than a mobile client with gzip requesting the same URL.

### Variant fallback

When no exact match exists among the stored alternates, the selector scores
every stored alternate against the client's mask in one pass and returns the
best fit. A WebP or AVIF variant the client did not ask for is never chosen,
and the original content stored at mask `0x08` (Desktop/Identity) is the
fallback every client can take. This means a client always gets a response,
either the optimized variant, a close variant, or the original.

## Content types

The worker processes these content types when notified by nginx:

| Type           | Optimizations Applied                                                                             |
| -------------- | ------------------------------------------------------------------------------------------------- |
| **Images**     | Format transcoding (JPEG/PNG/GIF to WebP/AVIF), lossless PNG reduction, quality-aware compression |
| **CSS**        | Minification (whitespace, comments, redundant syntax removal)                                     |
| **JavaScript** | Minification (whitespace, comments)                                                               |
| **HTML**       | Critical CSS extraction and inline injection                                                      |

The worker only writes an optimized variant if it is smaller than the original.
If minification doesn't reduce the size, the original is kept and no variant
is written.

## Cross-process cache sharing

Both nginx and the worker access the same Cyclone Cache file. For this
to work correctly:

1. **Same file path** — `pagespeed_cache_path` and `--cache-path` must point to
   the same file.
2. **Permissions** — The worker owns the cache directory and sets every
   shared file explicitly to 0660 owner+group; nginx workers must be in group
   `pagespeed` (the module package's postinst adds them). Nothing is
   world-accessible anymore, and no correct setup depends on umask.
3. **Memory-mapped directory** — Both processes open the cache with mmap
   directory sharing enabled (this is automatic). Without it, each process would
   have its own in-memory directory and writes would be invisible to the other.

## Example: complete configuration

### nginx.conf

```nginx
worker_processes auto;
error_log /var/log/nginx/error.log warn;
pid /var/run/nginx.pid;

# The thin nginx module, as the pagespeed-nginx image bundles it. The native
# module from the nginx-module-pagespeed package has the same file name but is
# a different module, with different directives.
load_module /usr/lib/nginx/modules/ngx_pagespeed_module.so;

events {
    worker_connections 1024;
}

http {
    include       /etc/nginx/mime.types;
    default_type  application/octet-stream;

    server {
        listen 80;
        server_name <your-domain>;

        pagespeed on;
        pagespeed_cache_path /var/cache/pagespeed-optimizer/v4/cache;
        # Worker socket and HTML toggle are read
        # automatically from pagespeed-shared.conf

        location / {
            proxy_pass http://127.0.0.1:8081;
            proxy_set_header Host $host;
            proxy_set_header X-Real-IP $remote_addr;
            proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
        }
    }
}
```

### Worker systemd unit

```ini
[Unit]
Description=PageSpeed Optimizer Worker
After=network.target

[Service]
Type=simple
ExecStart=/usr/local/bin/factory_worker \
  --socket /run/pagespeed-optimizer/notify.sock \
  --cache-dir /var/cache/pagespeed-optimizer/v4 \
  --cache-size 536870912 \
  --log-format json \
  --log-level info
User=pagespeed
Group=pagespeed
UMask=0007
RuntimeDirectory=pagespeed-optimizer
RuntimeDirectoryMode=0750
Restart=on-failure
RestartSec=5

[Install]
WantedBy=multi-user.target
```

The cache directory must exist and be writable by the `pagespeed` user, and the
user nginx runs as must be in the group `pagespeed`.

(The packaged unit — `deploy/pagespeed-optimizer.service` — adds the full
hardening set: empty `CapabilityBoundingSet`, `ProtectSystem=strict`,
`ProtectHome=yes`, `PrivateTmp=yes`, `NoNewPrivileges=yes`, and a secrets
`EnvironmentFile`. Use it as the reference.)

## Response headers

mod_pagespeed adds the following response header:

| Header        | Value  | Meaning                                                  |
| ------------- | ------ | -------------------------------------------------------- |
| `X-PageSpeed` | `HIT`  | Content served from cache (may be original or optimized) |
| `X-PageSpeed` | `MISS` | Cache miss — proxied to origin, response cached          |

A `HIT` response may contain original content if the worker
hasn't processed it yet. The worker runs asynchronously, so there's a brief
window after the first request where the cache contains the original. Subsequent
requests will get the optimized version once the worker has written it.

## Sizing the cache

The cache size depends on your site's content:

| Site Type                  | Recommended Cache Size |
| -------------------------- | ---------------------- |
| Small blog / portfolio     | 256 MB - 1 GB          |
| Medium site (1,000 pages)  | 1 - 2 GB               |
| Large site (10,000+ pages) | 2 - 4 GB               |
| Image-heavy site           | 4 - 8 GB               |

The `--cache-size` default is 1 GB, which suits most small and medium sites.

The cache stores both original and optimized variants. Image-heavy sites need
more space because each image may have multiple variants (WebP, AVIF, different
viewport sizes, Save-Data quality levels, and pixel density variants).

With all proactive variant generation enabled, a single image can produce up to
37 distinct optimized variants (36 raster plus 1 SVG for eligible images). All
of them are stored under the URL's one cache key, so a PURGE removes them
together.
Size the cache generously for image-heavy sites.

Monitor cache effectiveness by checking the ratio of `HIT` to `MISS` responses
in your nginx access logs, or use the management socket `STATS` command to
inspect cache entry counts and size.

## Disabling PageSpeed per-location

You can enable PageSpeed at the server level and disable it for specific paths:

```nginx
server {
    server_name <your-domain>;

    pagespeed on;
    pagespeed_cache_path /var/lib/pagespeed/cache.vol;

    location / {
        proxy_pass http://127.0.0.1:8081;
    }

    # Don't optimize API responses
    location /api/ {
        pagespeed off;
        proxy_pass http://127.0.0.1:8081;
    }

    # Don't optimize admin panel
    location /admin/ {
        pagespeed off;
        proxy_pass http://127.0.0.1:8081;
    }
}
```

## URL pattern exclusions

The `pagespeed_disallow` directive excludes URL patterns from optimization.
Unlike `pagespeed off` (which disables the entire module for a location block),
`pagespeed_disallow` selectively skips individual URL patterns while keeping
the module active.

```nginx
server {
    server_name <your-domain>;

    pagespeed on;
    pagespeed_cache_path /var/lib/pagespeed/cache.vol;

    # Skip font files
    pagespeed_disallow *.woff2;
    pagespeed_disallow *.woff;

    # Skip API endpoints
    pagespeed_disallow /api/;

    # Skip admin panel
    pagespeed_disallow /admin/;

    location / {
        proxy_pass http://127.0.0.1:8081;
    }
}
```

**Pattern matching:**

- Patterns starting with `/` match URL prefixes: `/api/` matches `/api/v1/users`
- Patterns starting with `*` match URL suffixes: `*.woff2` matches `/fonts/main.woff2`
- Other patterns match as substrings: `admin` matches `/site/admin/panel`

Multiple `pagespeed_disallow` directives can be specified. They are checked in
order; the first match causes the request to bypass PageSpeed.

## Notification deduplication

The worker automatically skips processing when the target cache variant
already exists. This prevents redundant work when multiple requests arrive for
the same URL before the worker has finished optimizing.

For example, if 10 requests for `/photo.jpg` with WebP capability arrive in
quick succession, only the first notification triggers image transcoding. The
remaining 9 are skipped because the WebP variant is already in the cache.

## Health check

The worker exposes a health check socket at `{socket_path}.health`.
Connect to it to get the current status:

```bash
python3 -c "
import socket
s = socket.socket(socket.AF_UNIX)
s.connect('/run/pagespeed-optimizer/notify.sock.health')
print(s.recv(256).decode())
s.close()
"
```

**Response format:**
`OK|DEGRADED {active}/{max} notifs=N variants=N proactive=N errors=N cache_entries=N inflight=N[ cache=unavailable]\n`

The status word is `DEGRADED`, and ` cache=unavailable` is appended, when the cache is degraded.

Example: `OK 5/128 notifs=1542 variants=986 proactive=724 errors=3 cache_entries=2048 inflight=0`

## See also

- [Configuration reference: Apache and nginx directives](/docs/configuration/) — the native module
- [Install with Docker](/docs/installation-docker/) and [Kubernetes with Helm](/docs/helm-deployment/)
- [Cache modes](/docs/cache-modes/) and the [cache-control guide](/docs/cache-control/)
- [HTTP API](/docs/http-api/) and the [admin console](/docs/admin-console/)
