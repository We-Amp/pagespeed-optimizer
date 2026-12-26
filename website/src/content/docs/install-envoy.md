---
title: 'Envoy HTTP filter (experimental)'
description: 'PageSpeed for Envoy is an experimental HTTP filter built from the public source repository, not a packaged release: configuration, checks, known limits.'
order: 8
group: 'Install'
lastUpdated: 2026-12-26
datePublished: 2026-10-08
---

PageSpeed for Envoy is **experimental** and not packaged: no deb, rpm,
container image or download is published for it. The filter is built from the
[public source repository](https://github.com/We-Amp/mod_pagespeed) (its
`DEVELOPER.md` has the build setup), and we ask that you
[contact us](/contact/?topic=envoy) before running it anywhere that matters. The packaged,
supported platforms are Apache, nginx and IIS; start at
[Getting started](/docs/getting-started/).

Do not expose the filter to untrusted networks. Run it on a trusted network, and
keep `admin_auth` enabled: without it, the admin pages answer every client.

This page documents how the filter is configured once a build is in place, how
to confirm it runs, and where its behaviour differs from Apache and nginx.

## Configuration

The filter sits in the Envoy listener's `http_filters` chain. The repository's
`pagespeed-envoy.yaml` is a complete, commented example; the essential part is
the filter entry with its cache, log, admin and domain settings:

```yaml
http_filters:
  - name: pagespeed
    typed_config:
      "@type": type.googleapis.com/pagespeed.Decoder
      key: "placeholder" # required by the current schema
      val: "placeholder"
      file_cache_path: "/var/cache/pagespeed/files/"
      log_dir: "/var/log/pagespeed/"
      lru_cache_kb_per_process: 512000
      file_cache_size_kb: 10240000
      admin_auth:
        enabled: true
        token: "<your-token>" # openssl rand -hex 32
        allowed_ips: ["10.0.0.0/8", "127.0.0.1/32"]
        rate_limit_rpm: 60
      domains:
        authorized_domains: ["*.example.com", "localhost"]
```

The example file also shows a Redis cache backend for distributed caching, the
circuit breaker for resource fetching and CDN domain mapping. The admin pages
are at `/pagespeed_admin`, `/pagespeed_statistics`, `/pagespeed_global_admin`
and `/pagespeed_global_statistics`; with `admin_auth` enabled they require the
bearer token and an allowed source address.

### Settings per host

`virtual_hosts` sets the rewrite level, the filters and the domains for the hosts
that match a pattern. Another [directive](/docs/configuration/) that takes one
value goes in `custom_options`, under its name and with its value as a string.
Domain mappings go in `domains`, written as in the filter's own `domains`
setting. Put this in the filter's
`typed_config`, at the same level as `file_cache_path`:

```yaml
virtual_hosts:
  - host_pattern: "www.example.com"
    options:
      rewrite_level: "CoreFilters"
      enabled_filters: "collapse_whitespace"
      custom_options:
        CssInlineMaxBytes: "4096"
  - host_pattern: "static.example.com"
    options:
      enabled: false
```

A pattern can contain `*` and `?`. When more than one matches, the lowest
`priority` wins (default 0), and then the first in the list. An option that is
not accepted is logged as a warning.

### Path normalization {#path-normalization}

In-place optimization handles a request only when its path is already in its
normal form: no `.` or `..` segments, no backslashes, and no characters that
still need escaping. Any other request is passed to your origin and not
optimized. Set `normalize_path` on the HTTP connection manager, so that Envoy
normalizes the path first:

```yaml
- name: envoy.filters.network.http_connection_manager
  typed_config:
    "@type": type.googleapis.com/envoy.extensions.filters.network.http_connection_manager.v3.HttpConnectionManager
    normalize_path: true
```

Your origin then receives the normalized path too. The Envoy settings
`merge_slashes` and `path_with_escaped_slashes_action` are not needed for this,
and they also change the path your origin receives.

### Blocking rewrite

To get a blocking rewrite, set `blocking_rewrite_key` in the filter's
`typed_config`, at the same level as `file_cache_path`, and send that value in
the `X-PSA-Blocking-Rewrite` request header. The response is then sent only
after all rewrites have completed, rather than after the usual short rewrite
deadline. A request without the header, or with a different value, is served
without waiting. With no `blocking_rewrite_key` set, the header has no effect.

## Verify it runs

```bash
curl -s -o /dev/null -D - http://localhost:8080/
```

The response carries the header the shared rewriting path adds,
`X-Page-Speed: on`. The value is generic by default; set the server-wide
[`ExposeVersionInHeaders`](/docs/configuration/#expose-version-in-headers) option
to send the version instead (a build made without the workspace-status script
then shows a placeholder). The health endpoint answers at
`/pagespeed/health`, and Prometheus metrics are on Envoy's admin port at
`/stats/prometheus`: `pagespeed.requests_total`,
`pagespeed.html_rewrites_total`, `pagespeed.ipro_cache_hits` and
`pagespeed.rewrite_latency_ms` are the ones to watch.

## Known limitations

Envoy is event-driven and the filter brings its own fetcher; both show in a few
places:

- Outbound HTTPS uses the system CA store through BoringSSL and libcurl, not
  Envoy's TLS configuration.
- In-place resource optimization returns the upstream `max-age` minus the time
  the resource spent in the cache rather than `implicit_cache_ttl_ms`, and
  does not produce the `PSA-aj` ETag pattern.
- Responses may be chunked differently, so `Content-Length` handling differs
  from Apache.
- A cache or CDN that stores the HTML has to deal with its `Vary` header, as on
  the other servers: see [The Vary header on HTML](/docs/downstream-caching/#vary).

### Filters that need reports from the browser

Some filters learn from reports that browsers send back. Envoy does not take in
those reports, so these filters do less or nothing:

- `prioritize_critical_images`, `prioritize_critical_css` and
  `resize_rendered_image_dimensions` change nothing.
- `lazyload_images` works, but does not know which images are visible first. It
  leaves the first image of the page alone; set another number with
  [`LazyloadImagesSkipFirst`](/docs/configuration/#lazyloadimagesskipfirst).
- `add_instrumentation` adds its script, but the reports are not counted: they
  go to your origin, at `/envoy_pagespeed_beacon`. Leave it off.

## Next steps

- [Getting started](/docs/getting-started/): the packaged integrations
- [Configuration reference](/docs/configuration/): the shared directive
  reference
- [Envoy CPU series](/blog/envoy-cpu-series/): what Envoy itself costs in CPU
  around the filter (the filter was not loaded), and which settings and build
  choices cut it
- [Envoy performance consulting](https://we-amp.com/consulting/#envoy): the
  same measurement method applied to your own Envoy
