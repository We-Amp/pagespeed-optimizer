# Notes for the thin nginx module directives

Operator prose appended to the generated blocks on `/docs/worker-configuration/`.
One `## <directive>` section per directive; the name must exist in
`thin-module-directives.json` or rendering fails. Everything factual that the
source states (default, context) is generated and must not be repeated here.

## pagespeed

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

## pagespeed_cache_path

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

## pagespeed_disallow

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

## pagespeed_hot_threshold

Number of fallback hits before a URL counts as "hot" and triggers a warmup
notification to the worker. Only relevant when the worker runs with
[`--enable-warmup`](#--enable-warmup).

## pagespeed_max_age

Cap in seconds on the `max-age` taken from the origin's `Cache-Control`. See the
[cache-control guide](/docs/cache-control/).

## pagespeed_immutable_max_age

Cap in seconds for responses the origin marks `Cache-Control: immutable`.

## pagespeed_synthesize_swr

Synthesizes `stale-while-revalidate` on cache-served (`HIT`) responses. Safe
mode suppresses the synthesis regardless of this flag; see
[`pagespeed_cache_mode`](#pagespeed_cache_mode).

## pagespeed_conditional_revalidation

When a cached entry is stale and has an `ETag` or `Last-Modified` value, asks the
origin with `If-None-Match` or `If-Modified-Since` instead of fetching the whole
file again. On a `304` the cached content is kept and refreshed.

## pagespeed_stale_if_error_max_age

Window in seconds during which a stale cached response may be served when the
origin fails; `0` disables it. The default matches the `stale-if-error=86400`
that aggressive mode advertises to downstream caches.

## pagespeed_html_compare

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

## pagespeed_html_max_age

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

## pagespeed_css_max_age

Default `max-age` in seconds for CSS and JavaScript the origin serves without a
`Cache-Control` header. The default follows the cache mode.

## pagespeed_image_max_age

Default `max-age` in seconds for images the origin serves without a
`Cache-Control` header. The default follows the cache mode.

## pagespeed_ignore_client_directives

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

## pagespeed_force_refresh_html

Revalidates HTML at the origin when the browser force-refreshes (Ctrl+F5 /
`Cache-Control: no-cache` on the request).

This is an older name for one word of `pagespeed_ignore_client_directives`: `on`
takes `reload-html` off the inherited list, `off` puts it on. Where both names
are set at one level, the newer one wins and nginx logs a warning.

## pagespeed_force_refresh

Revalidates every non-HTML type at the origin on a browser force-refresh.

This is an older name for one word of `pagespeed_ignore_client_directives`: `on`
takes `reload-files` off the inherited list, `off` puts it on. Where both names
are set at one level, the newer one wins and nginx logs a warning.

## pagespeed_trust_x_forwarded_proto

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

## pagespeed_cache_mode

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

## pagespeed_agent_content_signal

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

## pagespeed_vouch_hosts

Takes one or more host names: `pagespeed_vouch_hosts host [host ...];`. Each is
an exact name, or a leading-wildcard form (`*.example.com` or `.example.com`).
The block vouches for those names in addition to its `server_name` values. Use it
when the block's `server_name` entries are regular expressions or trailing
wildcards. A regular expression, a trailing wildcard, `_`, `*` or an empty name
fails the configuration load. The directive is valid in `server` only and is
never inherited, so an entry vouches only in the block that lists it.
