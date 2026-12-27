---
title: 'Monitoring'
description: 'Monitor mod_pagespeed: the admin console, the worker health checks, Prometheus metrics of the module and the worker, logs, and what to alert on.'
order: 55
group: 'Operate'
menu: true
lastUpdated: 2026-12-27
datePublished: 2026-10-08
faq:
  - q: 'What is the one probe to wire into a load balancer or Kubernetes?'
    a: 'The worker health socket, the notification socket path with `.health` appended, which answers one line starting with `OK` while the worker is up (`DEGRADED` when its cache is unavailable); or `GET /v1/health` on the management API, which needs no token and reports `ready: true` while the worker has capacity. One of them is enough.'
  - q: 'Where do Prometheus metrics come from?'
    a: 'From two places. The module answers on its statistics page with `?format=prometheus` (since 2.14.0); its metrics start with `pagespeed_module_`. The optimizer worker answers at `GET /v1/metrics` on its management API, or to the `METRICS` command on the management socket. Scrape both for the full picture.'
---

Three places tell you how mod_pagespeed is doing: the module's admin
console inside the web server, the optimizer worker's own health and metrics
endpoints, and the logs. This page says what each one shows and which signals
deserve an alert.

## The admin console (Apache, nginx, IIS)

The native module serves its console at `/pagespeed_admin/` (one virtual host)
and `/pagespeed_global_admin/` (the whole server). The Overview page answers
three questions at a glance (is the module working, is the optimizer worker
healthy, what have they saved) and raises alerts above the cards, errors
before warnings:

| Alert                                    | Severity | Fires when                                                                                           |
| ---------------------------------------- | -------- | ---------------------------------------------------------------------------------------------------- |
| Optimizer health check failing | Error | one of the worker's health checks reports failure |
| Optimizer write failures                 | Error    | the worker's count of failed cache writes increases (disk pressure, or permissions on its volume)   |
| Optimizer's cache not in use | Error | the worker answers, but the web server is not using its cache |
| Optimizer not answering                  | Warning  | the worker is configured but not answering                                                           |
| Optimizer outdated | Warning | the worker is too old for this console |
| Admin console reachable from the network | Warning  | an admin page was requested from an address other than the server itself                             |
| Optimizer errors                         | Warning  | the worker's error count increases                                                                   |
| Origin sends compressed responses        | Warning  | the worker received a response it cannot optimize because the origin compressed it                   |
| Resources the module could not use | Warning | the module's resource-fetch-failure count increases |
| Many resource fetches fail | Warning | at least 10 of the module's resource fetches, and at least 20% of them, failed since the web server started or reloaded |
| Browser analysis stopped                 | Warning  | browser analysis is enabled but the browser is not running                                           |
| Optimizer threads busy | Warning | every worker thread was busy at each check for at least 3 minutes; new work waits |
| Optimizer connections                    | Warning  | connections to the worker's management API are above 90% of its limit                               |
| Image work dropped under load | Warning | more images were skipped since the last refresh because the server was busy, and the skipped images are at least 10 and at least 5% of the skipped and rewritten images together |
| HTML cache breaker tripped | Warning | the HTML cache stopped serving stored pages for this host |

