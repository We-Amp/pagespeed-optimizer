---
title: 'Monitoring'
description: 'Monitor mod_pagespeed: the admin console, the worker health socket and /v1/health, /v1/stats and Prometheus /v1/metrics, logs, and what to alert on.'
order: 55
group: 'Operate'
menu: true
lastUpdated: 2026-12-17
datePublished: 2026-10-08
faq:
  - q: 'What is the one probe to wire into a load balancer or Kubernetes?'
    a: 'The worker health socket, the notification socket path with `.health` appended, which answers one line starting with `OK` while the worker is up (`DEGRADED` when its cache is unavailable); or `GET /v1/health` on the management API, which needs no token and reports `ready: true` while the worker has capacity. One of them is enough.'
  - q: 'Where do Prometheus metrics come from?'
    a: 'From `GET /v1/metrics` on the worker management API, in text exposition format, or from the `METRICS` command on the management socket. Most counters and gauges in `/v1/stats` are exposed; a few blocks, such as `serve_classes`, are JSON-only.'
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
| Optimizer health check                   | Error    | one of the worker's health checks reports failure                                                    |
| Optimizer write failures                 | Error    | the worker's count of failed cache writes increases (disk pressure, or permissions on its volume)   |
| Optimizer cache not in use               | Error    | the worker answers, but the web server is not using its cache                                        |
| Optimizer not answering                  | Warning  | the worker is configured but not answering                                                           |
| Optimizer version                        | Warning  | the worker is too old for this console                                                               |
| Admin console reachable from the network | Warning  | an admin page was requested from an address other than the server itself                             |
| Optimizer errors                         | Warning  | the worker's error count increases                                                                   |
| Origin sends compressed responses        | Warning  | the worker received a response it cannot optimize because the origin compressed it                   |
| Resources not usable for optimization    | Warning  | the module's resource-fetch-failure count increases                                                  |
| Browser analysis stopped                 | Warning  | browser analysis is enabled but the browser is not running                                           |
| Optimizer threads busy                   | Warning  | every worker thread is busy; new work waits                                                          |
| Optimizer connections                    | Warning  | connections to the worker's management API are above 90% of its limit                               |
| Image work dropped under load            | Warning  | the server was too busy to optimize images                                                           |

Info-level findings follow the warnings. [Admin console](/docs/admin-console/#alerts) describes each alert.

The Statistics page carries the counters behind them. For the worker pairing,
watch `ipro_daemon_served` (in-place requests answered from the worker's
cache) against `ipro_daemon_fallthrough` (answered by the ordinary path); for
images that stay unoptimized, `resource_url_domain_rejections`. The console's
panels for the worker show its status and health checks, per-type serve
savings and back-pressure. [Admin console](/docs/admin-console/) documents
every page.

## Savings numbers {#savings}

The statistics page (`/pagespeed_admin/statistics`, and the Statistics and
Savings pages of the admin console) reports byte savings for images, CSS and
JavaScript in two kinds of numbers. They answer different questions and are
never added together.

### Saved at rewrite time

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
([Admin console](/docs/admin-console/#console) shows the configuration per server). The log is off by default,
takes a sample every few minutes, and drops the oldest records when its file
reaches its size limit (`StatisticsLoggingMaxFileSizeKb`), so it holds a limited history.

### In the admin console

The Savings page opens with **Delivered savings**: per type the original size,
the size sent, the saving and how much smaller that was, with the two families
side by side as "Optimized by this server" and "Answered from the optimizer
cache". The console never adds the two.

- Right after a restart the card says that nothing was sent yet. It does not
  show 0%. For the first 15 minutes it shows sizes without percentages, marked
  "warming up". One line under the two families states since when the card
  counts (the last restart or reload of the web server).
- On a server without an optimizer the second family says that it stays empty.
- A type that was sent larger than its originals shows a negative saving and
  reads "larger".
- With statistics logging on, the card also shows the same figures over the
  history the log holds, restarts included, and states the span that history
  covers. With logging off it names the two settings that turn it on.
- The rewrite-time numbers are in their own card, **Saved at rewrite time**.
- The chart at the bottom of the page draws three lines, each in bytes per
  second: "Saved at rewrite time", "Saved by the optimizer's cache" and "Saved
  in delivery by this server". The last one goes below zero while responses go
  out larger than their originals.
- **Optimizer cache serves** shows the optimizer's own statistics for the
  responses answered from its cache. They are measured in bytes sent and
  include compression, so they differ from the `ipro_daemon_served_*_bytes`
  variables above. They do not restart with the web server and, from 2.14, not
  with the optimizer either: the page says since when they count.

On the Overview page the first tile, **Saved in delivery by this server**, and
the status sentence at the top state what the server's own rewriting saved in
delivery, once an optimized response was sent; before that the tile says that
none was sent yet. They cover the first family only: responses answered from
the optimizer cache are not in that figure. The rewrite-time numbers per type
are in the Module card on the same page.

### After upgrading

2.11.0, the version that introduces the delivered counters, starts with the module's
cache empty: entries written by earlier versions are not used. This applies to
whichever cache the module uses, the file cache as well as memcached or Redis.
The optimizer's cache is not affected. Every resource is fetched and optimized
again once, the first time it is needed, so expect more origin fetches and more
optimization work for a while after the upgrade, and unoptimized responses
until then. Nothing needs to be done. The old entries are no longer read and
are evicted as the cache fills; to get the space back at once, clear the
module's cache (for the file cache: empty its directory while the server is
stopped). Servers of the old and the new version that share a cache do not read
each other's entries.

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
- **The classes.** `daemon_html_agent_class_c1` counts a signed agent (nginx
  with [Web Bot Auth](/docs/web-bot-auth/) only), `daemon_html_agent_class_c3`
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
  and, on nginx, at `StatisticsPath`; `StatisticsLogging` feeds the console's
  historical graphs.

## Logs

| Where you run      | Worker log                                                                 | Module log                                                                                           |
| ------------------ | -------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------- |
| Packages (systemd) | `journalctl -u pagespeed-optimizer -f` (JSON lines; `-o cat \| jq .` parses them) | the web server's error log, and the admin console's [message history](/docs/admin-console/#message-history) |
| Docker Compose     | `docker compose logs -f worker`                                            | `docker compose logs -f nginx`                                                                       |
| Kubernetes (Helm)  | `kubectl logs <pod> -c worker`                                             | `kubectl logs <pod> -c nginx`                                                                        |
| IIS                | Windows Event Viewer, Windows Logs › Application                            | Event Viewer, and the admin console's message history                                                |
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
| Console alerts "Optimizer not answering" or "Optimizer health check"               | admin console                          | the pairing is broken; the module serves without the worker                                                  |
| `X-PageSpeed: MISS` on every request, or `$pagespeed_cache_generation` reading `mismatch` | the reverse proxy's access log        | module and worker on different cache formats; upgrade or roll back both together                              |
| Entrypoint exit status 78 (container images)                                             | container status                       | the worker image's entrypoint refused to start on a configuration or volume fault, never a transient one; the message names the path. The packaged unit has no exit 78: a refusal to start exits 1 and, after five tries in a minute, `systemctl status` shows the unit `failed` |
| `systemctl status` showing `code=dumped, status=31/SYS`                                  | systemd                                | the system-call filter stopped the worker; the unit file's comments say how to read the kill                 |
| `notifications.skipped_dedup` a large share of `notifications.received`                  | metrics                                | normal: the worker is avoiding redundant work. Not an alert                                                  |
