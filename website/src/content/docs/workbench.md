---
title: 'Use the web console'
description: 'Inspect cache contents, monitor live throughput and bandwidth savings, and hot-reload configuration from the mod_pagespeed web console at /console/.'
order: 53
group: 'Operate'
lastUpdated: 2026-12-15
---

The web console is a SvelteKit application served directly by the worker
at `/console/`. It connects to the worker's HTTP API over WebSocket and REST,
giving you real-time visibility into what the optimizer worker is doing on your
server.

The console runs on the same machine as your worker and is accessible only
from your network. It loads no third-party scripts and makes no outbound network requests.

<img
  src="/images/worker-console-dashboard.png"
  alt="The worker web console Dashboard after a few minutes of sample traffic: total bandwidth saved (109.5 MB, a 67% reduction), counters for notifications, variants written, compression, errors, connections, thread pool, cache and cache hits, and Activity charts for throughput, cache entries and size, and errors and thread pool"
  width="1440"
  height="900"
  loading="lazy"
  class="rounded-lg border border-border"
/>

:::tip[See it live]
[Our console](https://we-amp.com/pagespeed_global_admin/) runs on our own production deployment and is open to read. The dashboard above is this web console on a test worker with sample traffic.
:::

## Accessing the console

Start the worker with the `--api-port` flag and an API token:

```bash
PAGESPEED_API_TOKEN=<your-token> factory_worker --cache-path /data/cache.vol --api-port 9880
```

Then open `http://127.0.0.1:9880/console/` in a browser on the same host. The
worker refuses to start with a TCP API and no token unless you pass
`--api-no-auth`, which is allowed on loopback only. The API binds `127.0.0.1`
by default; to reach the console from another machine, put a reverse proxy in
front of it (for example onto `--api-socket`), or bind another address with
`--api-bind` together with `--api-allow-remote` and a token.

:::note[In-process ASP.NET Core middleware]
The `:9880` port here is the **standalone worker's** API port. With the
in-process ASP.NET Core middleware
([`WeAmp.PageSpeed.AspNetCore`](/docs/aspnet-getting-started/)), the console is
served on **your app's own port** (the port your ASP.NET Core app listens on,
e.g. `http://localhost:5123/console/`), not on `:9880`. There is no separate
`--api-port` to set — open `/console/` on your app's origin. There is no
authentication there by default and the worker API token does not apply; see
[Console](/docs/aspnet-configuration/#console-pagespeedconsole) to turn it off
or gate it.
:::

If you configured an API token (`--api-token` or `PAGESPEED_API_TOKEN` env var),
the console prompts for it on first load and stores it in the browser's session
storage.

:::warning[Security]
The console API port should not be exposed to untrusted
networks. It provides full read/write access to configuration and cache purge.
In production, either bind it to localhost only (`--api-bind 127.0.0.1`) or
restrict access with a firewall. When proxied through nginx (e.g., at
`/console/`), use `allow`/`deny` directives to limit access to trusted IPs.
:::

### Public demo mode

To expose the console as a read-only public dashboard, add `--api-read-open`
to the worker. Concretely, this makes the following readable without the
token: the cached-URL inventory and per-URL variant detail, the origin hosts
and content types behind them, the active cooldown table, overall
stats/metrics, the current hot-reloadable config, and the live stats/events
WebSocket streams. The optimizer log is the one exception: `GET /v1/logs`
and the `/v1/ws/logs` stream still ask for the token — sent as the stream's
first message — because log lines can carry the URLs, origin hosts and
error text of every site the optimizer serves. Mutating operations (config
changes, cache purge, browser captures) always require the token. The
console shows a login prompt only when a write operation is attempted.

:::next-release{after="2.13.0"}
A console without the token shows `***` in place of the query values of URLs,
and opens the variants and content only of URLs without a query. Paths are shown
as they are. To see and open the others, choose **Enter the API token** on the
URL Inspector page. The button is there when values are hidden, and when an
action on that page was refused for lack of the token.
A console that a proxy serves to
[public readers](/docs/http-api/#requests-for-a-public-reader) has no such
button: the token does not change what it shows.
:::

Because this is still real operational data about your sites, **only turn
on `--api-read-open` behind a reverse proxy that does its own
authentication** (e.g., `allow`/`deny` by IP, or a proxy-level login) rather
than exposing it directly to the internet.

## Console pages

The console has nine pages, accessible from the sidebar navigation.

### Dashboard (/) {#dashboard}

The landing page. Shows:

- **Health summary** with a status indicator (green/yellow/red) and uptime
- **Key metric cards** -- notifications received, variants written, compression
  counts, errors, active connections, thread pool utilization, cache entries,
  and cache lookup invocations
- **Live time-series charts** for throughput (notifications/s, variants/s),
  cache growth (entries and size in MB), and health (error rate, thread pool
  in-flight)
- **Processing breakdown tables** -- by content type (HTML, CSS, JS, Image)
  with average processing time, and by image format (WebP, AVIF, JPEG, PNG, SVG)
- **HTML assembly status** -- complete, skipped, and CSS-aborted counts
- **SSIMULACRA2 quality metrics** -- checks, re-encodes, and average score
- **Content analysis classification** -- photo, screenshot, illustration, noisy
- **Bandwidth savings hero card** -- total bytes saved, percentage reduction,
  calculated from the live event stream
- **Export buttons** -- download the current stats snapshot as JSON or CSV

All data updates in real time via the `/v1/ws/stats` and `/v1/ws/events`
WebSocket streams. An alert banner surfaces issues like rising error rates
or connection saturation.

### URL inspector (/urls)

Browse and inspect every URL in the cache.

- **Paginated URL list** with hostname filter and variant count per URL
- **Per-URL status badges** -- Complete, Partial, Original Only, Revalidating
- **Cooldown indicators** -- shows when a URL is actively being optimized,
  waiting for retry, or in the CSS revalidation cycle

Click a URL to open the inspector detail view:

- **Variants table** -- every cached alternate listed with its alternate ID,
  image format, viewport class, pixel density, Save-Data state, transfer
  encoding, content type, size, SSIMULACRA2 quality score, content class,
  hit count, and sentinel status. Columns are sortable.
- **Expandable row detail** -- click any row to see the actual cached content
  inline: image preview, SVG render, HTML/CSS/JS source, or sentinel data
  (Early Hints URLs, browser profiles)
- **Size comparison bars** -- visual comparison of each variant against the
  original
- **Quality distribution chart** -- SSIMULACRA2 score distribution across all
  optimized variants for the URL
- **SVG detail panel** -- when SVG variants exist, shows size reduction,
  content class, and vectorization pipeline details
- **Device simulation** -- build a capability mask by choosing format, viewport,
  density, Save-Data, and encoding (or use a device preset), then click
  "Simulate Selection" to see which alternate the cache selector would serve.
  The scoring breakdown shows exactly how viewport (+2000), format match (+1000),
  encoding (+60), density (+40), and Save-Data (+20) contribute.
- **Actions** -- Purge (delete all variants), Reprocess (clear the cooldown and
  re-queue; nothing is deleted), Add to Group
- **URL Groups** -- organize URLs into named groups for batch monitoring
- **Clear Cache** -- reset the entire cache volume (with confirmation)

:::next-release{after="2.13.0"}
The Waterfall and Visual diff pages described below are removed, together with
the **Compare Before/After** button on the dashboard and the waterfall and
visual diff commands of the VS Code extension. For a waterfall or a screenshot,
use your browser's developer tools.
:::

### Waterfall viewer (/waterfall)

Network waterfall visualization powered by headless Chrome (requires
`--enable-browser-analysis`).

:::caution
In this release the Waterfall page does not work against the worker: it reads
capture fields that the worker does not send, and the worker has no
direct-versus-optimized capture mode. See
[#1189](https://github.com/We-Amp/pagespeed-optimizer/issues/1189).
[`POST /v1/capture/waterfall`](/docs/http-api/#post-v1capturewaterfall) does
not produce a waterfall either: the analysis browser's network is
locked down, so it cannot load the page and every capture currently answers
`504`.
:::

- Enter a URL and choose a viewport width (Mobile 480px, Tablet 768px,
  Desktop 1024px, Wide 1280px)
- **Single capture** -- loads the page and renders a waterfall chart showing
  every network request with timing bars
- **Capture Both** -- runs two sequential captures: one directly to the origin
  (baseline) and one through mod_pagespeed (optimized). Displays
  them side by side.
- **Comparison summary bar** -- transfer size savings, resource count diff,
  and finish time diff with percentage changes
- **Per-resource size delta table** -- sorted by savings, showing original
  vs. optimized size for each matched URL
- **Export JSON** -- download the full waterfall data for external analysis
- **Link to Visual Diff** -- jump to the diff page with context

### Visual diff (/diff)

Screenshot comparison between original and optimized pages (requires
`--enable-browser-analysis`).

:::caution
In this release the Visual diff page does not work against the worker: it reads
a screenshot field that the worker does not send, the worker cannot capture the
original and the optimized page separately, and it runs one capture at a time,
so "Capture Both" fails. See
[#1189](https://github.com/We-Amp/pagespeed-optimizer/issues/1189).
[`POST /v1/capture/screenshot`](/docs/http-api/#post-v1capturescreenshot) does
not produce a screenshot either: the analysis browser's network is
locked down, so it cannot load the page and every capture currently answers
`504`.
:::

- **Capture Original** -- screenshot from origin server
- **Capture Optimized** -- screenshot through PageSpeed
- **Capture Both** -- parallel capture for instant comparison
- Three comparison modes:
  - **Slider** -- drag a divider to reveal original vs. optimized
  - **Blink** -- alternates between the two images on a timer
  - **Pixel Diff** -- highlights pixel-level differences
- **Zoom controls** -- Fit, 100%, 200%
- **Export** -- download original and optimized screenshots as PNG
- **Capture metadata** -- URL, viewport dimensions, image sizes

### Configuration (/config)

Read and modify the worker's runtime configuration.

- **Export/Import toolbar** -- export current config as `.pagespeed.json`,
  import from file, or copy non-default settings as CLI flags to clipboard
- **Config panel** -- every hot-reloadable setting (image quality, compression
  levels, viewport widths, SVG parameters, content type toggles, browser
  analysis flags, security limits) with live editing and Apply/Reset buttons
- **Config snapshots** -- save and restore named configuration snapshots for
  A/B testing different settings

:::next-release{after="2.13.0"}
**Copy CLI Flags** writes the flags in the form the worker accepts, for example
`--jpeg-quality 80`, quoted to paste into a shell after the worker command. In
a Compose `command:` list or Helm `worker.extraArgs`, make the flag and its
value two items, without the shell quotes and the backslashes at the line ends.
Settings that have no flag, such as `cache_mode`, are named next to the button;
set those in `pagespeed.json`.
:::

Changes take effect immediately via `PATCH /v1/config`. No worker restart
required.

### Metrics (/metrics)

Complete flat view of every worker metric.

- **Filterable table** -- every counter and gauge flattened from the stats
  JSON, grouped by category (Notifications, Variants, Errors, Cache,
  Processing, Quality, Browser, etc.)
- **Descriptions column** -- explains what each metric means
- **Warning highlighting** -- rows with non-zero error counts are flagged
- **Auto-refresh** -- polls `/v1/stats` every 2 seconds
- **Export JSON** -- download raw metrics for Grafana or custom dashboards

### Bandwidth savings (/savings)

Dedicated view for optimization impact measurement.

- **Summary cards** -- bytes saved, savings rate, variants written,
  compression counts, cache size
- **Savings by type table** -- HTML, CSS, JS, Image with count, average
  processing time, and estimated savings rate
- **Image format distribution** -- WebP, AVIF, JPEG, PNG with count and share
- **Measured savings** (when event stream is active) -- real byte-level
  comparison of original vs. optimized sizes across all observed variant writes
- **Reset button** -- zero the counters to measure savings over a specific
  time window
- **Export** -- JSON and CSV

### Debug console (/logs)

Real-time log streaming from the worker.

- **Source filter** -- toggle Worker, Cache, Chrome log sources
- **Level filter** -- toggle Debug, Info, Warning, Error
- **Search** -- filter logs by keyword with debounced search
- **Auto-scroll** with pause/resume and "N new" badge while paused
- **Log line details** -- timestamp, level badge, source badge, module tag
  (color-coded), message text, and optional JSON details
- **Export** -- download visible logs as TXT or JSON
- **Clear** -- wipe the log buffer

The worker maintains a ring buffer of the last 2,000 log entries. On
connection, the console receives the full buffer snapshot, then streams
new entries via `/v1/ws/logs`.

### About (/about)

System information, support, and legal links.

- **Version and uptime**
- **Support** -- states that the software is licensed under the Apache License
  2.0 and links to the support terms
- **Legal links** -- Privacy Policy and Terms of Service (inline overlay
  or external link)

## API connection

The console connects to the worker's HTTP API using the `@pagespeed/api-client`
TypeScript package, which offers:

- **REST client** -- typed GET/PATCH/POST calls for every REST API endpoint
- **WebSocket streams** -- `/v1/ws/stats` (live metrics), `/v1/ws/events`
  (real-time variant write events), `/v1/ws/logs` (log streaming)
- **Connection manager** -- automatic health polling, reconnection with
  backoff, and connection state tracking
- **Auth** -- Bearer token via first WebSocket message (not query parameter)

A TCP API with no token does not start unless `--api-no-auth` is given (loopback
only), and then every endpoint is open. On the unix socket, membership of the
socket's group is the credential. With a token and
`--api-read-open`, the allow-listed GET endpoints and the stats/events
WebSocket streams are open — except the log stream, `/v1/ws/logs`, which
still needs the token sent as its first message — while mutating operations
require authentication. The health endpoint (`/v1/health`) is always
unauthenticated. At most four WebSocket connections from one address may be
simultaneously waiting to send that first-message token before the worker
refuses further upgrades from that address (see
[Connection Limits](/docs/http-api/#connection-limits)); the console opens
two streams per browser tab, statistics and log, and an authenticated or
read-open-stream connection never counts against that limit.

The console is a self-contained single-page app — it loads no third-party
scripts, uses no external UI toolkit, and renders its time-series charts with a
lightweight built-in charting library.

## Next steps

- [HTTP API Reference](/docs/http-api/) — Full reference for the REST and WebSocket
  endpoints the console uses
- [Browser Analysis](/docs/browser-analysis/) — How headless Chrome measures
  critical CSS and checks it before a stylesheet is deferred
- [Worker configuration](/docs/worker-configuration/) — All worker flags and tuning
  options available through the config panel
- [Production Deployment](/docs/production-deployment/) — Put the worker and
  console behind nginx and lock the API port down for production
- [Troubleshooting](/docs/troubleshooting/) — Diagnose issues using the debug
  console and management socket