Info-level findings follow the warnings. [Admin console](/docs/admin-console/#alerts) describes each alert.

The Statistics page carries the counters behind them. For the worker pairing,
watch `ipro_daemon_served` (in-place requests answered with an optimized copy
from the worker's cache) against `ipro_daemon_fallthrough` (answered by the ordinary path); for
images that stay unoptimized, `resource_url_domain_rejections`. The console's
panels for the worker show its status and health checks, per-type serve
savings and back-pressure. [Admin console](/docs/admin-console/) documents
every page.

## Savings numbers {#savings}

The Statistics page (`/pagespeed_admin/#/statistics`) and the Savings page of the
admin console report byte savings for images, CSS and JavaScript in two kinds of
numbers. They answer different questions and are
never added together.

### Rewrite-time savings {#saved-at-rewrite-time}

| Variable | Counts |
|---|---|
| `image_rewrite_total_bytes_saved`, `image_rewrite_total_original_bytes` | images |
| `css_filter_total_bytes_saved`, `css_filter_total_original_bytes` | stylesheets |
| `javascript_total_bytes_saved`, `javascript_total_original_bytes` | scripts |

These grow once per resource, at the moment it is optimized. Serving the
optimized resource afterwards, a thousand times or from the cache after a
restart, adds nothing. On a site with a warm cache they therefore stand still
for hours, and after a restart with the cache kept they stay at zero until
something is optimized anew. That is expected: they measure optimization work,
not what visitors received.

### Delivered

These grow each time an optimized response is sent, from the cache as well.
Each type has a pair: the size of the originals behind the responses sent, and
the size sent. The saving is the first minus the second; the share saved is
that difference divided by the first.

Responses the server optimized itself:

| Variable | Counts |
|---|---|
| `image_served_original_bytes`, `image_served_optimized_bytes` | optimized images |
| `css_served_original_bytes`, `css_served_optimized_bytes` | optimized stylesheets |
| `javascript_served_original_bytes`, `javascript_served_optimized_bytes` | minified scripts |

Both sizes are before compression (`gzip`, `br`), whatever went over the wire.
This covers rewritten URLs (`.pagespeed.`) and resources optimized in place
under their own URL.

Responses answered from the optimizer cache:

| Variable | Counts |
|---|---|
| `ipro_daemon_served_image_original_bytes`, `ipro_daemon_served_image_optimized_bytes` | optimized images |
| `ipro_daemon_served_css_original_bytes`, `ipro_daemon_served_css_optimized_bytes` | optimized stylesheets |
| `ipro_daemon_served_js_original_bytes`, `ipro_daemon_served_js_optimized_bytes` | optimized scripts |

A request is answered either by the server's own rewriting or from the
optimizer cache, never both, so no response is in both families. They are kept
apart because they do not always measure the same thing:

- A response sent uncompressed is measured against the uncompressed original,
  like the first family.
- With `DaemonServeStoredEncodings` on, a response can be sent as a stored
  compressed copy. It is then measured against the original in that same
  compression, so both sizes are sizes after compression, and the original's
  compressed size is an estimate. Compression alone never shows up as a saving
  of the optimization.
- A stored compressed copy whose cache entry does not record the original's
  size in that compression is not counted.

### What is counted and what is not

Counted: a `GET` answered with status 200 and the whole optimized body.

Not counted, in either family:

- `HEAD` and other methods; responses that are not a 200, such as a 304 to a
  conditional request (a conditional request answered with a 200 and the whole
  body is counted);
- requests with a `Range` header;
- the module's own fetches, when it loads a resource from its own server to
  optimize it;
- responses that fall back to the unoptimized resource, because the optimized
  version was not ready in time or the resource could not be made smaller;
- combined stylesheets and scripts made from files that were not optimized
  first: combining saves requests, not bytes. A combination does count when it
  is smaller than the files it started from, which is the case when its parts
  were minified first, and for combined scripts whenever JavaScript
  minification is on, because the combiner then minifies the scripts itself;
- inlined resources and resources whose URL was only rewritten for longer
  caching: these save requests or revalidations, not bytes. The existing
  counters `image_inline`, `num_css_inlined`, `num_js_inlined`,
  `css_file_count_reduction` and `js_file_count_reduction` show them.

An optimized response that is larger than its original is counted as it is. It
lowers the saving, and a type can show a negative saving.

The numbers are what this server sent. A response answered by a browser cache,
a CDN or another cache in front of the server never reaches these counters, so
they are a lower bound on what visitors saved.

### Restarts

Every statistics variable starts again from zero when the web server restarts
or reloads. Totals are not kept across a restart. The delivered counters leave
zero with the first optimized responses sent, also when everything comes from
the cache; the rewrite-time counters only when something is optimized anew.

To keep a history across restarts, turn on statistics logging. It needs two
settings: `StatisticsLogging on`, and `LogDir` set to a directory the server
can write to; without a `LogDir` nothing is logged
([Admin console](/docs/admin-console/#console) shows the configuration per server). The log is off by default
and holds a limited history: see [Statistics history](#statistics-history).

### In the admin console

The Savings page opens with one table, the **Savings ledger**. It has a row for
what the module's own rewriting saved (**Saved by the module**), one for responses
sent from the optimizer's cache (**From the optimizer's cache**) and one for
**The optimizer's own count**. Each row says what it counts and since when. The
console never adds the rows.

- Shortly after a restart, the table shows sizes and "too early for figures"
  instead of a percentage.
- With statistics logging on, you can switch the module's figures to the recorded
  history, restarts included. With logging off, the page names the two settings
  that turn it on.
- Tables below the ledger split the figures by type: original size, size sent,
  saving and how much smaller that was. A type that was sent larger than its
  originals shows a negative saving.
- **Rewrite-time savings** is listed separately, under "How these figures are
  counted": it is work done, not what visitors received.
- The chart draws "Rewrite-time savings", "From the optimizer's cache" and "Saved
  by the module", each in bytes per second. A line goes below zero while responses
  go out larger than their originals.
- **The optimizer's own count** includes compression, so it differs from the
  `ipro_daemon_served_*_bytes` variables above. It does not restart with the web
  server and, from 2.14.0, not with the optimizer either.

The Overview page shows **Saved by the module** and **From the optimizer's cache**
as separate figures. In the first 30 minutes after a start or reload, or while
there is little data, a figure can cover the last 24 hours from the statistics log
instead.

### After upgrading

2.11.0, the version that introduces the delivered counters, starts with the module's
cache empty: entries written by earlier versions are not used. This applies to
whichever cache the module uses, the file cache as well as memcached or Redis.
The optimizer's cache starts empty too. Every resource is fetched and optimized
again once, the first time it is needed, so expect more origin fetches and more
optimization work for a while after the upgrade, and unoptimized responses
until then. Nothing needs to be done. The old entries are no longer read and
are evicted as the cache fills; to get the space back at once, clear the
module's cache (for the file cache: empty its directory while the server is
stopped). Servers of the old and the new version that share a cache do not read
each other's entries.

## Statistics history {#statistics-history}

With `StatisticsLogging on` and a writable `LogDir`, the module adds a sample
of its statistics to a log file every
[`StatisticsLoggingIntervalMs`](/docs/configuration/#statisticsloggingintervalms)
(ten minutes by default). There is one file for the whole server and, with
statistics per virtual host, one for each host.

Each file is limited to
[`StatisticsLoggingMaxFileSizeKb`](/docs/configuration/#statisticsloggingmaxfilesizekb)
(2048 by default). When a file passes that size, the module drops the oldest
samples and keeps the newest half. On IIS this works for a site's own file from
2.14.0; before that, the file started over when it was full. A sample takes about
5 to 6 KB, so with the
defaults a full file always holds more than the last day, and at most a few
days.

- **To keep more**, raise `StatisticsLoggingMaxFileSizeKb`. The history grows in
  proportion, and so does the time the console needs to read it for its graphs.
  A shorter interval gives finer graphs over a shorter period.
- **A file ending in `.trim`** next to the log is the copy the module makes while
  it drops old samples. One that was left behind by a crash does no harm; the
  next time it is overwritten.

For a longer history, scrape the [Prometheus metrics](#module-prometheus-metrics).

## Reload, restart or a replaced process {#reload-or-restart}

The module's counters start from zero at a reload as well as at a restart. From
2.14.0 the statistics say which of the two it was. Run this on the server:

```bash
curl -s --resolve <your-domain>:443:127.0.0.1 https://<your-domain>/pagespeed_global_admin/stats_json
```

| Name | Meaning |
|---|---|
| `process_start_ms` | since when the counters count, in milliseconds since 1970 |
| `server_start_ms` | when the main process of the web server started. A reload does not change it; `0` means not known |
| `server_reload_generation` | `0` after a start, and 1 more after each reload |
| `child_start_count` | server processes started since `process_start_ms` (whole server only) |
| `child_shutdown_count` | server processes that shut down in an orderly way since then (whole server only) |

- **nginx** has a fixed number of worker processes. When `child_start_count`
  rises without a reload, a worker process ended and was replaced: look in the
  error log for the reason. An upgrade of the nginx binary on the fly starts a
  new main process, so it counts as a start.
- **Apache** starts and stops processes with the load, so a rising
  `child_start_count` means nothing by itself. `apachectl restart` and
  `apachectl graceful` both count as a reload.
- **IIS**: the worker process counts as the server, and a change to the site's
  configuration as a reload.

## Agent traffic {#agent-traffic}

From 2.13.0, Apache, nginx, IIS and Envoy count how much of a site's page
traffic comes from AI agents. The count is on by default (`AgentClassCounters
on`), needs no optimizer, and does not depend on the HTML cache
(`DaemonHtmlCache`, an explicit `off` included).

- **What is counted.** Each client request counts once, for a `200` HTML page
  response or a `200` Markdown answer from the HTML cache, never for a `HEAD`,
  and only where PageSpeed is on for the request. A `304` answer, HTML or
  Markdown, is not counted, and neither are images, stylesheets, scripts,
  errors and redirects.
- **The classes.** `daemon_html_agent_class_c1` counts a signed agent (only
  with [Web Bot Auth](/docs/web-bot-auth/) on: nginx, and Apache from 2.14.0), `daemon_html_agent_class_c3`
  a `User-Agent` that names one of the built-in AI agent tokens, and
  `daemon_html_agent_class_c4` everything else, search engine crawlers such
  as Googlebot included. They are on the Statistics
  page, and the console's Overview page shows the counts and shares in its
  **Agent traffic** card.
- **What it costs.** Measured cost: about 0.55 microseconds per HTML page
  uncontended, mostly resolving the agent class from the `User-Agent`, plus
  one or two shared-memory counter increments per page. Under heavy
  concurrency the shared counters can raise that to about 4 microseconds per
  page in a synthetic worst case (8 threads doing nothing but counting).
  Counting copies no response and writes no log. Responses that are not
  counted are not classified.
- **On IIS** the counts are per worker process and start again from zero
  when the application pool recycles. IIS counts
  only `GET` and `POST` requests.
- **After upgrading** from a release where `DaemonHtmlCache` was on, these
  counters counted every request the module handled. They now count HTML
  pages and Markdown answers only, so their totals drop and the shares move
  toward page traffic.
- **Turning it off.** `ModPagespeedAgentClassCounters off` on Apache,
  `pagespeed AgentClassCounters off;` on nginx,
  `pagespeed AgentClassCounters off` in the IIS configuration file, and
  `AgentClassCounters: "off"` in a virtual host's `custom_options` in the
  Envoy filter configuration.

## Worker health

Two probes, both answered by the worker itself.

**The health socket** is always on. It is the notification socket's path with
`.health` appended: `/run/pagespeed-optimizer/notify.sock.health` on the
packages, `/data/pagespeed.sock.health` in the container images. It answers
one line:

```bash
socat -u -T 4 UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.health -
# OK 5/128 notifs=1542 variants=986 proactive=724 errors=3 cache_entries=2048 inflight=3
```

The first word is `OK`, or `DEGRADED` when the worker runs without its cache
(the line then ends in `cache=unavailable`); `5/128` is the notification connections
in use out of the limit set by `--max-connections`, `inflight` the work in progress, and the rest are running totals.
`-u` makes socat read-only and `-T 4` gives the worker four seconds to answer;
keep both if you write your own probe. A probe that pipes an empty input into
socat gives up half a second after connecting and reports a busy worker as
unhealthy. The Compose file and the Helm chart use this probe for their
container health checks.

**`GET /v1/health`** on the management API needs no token on any transport.
The API is off until you enable a transport; on the packages, set
`OPTIMIZER_OPTS=--api-socket` in `/etc/default/pagespeed-optimizer` and
restart, and it listens on `/run/pagespeed-optimizer/api.sock`:

```bash
curl --unix-socket /run/pagespeed-optimizer/api.sock http://localhost/v1/health
```

The answer carries `status`, `ready` (`true` while in-flight work is below the
thread count), a `checks` table of named health checks, `version`,
`uptime_seconds`, `connections`, `inflight`, `browser_sandbox` and
`syscall_filter`. Monitoring that keyed on a `license` object from an earlier
line has nothing left to read; key on `ready` and `status`.

The admin console reads the same health through the module's read-only proxy
when `DaemonApiSocketPath` is set, so a console that shows the worker as
**Running** is a second confirmation.

## Metrics

- **`GET /v1/stats`**: the full statistics as JSON: notifications received and
  skipped, variants written, errors, cache entries and size, processing time
  per content type, image formats produced, serve savings per content type
  and per host, and the serve classes.
  [Call the worker HTTP API](/docs/http-api/#get-v1stats) lists every field.
- **`GET /v1/metrics`**: most of the same counters and gauges in Prometheus text
  exposition format (the `serve_classes`, `known_sites`, `url_index`,
  `subresource_refusals` and `agent_markdown` blocks of `/v1/stats` are
  JSON-only) (`pagespeed_notifications_total`,
  `pagespeed_variants_written_total`, `pagespeed_cache_entries`, the per-host
  `pagespeed_host_*_total` series, and so on). Scrape it over TCP
  (`--api-port`, loopback by default) or through a reverse proxy onto the unix
  socket.
- **The management socket**, the notification socket path with `.mgmt`
  appended, answers the `STATS` and `METRICS` commands without the HTTP API:

  ```bash
  echo "METRICS" | socat -t 5 - UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.mgmt
  ```

- **The web console** at `/console/` shows the same data live, with the
  dashboard, metrics and bandwidth-savings pages; see
  [Use the web console](/docs/workbench/).
- **The module's own statistics** are on the admin console's Statistics page
  and at the statistics address of your server (see the
  [table below](#module-prometheus-metrics)); `StatisticsLogging` feeds the console's
  historical graphs. Since 2.14.0 the module also gives them as
  [Prometheus metrics](#module-prometheus-metrics).

### Prometheus metrics of the module {#module-prometheus-metrics}

Since 2.14.0 a statistics page answers in the Prometheus text format when you
add `?format=prometheus`. There is nothing to switch on besides the page
itself. The usual addresses:

| Server      | One site                                          | The whole server                                         |
| ----------- | ------------------------------------------------- | -------------------------------------------------------- |
| nginx       | your `StatisticsPath`                             | your `GlobalStatisticsPath`                              |
| Apache      | `/mod_pagespeed_statistics`                       | `/mod_pagespeed_global_statistics`                       |
| IIS, Envoy  | `/pagespeed_statistics`                           | `/pagespeed_global_statistics`                           |
| All servers | `statistics` below the admin path                 | `statistics` below the global admin path                 |

```bash
curl --resolve <your-domain>:443:127.0.0.1 'https://<your-domain>/pagespeed_global_admin/statistics?format=prometheus'
```

**Access.** The rules of the page apply unchanged: whoever may open it may
scrape it. Most setups allow the local host only, so either run the scraper on
the same machine or add its address to the rule; see
[Setup](/docs/admin-console/#setup) and
[Access control](/docs/admin-console/#access-control). Don't open the page to
everyone for this: it also shows the configuration.

**Scrape configuration** for the module and the worker on one machine, with
the worker's API on port 9880 (`--api-port 9880`) and its
[token](/docs/http-api/#authentication) in a file that Prometheus can read:

```yaml
scrape_configs:
  - job_name: pagespeed-module
    metrics_path: /pagespeed_global_admin/statistics
    params:
      format: [prometheus]
    static_configs:
      - targets: ['localhost:80']
  - job_name: pagespeed-optimizer
    metrics_path: /v1/metrics
    authorization:
      credentials_file: /etc/prometheus/pagespeed-api-token
    static_configs:
      - targets: ['localhost:9880']
```

Scrape the whole server or the single sites, not both in one job: they have
the same metric names, and a sum would count everything twice. The label
`scope` of `pagespeed_module_info` says which one an answer is (`server` or
`site`). Without per-virtual-host statistics, both pages show the whole server.

**The metrics.** Every name starts with `pagespeed_module_`, left out below. A
metric, or one value of a label, is absent when the server doesn't keep that
statistic; the table says where.

| Metric                                | Labels             | What it counts                                                                                       |
| ------------------------------------- | ------------------ | ---------------------------------------------------------------------------------------------------- |
| `info`                                | `version`, `server`, `scope` | always 1                                                                                   |
| `start_time_seconds`                  |                    | since when the counters count: the last start or reload of the web server                            |
| `html_rewrites_total`                 |                    | HTML pages rewritten                                                                                 |
| `html_rewrite_duration_seconds`       |                    | histogram: time to rewrite a page, waiting for the site included                                     |
| `rewrites_total`                      | `result`           | resource optimizations `executed`, or `dropped` because the server was busy                          |
| `page_optimizations_total`            | `result`           | optimizations wanted for a page: the result, stored or new, was there `in_time`, or `missed_deadline`. Not a cache hit rate |
| `rewrite_cache_misses_total`          |                    | lookups of a stored optimization where nothing usable was stored. An expired or outdated result is not counted, and there is no matching count of hits, so don't divide it by `page_optimizations_total` |
| `optimizations_total`                 | `type`             | images, stylesheets and scripts optimized (`image`, `css`, `js`); `js` counts every script minified without an error, also one that did not get smaller                                     |
| `original_bytes_served_total`, `optimized_bytes_served_total` | `type` | size of the originals, and of what was sent, for responses the module optimized itself   |
| `host_original_bytes_served_total`, `host_optimized_bytes_served_total` | `host` | the same per host name (Apache with per-virtual-host statistics)               |
| `inplace_requests_total`              | `result`           | requests for a resource under its own URL: `served`, `not_in_cache`, `not_rewritable` (nginx and Apache). Not on Envoy |
| `optimizer_requests_total`            | `result`           | requests looked up in the optimizer's cache: `optimized`, `original`, `declined`. Not on Envoy |
| `optimizer_notifications_total`       | `reason`, `result` | follow-up notifications to the optimizer: `fallback`, `refresh`, `heal`; `sent` or `failed`. Not on Envoy |
| `http_cache_lookups_total`            | `result`           | lookups in the module's HTTP cache: `hit`, `miss`; an expired entry counts as a miss                                                    |
| `disk_cache_lookups_total`            | `result`           | lookups in the module's cache on disk: `hit`, `miss`; always the whole server's |
| `disk_cache_write_failures_total`     |                    | writes that cache could not store; always the whole server's |
| `resource_fetches_total`              | `result`           | resources fetched in order to optimize them: `success`, `failure`                                    |
| `backend_first_byte_seconds`          |                    | histogram: time to the first byte of a response the module fetched from another server to answer a request, as a proxy does (`MapProxyDomain`). nginx and Apache |
| `purges_refused_total`                |                    | purges over the network that were refused: by `BlockPurges`, or because a public console purges only for the server itself |
| `html_responses_total`                | `client`           | HTML pages and Markdown answers sent with status 200, to a `signed_agent` (nginx and Apache), another AI `agent`, or `other` clients. Stays 0 with `AgentClassCounters off` |
| `html_cache_stored_total`             |                    | pages stored in the HTML cache. Not on Envoy |
| `html_cache_served_total`             | `format`           | pages answered from the HTML cache, as `html` (nginx and Apache) or `markdown`. Not on Envoy |
| `html_cache_breaker_trips_total`      | `class`            | times the HTML cache's circuit breaker tripped: `hit_path`, `content`. Each server process counts for itself, so one incident can add more than one. Not on Envoy |
| `html_response_duration_seconds`      | `outcome`, `client` | histogram: response time of pages with the HTML cache and `AgentClassCounters` on, for `served` (as HTML; nginx and Apache), `miss`, `ineligible`, `uncached`, and for the clients `any_agent` and `other`. `any_agent` is `agent` plus `signed_agent` as `html_responses_total` tells them apart. Not on Envoy |
| `beacon_page_load_seconds`, `beacon_lcp_seconds`, `beacon_ttfb_seconds`, `beacon_inp_seconds`, `beacon_cls` | | histograms of what browsers report with `add_instrumentation` on. Not on Envoy; on Apache they [stay empty](/docs/html-filters/#add_instrumentation) |

**Queries to start with:**

```promql
# Bytes per second saved in delivery by the module itself
sum(rate(pagespeed_module_original_bytes_served_total[5m]))
  - sum(rate(pagespeed_module_optimized_bytes_served_total[5m]))

# Hit rate of the module's HTTP cache
sum(rate(pagespeed_module_http_cache_lookups_total{result="hit"}[5m]))
  / sum(rate(pagespeed_module_http_cache_lookups_total[5m]))

# 75th percentile of the Largest Contentful Paint
histogram_quantile(0.75, sum by (le) (rate(pagespeed_module_beacon_lcp_seconds_bucket[1h])))

# Notifications that don't reach the optimizer: a reason for an alert
sum(rate(pagespeed_module_optimizer_notifications_total{result="failed"}[5m])) > 0
```

**Good to know:**

- The counters start at zero when the web server starts or reloads. Use
  `rate()` and `increase()`, which handle that.
- Responses answered from the optimizer's cache are in the worker's
  `pagespeed_original_bytes_served_total` and
  `pagespeed_optimized_bytes_served_total`, and not in the module's byte
  counters. Both count sizes before compression, with one exception: with
  `DaemonServeStoredEncodings` on, a response sent as a stored compressed copy
  counts in the worker's optimized bytes with its compressed size. The original
  still counts uncompressed, so that saving includes the compression.
- At most 32 host names appear, the first ones in the configuration. The
  others are added up under `host="(other)"`. With `PublicAdminAccess` on,
  internal host names are masked, as on the console.
- An Apache virtual host without a PageSpeed directive of its own shares the
  statistics of the main server, so its bytes appear under the main server's
  name.
- With statistics off, the page answers 404 and the target shows as down. The
  page of the whole server does so only when no site has statistics on.
- An IIS application pool with more than one worker process answers with the
  numbers of whichever process takes the scrape. Use one worker process per
  pool for usable numbers.
- A version before 2.14.0 ignores the parameter and answers with JSON, which
  Prometheus reports as a failed scrape.

## Logs

| Where you run      | Worker log                                                                 | Module log                                                                                           |
| ------------------ | -------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------- |
| Packages (systemd) | `journalctl -u pagespeed-optimizer -f` (JSON lines; `-o cat \| jq .` parses them) | the web server's error log, and the admin console's [message history](/docs/admin-console/#message-history) |
| Docker Compose     | `docker compose logs -f worker`                                            | `docker compose logs -f nginx`                                                                       |
| Kubernetes (Helm)  | `kubectl logs <pod> -c worker`                                             | `kubectl logs <pod> -c nginx`                                                                        |
| IIS                | `C:\ProgramData\We-Amp\PageSpeed\logs\optimizer.log` (JSON lines)       | the admin console's message history, and Event Viewer with `UseEventLog on`                          |
| ASP.NET Core       | the application's own log output                                           | the console at `/console/` on your app's port                                                        |

The worker also keeps its last 2,000 log entries in memory, readable as
`GET /v1/logs` and streamed at `/v1/ws/logs`; over TCP both require the API
token even in read-open mode, because log lines carry the URLs and hosts of
every site the worker serves. The module's whole-server admin path
(`GlobalAdminPath`) shows the same log, cached-URL list and cached content
without a worker token, so the access restriction on that path is what
protects them. Set `--log-level debug` (packages:
`LOG_LEVEL=debug` in `/etc/default/pagespeed-optimizer`) for a diagnosis, not
for steady state. Log rotation is covered under
[Run in production](/docs/deployment/#log-rotation).

## What to alert on

| Signal                                                                                   | Where                                  | Why                                                                                                          |
| ---------------------------------------------------------------------------------------- | -------------------------------------- | ------------------------------------------------------------------------------------------------------------ |
| The health socket not answering, or `/v1/health` reporting `ready: false` past one probe | health probes                          | the worker is down or saturated; the web server keeps serving originals meanwhile                            |
| `errors.total` in `/v1/stats` rising steadily                                            | metrics                                | processing failures; read the worker log                                                                     |
| `cache.size_bytes` approaching the configured cache size                                 | metrics                                | eviction is active; grow the cache (see [cache sizing](/docs/deployment/#cache-sizing-recommendations))     |
| `connections.active` near `connections.max` in `/v1/health`, `/v1/stats` or `/v1/metrics` | metrics; console alert "Optimizer connections" | many management API clients (consoles, scrapers) are connected; the limit is fixed at 32 and `--max-connections` does not change it |
| `5/128` in the health socket line, or `connections` in the management socket's `STATS` or `METRICS`, near the limit | health probes; management socket | the notification connections from the web server are near their limit; raise `--max-connections` |
| Console alerts "Optimizer not answering" or "Optimizer health check failing"               | admin console                          | the pairing is broken; the module serves without the worker                                                  |
| `X-PageSpeed: MISS` on every request, or `$pagespeed_cache_generation` reading `mismatch` | the reverse proxy's access log        | module and worker on different cache formats; upgrade or roll back both together. From 2.14.0 `MISS` is also normal for an HTML page without a lifetime, an `ETag` or a `Last-Modified`: it is not stored |
| Entrypoint exit status 78 (container images)                                             | container status                       | the worker image's entrypoint refused to start on a configuration or volume fault, never a transient one; the message names the path. The packaged unit has no exit 78: a refusal to start exits 1 and, after five tries in a minute, `systemctl status` shows the unit `failed` |
| `systemctl status` showing `code=dumped, status=31/SYS`                                  | systemd                                | the system-call filter stopped the worker; the unit file's comments say how to read the kill                 |
| `notifications.skipped_dedup` a large share of `notifications.received`                  | metrics                                | normal: the worker is avoiding redundant work. Not an alert                                                  |

### Failure counts that are often harmless {#harmless-failures}

Some of the module's statistics look like failures, but also count normal events.
Take that into account before you set an alert on them.

- **`curl_fetch_ultimate_failure`** counts every fetch by the module that failed
  or was answered with an error status. It does not count on IIS, nor on nginx with
  `UseNativeFetcher on`: those do not fetch with curl. The count includes visitors, mostly crawlers,
  who ask for an old `.pagespeed.` address of a file you have removed. From 2.14.0,
  `num_resource_fetches_original_gone` counts those 404 and 410 answers
  separately. Alert on the difference between the two. The same answers also count
  in `num_resource_fetch_successes`, because the fetch itself worked.
- **`image_rewrites_dropped_unsupported_format`** (from 2.14.0) counts SVG and
  ICO images, which the module does not optimize. Nothing is wrong with them.
  `image_rewrites_dropped_mime_type_unknown` counts files whose image format was
  not recognized. Before 2.14.0 it includes the SVG and ICO images. The others are
  worth a look: a damaged file, or a page served under
  an image's address.
