---
title: 'mod_pagespeed admin console'
description: 'mod_pagespeed admin console: alerts, statistics, cache inspection, message history and config, with setup and access control for nginx, Apache and IIS.'
order: 52
group: 'Operate'
lastUpdated: 2026-12-26
---

:::tip[Live console]
See it running: [the live console on our own sites](https://we-amp.com/pagespeed_global_admin/). A console is normally private; ours is public on purpose.
:::

## Overview

mod_pagespeed includes built-in admin pages for monitoring, configuration inspection, and cache management. Access them at `/pagespeed_admin/` on your server.

Two endpoints are exposed: `/pagespeed_admin` is the per-vhost admin handler, and `/pagespeed_global_admin` is the process-wide handler. Both are read-write (cache purge) and warrant the same access restrictions in production.

The console heads the optimizer worker's card on its Overview page "Optimizer", and its sidebar has an "Optimizer" entry for the worker's page. This page keeps those labels where it names the UI and says "worker" everywhere else; the two words mean the same process.

<img
  src="/images/console-statistics.png"
  alt="mod_pagespeed admin console Statistics table listing cache counters with a value column and a delta-since-open column, on our production sites"
  width="1440"
  height="900"
  loading="lazy"
  class="rounded-lg border border-border"
/>

:::tip[See it live]
Explore the [mod_pagespeed admin console](https://demo-httpd-1.1.modpagespeed.com/pagespeed_global_admin/#/statistics) running on our public Apache demo: live statistics, graphs, caches and histograms, no install required.
:::

## Admin pages

| Page           | URL                                           | Description                                             |
| -------------- | --------------------------------------------- | ------------------------------------------------------- |
| Overview       | `/pagespeed_admin/` (landing page)            | Module and optimizer status, savings, and alerts        |
| Savings        | `/pagespeed_admin/#/savings`                  | Bytes saved, per content type and per host              |
| URLs           | `/pagespeed_global_admin/#/urls`              | Cached URLs (whole-server console only)                 |
| URL detail     | `/pagespeed_global_admin/#/urls/detail`       | What the cache holds for one URL (opened from URLs or the Cache page) |
| Logs           | `/pagespeed_admin/#/logs`                     | Recent log messages, filterable by severity             |
| Statistics     | `/pagespeed_admin/#/statistics`               | Filter activity, cache hit rates, latency               |
| Graphs         | `/pagespeed_admin/#/graphs`                   | Statistics over time; history needs StatisticsLogging   |
| Histograms     | `/pagespeed_admin/#/histograms`               | Every histogram the module keeps, timings on one time axis |
| Cache          | `/pagespeed_admin/#/caches`                   | What the cache answered, purge, and where it is kept    |
| HTML cache (experimental) | `/pagespeed_admin/#/html-cache`    | The HTML cache report |
| Configuration  | `/pagespeed_admin/#/configuration`            | Active filters and directive values                     |
| Rule packs     | `/pagespeed_admin/#/rule-packs`               | Rule packs in use                                       |
| Optimizer status | `/pagespeed_admin/#/optimizer` (sidebar, "Optimizer") | Optimizer worker health, load and cache on one page |
| About, Help and diagnostics | (in the sidebar under "Help")    | Build/optimizer versions, the diagnostics download, documentation and legal links |

Use the `#/` form in a browser. The plain paths under `/pagespeed_admin/` (`statistics`, `config`, `histograms`, `cache`, `message_history`) answer with the JSON that the pages read, not with a page.

The console opens on the Overview page by default; the other pages are reached from the sidebar or with a [keyboard shortcut](#keyboard-shortcuts).

From 2.14.0, a whole-server console with `PublicAdminAccess on` opens on a visitor view when its address names no page. That view shows what the module and the optimizer's cache saved, and the share of requests served optimized. **Operator view** opens the full console. An address that names a page still opens that page, and a public console of a single host still opens on the Overview page.

## Setup

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

On nginx the console is off until you set a handler path: the module sets none by default, so `/pagespeed_global_admin` answers like any other URL after a fresh install. The [nginx install steps](/docs/installation-module/#native-nginx-module) turn the global console on with its restriction; this section covers every handler path.

Set the handler paths you want, then restrict each of them with nginx `location` blocks. `AdminPath`, `StatisticsPath`, `MessagesPath` and `ConsolePath` can be set in a `server` block. `GlobalAdminPath` and `GlobalStatisticsPath` can only be set in the `http` block. With `pagespeed on` or a `FileCachePath` in the `http` block, and no `pagespeed standby;` or `pagespeed off;` there, the module is on in every `server` block, including the default server.

The restriction file holds the four admin `location` lines of the example below, and a `server` block takes them in with one `include` line. From 2.5.2 the package installs it as `/etc/nginx/snippets/pagespeed_admin_localhost.conf`; without that file, [create it](/docs/installation-module/#admin-restriction-file). A file you made earlier with the same lines, `/etc/nginx/snippets/pagespeed_admin_restrict.conf`, works as well. Every `server` block where the module is on or in standby has these lines once: it either includes the restriction file or has the example's own `location` lines for those paths, never both. A block with `pagespeed off;` needs neither. The stock default server gets them too. With the distribution's own nginx: on Debian and Ubuntu, add them inside the `server { }` block of `/etc/nginx/sites-available/default`; on Enterprise Linux, add them to `/etc/nginx/default.d/pagespeed.conf`. With nginx.org's nginx, on any distribution: add them inside the `server { }` block of `/etc/nginx/conf.d/default.conf`. Skip this for a stock server that already has them.

If you followed the install steps, keep the lines of step 5 in `/etc/nginx/conf.d/pagespeed.conf`, including `pagespeed standby;`: the module then stays on only in the `server` blocks with `pagespeed on;`. Of the example's lines for `/etc/nginx/conf.d/pagespeed.conf`, add only `GlobalStatisticsPath`. In each `server` block that already includes the restriction file, your first site too, leave out the four admin `location` lines; add the `/ngx_pagespeed_global_statistics` line, and the `location` line of each other path you set in that block.

If you did not follow the install steps, put the three `pagespeed` lines at the top of the example in `/etc/nginx/conf.d/pagespeed.conf`, which nginx reads inside its `http` block. Add the lines inside each `server` block of the example, except `listen` and `server_name`, to the `server` block that site already has. The example has its own `location` lines, so leave out the `include` line.

This example turns the module on for every site on the host:

```nginx
# In /etc/nginx/conf.d/pagespeed.conf: the three lines up to the first
# server block.
# A cache path here turns the module on in every server block, so for
# every site on this host.
pagespeed FileCachePath /var/cache/ngx_pagespeed;

# Process-wide pages: set in the http block.
pagespeed GlobalAdminPath /pagespeed_global_admin;
pagespeed GlobalStatisticsPath /ngx_pagespeed_global_statistics;

# Your site: add these lines to its existing server block.
server {
    listen 80;
    server_name <your-domain>;

    pagespeed AdminPath /pagespeed_admin;
    pagespeed StatisticsPath /ngx_pagespeed_statistics;
    pagespeed MessagesPath /ngx_pagespeed_message;
    pagespeed ConsolePath /pagespeed_console;

    # Allow localhost only; widen explicitly for ops access
    # (for example `allow 10.0.0.0/8;` before `deny all;`).
    # An admin path takes two blocks: `=` covers the page itself and
    # `^~` every page below it, ahead of any regular-expression location.
    # Leave out these four lines if this block already includes the
    # restriction file from the install steps.
    location =  /pagespeed_admin         { allow 127.0.0.1; allow ::1; deny all; }
    location ^~ /pagespeed_admin/        { allow 127.0.0.1; allow ::1; deny all; }
    location =  /pagespeed_global_admin  { allow 127.0.0.1; allow ::1; deny all; }
    location ^~ /pagespeed_global_admin/ { allow 127.0.0.1; allow ::1; deny all; }
    # The other handler paths have no pages below them: one `=` block each.
    location = /ngx_pagespeed_statistics        { allow 127.0.0.1; allow ::1; deny all; }
    location = /ngx_pagespeed_global_statistics { allow 127.0.0.1; allow ::1; deny all; }
    location = /ngx_pagespeed_message           { allow 127.0.0.1; allow ::1; deny all; }
    location = /pagespeed_console               { allow 127.0.0.1; allow ::1; deny all; }
}

# Every other server block has the blocks for the process-wide pages
# too, the stock default server included. With the distribution's own
# nginx: on Debian and Ubuntu, add them inside the server { } block of
# /etc/nginx/sites-available/default; on Enterprise Linux, add them to
# /etc/nginx/default.d/pagespeed.conf. With nginx.org's nginx, on any
# distribution: add them inside the server { } block of
# /etc/nginx/conf.d/default.conf. In a block that already includes the
# restriction file from the install steps, add only the
# /ngx_pagespeed_global_statistics line. Skip lines a block already has.
server {
    listen 80;
    server_name <your-other-domain>;

    location =  /pagespeed_global_admin         { allow 127.0.0.1; allow ::1; deny all; }
    location ^~ /pagespeed_global_admin/        { allow 127.0.0.1; allow ::1; deny all; }
    location =  /ngx_pagespeed_global_statistics { allow 127.0.0.1; allow ::1; deny all; }
}
```

- **An admin path and every page below it are one unit for access control.** Give its `=` and `^~` blocks the same rule, and add no `location` blocks for single pages below an admin path. `StatisticsPath` is a separate, smaller page, but it also answers `?config` (the configuration), `?cache`, `?histograms` and `?graphs`, so restrict it the same way as the admin path.
- **Set handler paths without a trailing slash.** A path set as `/x/` serves `/x/` and the pages below it, not `/x`, and takes one `location ^~ /x/` block.
- **Spell each path exactly as in its directive.** Matching is case-sensitive on both sides: nginx never case-folds a path, and the module selects its handlers by exact comparison too.
- **Block order does not matter for these paths.** `=` and `^~` blocks are chosen ahead of any regular-expression location, such as the one for `.pagespeed.` resources.
- **These pages are reached by their own paths only.** A request that nginx rewrites (`rewrite`) or redirects internally to one of these paths is not served by the admin, statistics, console or message pages.

The nginx packages ship the admin blocks as `/usr/share/doc/nginx-module-pagespeed/pagespeed_admin_restrict.conf.sample`. It covers the two admin paths (`AdminPath` and `GlobalAdminPath`) only; add a `location =` block for each other handler path you set. Copy it to `/etc/nginx/snippets/pagespeed_admin_restrict.conf` and `include` it from every `server` block where the module is on or in standby. The Ubuntu container images exclude `/usr/share/doc` from every package they install (`/etc/dpkg/dpkg.cfg.d/excludes`), so there the sample is missing; the snippet is then the four admin lines of the block above, which you can write to that file yourself (`sudo mkdir -p /etc/nginx/snippets` first on Enterprise Linux). From 2.5.2 the package installs the same four lines itself as `/etc/nginx/snippets/pagespeed_admin_localhost.conf`. The file is not included anywhere on its own: add `include /etc/nginx/snippets/pagespeed_admin_localhost.conf;` to each `server {}` block where the module is on or in standby. A copy you made earlier at `/etc/nginx/snippets/pagespeed_admin_restrict.conf` is left alone; include one of the two files, not both:

```nginx
location =  /pagespeed_admin         { allow 127.0.0.1; allow ::1; deny all; }
location ^~ /pagespeed_admin/        { allow 127.0.0.1; allow ::1; deny all; }
location =  /pagespeed_global_admin  { allow 127.0.0.1; allow ::1; deny all; }
location ^~ /pagespeed_global_admin/ { allow 127.0.0.1; allow ::1; deny all; }
```

**Upgrading from 1.16.0 or earlier:** after updating, replace your access rules for these pages with the blocks above, in every `server` block where the module is on or in standby. The update does not change rules that are already in your configuration. Enforce the restriction in nginx itself, not in a filter in front of it; see [URL-path ACLs are brittle](#url-path-acls-are-brittle).

Module versions before the one that made the handler lookup case-sensitive (see the changelog's security entries) matched these paths ignoring case, so a differently-cased path could reach a handler that the blocks above never saw. On such a version, guard the paths with case-insensitive regex locations instead — for example `location ~* ^/pagespeed_admin(/|$) { allow 127.0.0.1; allow ::1; deny all; }`, placed ahead of your other regular-expression locations, because nginx uses the first regular-expression location that matches — or update.

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
<Location /pagespeed_admin>
    Require local
    SetHandler pagespeed_admin
</Location>

<Location /pagespeed_global_admin>
    Require local
    SetHandler pagespeed_global_admin
</Location>
```

The Debian/Ubuntu and RHEL-family packages already ship both blocks with `Require local`, so nothing needs editing after install. To allow another address as well, add a `Require ip <address>` line inside the block.

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

The admin paths are on by default. To set them explicitly, or to change them, add the directives to your `pagespeed.config`:

```text
pagespeed AdminPath /pagespeed_admin
pagespeed GlobalAdminPath /pagespeed_global_admin
pagespeed StatisticsPath /pagespeed_statistics
pagespeed GlobalStatisticsPath /pagespeed_global_statistics
pagespeed MessagesPath /pagespeed_message
pagespeed ConsolePath /pagespeed_console
```

By default, admin pages are accessible only from `localhost`. To allow access from other hosts:

```text
pagespeed InfoUrlsLocalOnly off
```

Use this setting with caution in production — restrict access at the network level (firewall rules) when exposing admin pages to non-local clients.

### Windows Event Viewer

To write the module's warnings and errors to the Windows event log, set this in `pagespeed.config`. It is off by default:

```text
pagespeed UseEventLog on
```

Then open Event Viewer and look under **Windows Logs > Application** for entries from the source **PageSpeed**.

With the setting off, each IIS worker process writes one entry for its first warning and one for its first error, which say that event-log writing is off. Fatal errors, problems with the optimizer service and a refused HTML cache policy setting are written either way. Mistakes in `pagespeed.config`, such as an unknown directive, are not: look for them in the [message history](#message-history).

</div>

## Access control

The `*Domains` directives check the host name of the request (the `Host` header, which the client chooses). They are not authentication and do not look at the client's address. Restrict who can reach the admin pages with the web server's own rules or the network, as described under [Setup](#setup) and [URL-path ACLs are brittle](#url-path-acls-are-brittle).

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

On nginx the default is `Allow *`. Once any `Allow` is specified, requests for other host names are denied:

```nginx
pagespeed AdminDomains Allow admin.example.com;
```

To deny non-loopback clients unless a `*Domains` allowlist is configured, also set `pagespeed StrictAdminAccess on;` (off by default; see [StrictAdminAccess](/docs/configuration/#strictadminaccess)).

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

On Apache the default is `Allow *`. Once any `Allow` is specified, requests for other host names are denied:

```apache
ModPagespeedAdminDomains Allow admin.example.com
```

To deny non-loopback clients unless a `*Domains` allowlist is configured, also set `ModPagespeedStrictAdminAccess on` (off by default; see [StrictAdminAccess](/docs/configuration/#strictadminaccess)).

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

On IIS the admin pages are served to local requests only by default (`InfoUrlsLocalOnly on`). An `Allow` entry in a `*Domains` directive adds access: requests for a matching host name are served in addition to local requests. With the default, it never restricts access. This example serves the admin pages for requests to `admin.example.com`, as well as locally:

```text
pagespeed AdminDomains Allow admin.example.com
```

Keep `InfoUrlsLocalOnly on`, give such a host name only to people who may see the pages, and restrict by network address with the IIS IP restrictions or a firewall. With `InfoUrlsLocalOnly off`, the pages are served to every request unless an allowlist is set; the host name must then match it.

A request with a header that reverse proxies add, such as `X-Forwarded-For`, is not local. A proxy on the same server that adds no such header makes its visitors count as local: let it add the header, or restrict the admin paths in the proxy. For ARR, see [Admin pages behind ARR](/docs/iis-configuration/#arr-admin-pages).

</div>

Available ACL directives: `StatisticsDomains`, `GlobalStatisticsDomains`, `MessagesDomains`, `ConsoleDomains`, `AdminDomains`, `GlobalAdminDomains`. Wildcards are supported in host-name patterns.

The whole-server admin path (`GlobalAdminPath`) also serves the optimizer's cached-URL list, cached content and log to whoever can open it, with no worker token, so its access restriction is what protects them.

Whoever can open the console can also look up whether a URL is in the module's cache: on a site's own console for that site, and on the whole-server console for every site of the server. `PublicAdminAccess` does not change that. To close it, restrict who can reach the admin pages with the web server's own rules or the network.

**A console that is public on purpose.** With [`PublicAdminAccess`](/docs/configuration/#publicadminaccess) on, readers who are not on the server itself cannot purge, delete a cache entry or re-arm the HTML cache breaker: they get a 403. They also see `***` in place of the query values of URLs, which needs the optimizer of the same release or newer. The paths of URLs stay visible. `BlockPurges none`, set for the server or the site, lets everyone who can open the console purge and delete again, but not re-arm. `PURGE` requests are not restricted by this option; `BlockPurges method` refuses them for everyone. If a proxy or tunnel on the same machine serves the console, it must pass on the visitor's address, for example in `X-Forwarded-For`; nginx does not do this by default. Otherwise its visitors count as the server itself, and none of these limits apply to them. If it cannot, restrict the admin path there.

## Overview page

The console opens on the Overview page, except a [public whole-server console](#admin-pages). The page answers three questions at a glance: is the module working, is the optimizer worker healthy, and what have they saved — plus a ranked list of anything that needs attention.

The page opens with a verdict, such as "Working." or "Needs attention", and a one-line summary: "Nothing needs action", or a count such as "2 findings need action · 1 note". Below it are:

- **Figures**: "Saved by the module", "From the optimizer's cache", "Served optimized" and "Resources the module could not use".
- **Findings**: what needs attention; see [Alerts](#alerts).
- **By type**: the savings per content type.
- **Optimizer**: its state and uptime; see [Optimizer status page](#optimizer-daemon-panels).

The optimizer's savings figures (on Overview, Savings and Optimizer status) are measured in transfer bytes and include compression: a byte that gzip or Brotli saved on the wire counts the same as one an optimization filter saved. The module's rewrite savings compare a resource's size before and after rewriting. For responses served from the optimizer's cache, the console splits the saving into "Saved by compression" and "Saved by optimization", both measured against the compressed original. When the split is known for only part of the bytes, the console says for how much. An optimizer version that does not report the split shows the combined figure only. See [Admin console savings total reads lower after updating](/docs/troubleshooting/#admin-console-savings-total-reads-lower-after-updating).

### Alerts

The Overview raises alerts above the cards, ranked with errors before warnings. The console keeps these findings on every page, not only on the Overview: the sidebar shows the number that need action next to "Overview", and each finding has a **Copy finding** button that copies it with client addresses, query strings and secrets removed.

| Alert                                    | Severity | Fires when                                                                                                                  |
| ---------------------------------------- | -------- | --------------------------------------------------------------------------------------------------------------------------- |
| Optimizer health check failing | Error | One of the worker's health checks reports failure |
| Optimizer write failures                 | Error    | The optimizer's count of failed cache writes increases (usually disk pressure or a permissions problem on its cache volume) |
| Optimizer's cache not in use | Error | The optimizer answers, but the web server is not using its cache: none of the last CSS, JavaScript and image requests was served from it, the web server has not been able to open it for two minutes, `DaemonVolumePath` names a directory the optimizer has left, or the module and optimizer packages use different cache layouts |
| Optimizer not answering                  | Warning  | The worker is configured but not answering                                                                                  |
| Optimizer outdated | Warning | The optimizer is too old for this console, or too old to report the statistics it reads |
| Admin console reachable from the network | Warning  | An admin page was requested from an address other than the server itself                                                    |
| Optimizer errors                         | Warning  | The optimizer's error count increases                                                                                       |
| Origin sends compressed responses        | Warning  | The optimizer received a response it cannot optimize because the origin (or a proxy in front of it) compressed it           |
| Resources the module could not use | Warning | The module's resource-fetch-failure count increases (a failed fetch, or an answer that could not be cached); links to Logs |
| Many resource fetches fail | Warning | At least 10 of the module's resource fetches, and at least 20% of them, failed since the web server started or reloaded |
| Browser analysis stopped                 | Warning  | Browser-based analysis is enabled but the browser is not running (falls back to heuristic analysis)                         |
| Optimizer threads busy | Warning | Every worker thread was busy at each check for at least 3 minutes; new work waits |
| Optimizer connections                    | Warning  | Connections to the optimizer's management API are above 90% of its limit                                                    |
| Image work dropped under load | Warning | More images were skipped since the last refresh because the server was busy, and the skipped images are at least 10 and at least 5% of the skipped and rewritten images together |
| HTML cache breaker tripped               | Warning  | The HTML cache stopped serving stored pages for this host: its [breaker](/docs/html-cache/#the-breaker) tripped. Links to the HTML cache report |

Info-level findings follow the warnings: "This console is public by configuration", "Optimizer recently started", "Optimizer did not answer earlier", "Development build", "Warnings in the log" and "HTML cache could not serve".

An alert based on a counter (write failures, errors, fetch failures) fires only on an _increase_ between two refreshes, never on the first sample and never when a counter drops because the optimizer restarted; it then stays visible for about a minute after the last increase so a single event does not flash on and off. An alert based on a state (worker unreachable, threads busy, connections saturated) stays visible for as long as the condition holds. **Acknowledge** moves a finding to the "Acknowledged" list until its condition clears; when it happens again, it is shown again. No optimizer configured raises nothing.

## Refresh and connectivity

Each console page keeps one poller: it makes one request at a time, waiting for the previous one to settle before scheduling the next, and refreshes by itself while things are healthy. After a failed refresh the wait doubles each time, up to a maximum of one minute, and resets to normal once a refresh succeeds again. Nothing is requested while the browser tab is hidden; the page refreshes at once when the tab is shown again. Pages open in more than one tab (or an optimizer panel another tab is already reading) share a read that's already in flight rather than doubling up — a "busy" answer is not treated as a failure and simply keeps the last view on screen.

The top bar, next to the build version and the vendor link, shows the connection: **Connected**, **Not connected**, **Partly connected**, **Paused** (you paused the automatic refresh) or **Checking…**. It reflects whether the server itself answers at all — a 502/503/504 from a reverse proxy in front of the whole server counts as unreachable, and a request with no answer within 15 seconds counts as unanswered. A 502/503/504 from the optimizer worker's own proxy endpoints (`/v1/daemon/...`) does _not_ flip this to "Not connected" — that's a state of the optimizer's own page (see [Optimizer status page](#optimizer-daemon-panels)), not a connectivity problem with the server.

When the server can't be reached, a banner appears above the page: "Cannot reach the server. The console keeps trying, less often the longer this lasts", naming when the figures on screen were last refreshed, with a **Retry now** button. Retry now asks every currently open page's poller again at once (or, on a page with nothing to poll, does a single configuration read to check). Every page keeps showing its last data through an outage rather than blanking it.

### Scripts that read the console {#busy-answers}

The module answers the more expensive reads one at a time, per kind and per virtual host in each server process: the graphs data, the configuration, the message history, cache lookups and the whole-server cache listing. A request that does not get its turn is answered with status `429` and `{"success":false,"error":"busy"}`. In a script, wait a moment and ask again.

A request for graphs data returns at most 64 variables in `var_titles`, and its `granularity` is kept between 1000 (one second) and 86400000 (one day), in milliseconds.

## Scope: this host or the whole server

The per-vhost console (`/pagespeed_admin/`) and the global console (`/pagespeed_global_admin/`) show different scopes, and the console names which one you're looking at:

- **Overview:** "All virtual hosts (the whole server)" on the global console, or "This virtual host (_host_): separate from other hosts only when per-virtual-host statistics are enabled" on the per-vhost console.
- **Statistics:** "Aggregate statistics across all virtual hosts (process-wide)" globally, or "Statistics of this virtual host (_host_) — separate from other hosts only when per-virtual-host statistics are enabled" per vhost.
- **Configuration:** "Server-wide configuration (all virtual hosts)" globally, or "Configuration of this virtual host (_host_)" per vhost, and it can show either the server configuration or the options in effect for the current request.

The scope comes from the server's own configuration, read once when the console loads — not guessed from the URL — so a renamed `AdminPath` or `GlobalAdminPath` is still labeled correctly. The host named on a per-vhost console is that virtual host's own configured name and port; where the server context has no name of its own (the main server on a stock install), the console shows the host name the browser used to reach it instead of a placeholder.

### Optimizer savings per site

With an optimizer that reports serve savings per host, the whole-server console lists the optimizer's savings per site, and a per-host console shows its own site's figures. Each optimized response is counted under a host name your server configuration lists for the site that served it: the request's host when it is one of the site's exact names (`ServerName` or an exact `ServerAlias` on Apache, a `server_name` entry on nginx), otherwise the site's own primary name. A request that reached a site through a wildcard alias, a regular expression, or because the site is the default one counts under that site's name; a host name a visitor sends is never listed on its own. A site reached under several exact names has one row per name used, and a per-host console shows the row of the name it was opened under.

On Apache a site is listed under its `ServerName` only when its configuration states one: a virtual host — or the main server — without a `ServerName` of its own has its serves counted under "other", whatever name the server derives for it (requests for one of its exact `ServerAlias` names still count under that name). The same holds for an nginx `server` block with `server_name _;` or with only wildcard and regular-expression names. Give each virtual host its own `ServerName` to have it listed.

A per-host console sees only its own site's row, with every other site's serves added to "other" so the figures still add up, and only its own site's cache cooldowns; the whole-server console sees every site. On IIS every serve is counted under "other" for now, and IIS and Envoy per-host consoles show no per-site row and list no cooldowns.

## Statistics

Statistics are enabled by default and required for features like image rewrite concurrency limiting and background fetch rate limiting. Do not disable them.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

Put these lines in the `http` block, for example in `/etc/nginx/conf.d/pagespeed.conf`. nginx rejects `UsePerVHostStatistics` in a `server` block. Every `server` block then needs a `pagespeed FileCachePath`, or nginx does not start: [step 5 of the nginx install](/docs/installation-module/#native-nginx-module) sets one for all of them.

```nginx
pagespeed Statistics on;
pagespeed UsePerVHostStatistics on;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedStatistics on
ModPagespeedUsePerVHostStatistics on
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed Statistics on
```

On IIS every site always has its own statistics; `UsePerVHostStatistics` has no effect there (the module logs a warning and ignores it). Whole-server statistics are at `/pagespeed_global_admin/#/statistics`.

</div>

`UsePerVHostStatistics` enables per-virtual-host stats while still exposing aggregates at the global admin path.

To collect the statistics in Prometheus, add `?format=prometheus` to the statistics page (since 2.14.0); see [Prometheus metrics of the module](/docs/monitoring/#module-prometheus-metrics).

### Why files are not optimized {#why-not-optimized}

These counters on the Statistics page say why the module left a file alone. Look at how fast a number grows, not only at its size.

| Counter | What it counts | What to do |
| --- | --- | --- |
| `resource_url_domain_rejections` | Files on a host that is not authorized, or excluded with `Disallow` | Add a [`Domain`](/docs/domain-configuration/#domain-authorization) line if the host is yours |
| `num_resource_fetch_failures` | Files the module could not fetch, or fetched but cannot use: an error status, not cacheable, or empty | First open the file's URL and check its status and `Cache-Control` header. If they are fine, check DNS, the firewall, TLS certificates and [SELinux](/docs/troubleshooting/#selinux-blocks-mod_pagespeed) on the server |
| `num_cache_control_not_rewritable_resources` | Files it may not or cannot use: a failed fetch, an error status, not cacheable (`private`, `no-store`), `no-transform`, or empty. One file can count several times. | Check the status and the `Cache-Control` header of the original file |
| `css_filter_parse_failures` | Stylesheets with syntax the module could not read | Look for `CSS parsing error in` in the log, which names the file |
| `javascript_minification_failures` | Scripts it could not minify; they are served as they are | Look for `Javascript minification failed` in the log |
| `image_rewrites_dropped_nosaving_resize`, `image_rewrites_dropped_nosaving_noresize` | Images that would not get smaller | Nothing: the original is already small |
| `image_rewrites_dropped_decode_failure` | Optimized image URLs whose name could not be decoded | Look in the access log for damaged or made-up `.pagespeed.` URLs |
| `image_rewrites_dropped_due_to_load` | Images skipped because the server was busy | Nothing if it happens now and then; they are tried again later |

nginx shows the CSS message only with `error_log ... warn;` and the JavaScript message only with `error_log ... info;`. Apache shows the JavaScript message only with `LogLevel info`.

Some other counters on that page look like failures but also count normal events: see [Failure counts that are often harmless](/docs/monitoring/#harmless-failures).

## Savings statistics {#savings-statistics}

Since 2.11.0 the statistics page (`/pagespeed_admin/statistics`) and the Statistics and Savings pages of the console report byte savings for images, CSS and JavaScript as two kinds of numbers. They answer different questions and are never added together.

**Rewrite-time savings** grow once per resource, when it is optimized. Serving the optimized file afterwards, a thousand times or from the cache after a restart, adds nothing, so on a site with a warm cache these figures stand still. They measure optimization work, not what visitors received.

| Variable | Counts |
| --- | --- |
| `image_rewrite_total_bytes_saved`, `image_rewrite_total_original_bytes` | images |
| `css_filter_total_bytes_saved`, `css_filter_total_original_bytes` | stylesheets |
| `javascript_total_bytes_saved`, `javascript_total_original_bytes` | script files |

Inline scripts have their own pair, `javascript_inline_total_bytes_saved` and `javascript_inline_total_original_bytes`. An inline script is minified each time its page is rewritten, so that pair grows with every page view.

**Savings in delivery** grow each time an optimized response is sent, from the cache as well. Each type has a pair: the size of the originals behind the responses sent, and the size sent. The saving is the first minus the second.

| Variable | Counts |
| --- | --- |
| `image_served_original_bytes`, `image_served_optimized_bytes` | images optimized by the web server |
| `css_served_original_bytes`, `css_served_optimized_bytes` | stylesheets optimized by the web server |
| `javascript_served_original_bytes`, `javascript_served_optimized_bytes` | scripts minified by the web server |
| `ipro_daemon_served_image_original_bytes`, `ipro_daemon_served_image_optimized_bytes` | images answered from the optimizer cache |
| `ipro_daemon_served_css_original_bytes`, `ipro_daemon_served_css_optimized_bytes` | stylesheets answered from the optimizer cache |
| `ipro_daemon_served_js_original_bytes`, `ipro_daemon_served_js_optimized_bytes` | scripts answered from the optimizer cache |

A response is answered either by the web server's own rewriting or from the optimizer cache, never both. The first family is measured before compression. The second is measured against the original in the same encoding as the response, so with `DaemonServeStoredEncodings` on and a stored compressed copy sent, both sizes are sizes after compression. Envoy does not answer from the optimizer cache, so the second family stays at zero there.

What is counted: a `GET` answered with status 200 and the whole optimized body. Not counted:

- other methods, responses that are not a 200 (such as a 304), and requests with a `Range` header;
- the module's own fetches of a resource it loads to optimize it;
- responses that fall back to the unoptimized resource, because the optimized version was not ready or could not be made smaller;
- combinations of files that were not optimized first, and inlined resources or resources whose URL was only rewritten for longer caching: these save requests, not bytes.

An optimized response that is larger than its original is counted as it is, so a type can show a negative saving. A response answered by a browser cache or a CDN never reaches these counters, so they are a lower bound on what visitors saved.

Every statistics variable starts again from zero when the web server restarts or reloads. The **Savings ledger** on the Savings page says since when each figure counts, and shows "too early for figures" instead of a percentage for the first 15 minutes. To keep a history across restarts, set `StatisticsLogging on` and a writable `LogDir`; the ledger can then also show the recorded history. The rewrite-time numbers are under **How these figures are counted**, as **Rewrite-time savings**.

Upgrading to 2.11.0 starts the caches cold once: entries stored by earlier versions are not used, in the module's cache and in the optimizer's cache, so every resource is fetched and optimized again the first time it is needed. Nothing needs to be done; update the optimizer and the web server module together.

## Cache page {#cache-page}

The Cache page (`/pagespeed_admin/#/caches`, "Cache" in the sidebar) covers both caches a server can use: the optimizer's cache, which holds the HTML cache's stored pages and the optimizer's optimized files, and the module's cache. The console calls the module's cache the rewrite cache: its rewrite results are the metadata cache, kept in shared memory and in the cache file under `FileCachePath` (see [What the module keeps, and where](/docs/cache-configuration/#what-the-module-keeps-and-where)). The page has three views:

- **Summary** (`#/caches`): what the cache answered since the web server started, one row per feature. Under "Kept in the optimizer's cache" are HTML cache (experimental) and In-place optimization; under "Kept in the module's cache (FileCachePath)" is "Rewritten files and their inputs". Each row is counted in its own unit, so there is no single cache hit rate and the rows do not add up to one. A page served from the HTML cache is still rewritten, so it also uses the rewrite results. The HTML cache row's name opens the HTML cache report; when the HTML cache is off or report-only, the row says so. With no optimizer configured, a line says that the HTML cache and the optimizer's cache are not in use, and there is no HTML cache row.
- **Purge** (`#/caches?view=purge`): purge one URL or the entire cache. The view says what a purge clears before you send it, and the result line says what each part did. For a URL: its rewritten copy and rewrite results cleared, then its stored page and optimized files cleared, none stored, not cleared or could not be cleared; a URL whose host is on another cache path of the server is sent to that host's console. For the entire cache: the rewrite cache and the stored pages cleared, and optimized files not removed yet, though a page or file stored before the purge is never served again. What each kind of purge clears and leaves is under [What a purge clears](/docs/cache-configuration/#what-a-purge-clears). Purging the entire cache is offered on the whole-server console only.
- **Storage** (`#/caches?view=storage`): where the cache is kept and how each part is sized: the optimizer's cache file, the module's cache file for each cache path, the shared-memory metadata cache and, when one is configured, memcached or Redis. The size column is "Size the cache file reports". The **Overwrites** column reads "Has wrapped" or "Not wrapped yet": a cache file is written as a ring, and old entries are overwritten when it wraps. That is normal on a busy server. Below the table, the lookups for rewrite results and page properties are split by where they were answered: memory, disk or neither.

### HTML cache report

The HTML cache report, titled "HTML cache (experimental)", has its own entry in the sidebar. The first row of the Cache page's Summary and `g` then `t` open it too. It shows the HTML cache's mode, what happened to HTML pages and why pages were not served or stored, how quickly pages were answered, the current settings, the breaker's state, and every HTML cache counter under "All counters". When the breaker has tripped, the report's "Circuit breaker" card shows when and why, and offers **Re-arm**. When it tripped because a stored page could have been answered to another client, re-arming also purges the site's stored pages. On a console that is public by configuration, the card offers no Re-arm and links to [The breaker](/docs/html-cache/#the-breaker), which gives the steps to re-arm from the server itself.

### URL detail

A URL's page (from the URL list, or the Cache page's "Inspect a URL" form) is titled with the URL itself. Its card **What the cache holds for this URL** has four rows, each led by its state: Stored page and Optimized files, from the optimizer's record of the URL, and Rewrite result and Rewritten file, from the module's lookup. The module answers only for rewritten URLs, so for any other URL those two rows say so. On a rewritten URL the Rewrite result row has **Look up as**: desktop, phone or a custom `User-Agent`; the module's lookup is then sent with that `User-Agent`. **Copy this answer** copies what the page says about the URL, with the same redaction as a copied finding.

### Raw counters {#cache-telemetry}

Under the Storage view, the raw counters list the observability counters of each Cyclone Cache (to size the cache from them, see [Size the cache](/docs/cache-configuration/#size-the-cache)):

- **Scope** — hit, read and eviction counts are for the server process that answered, since it started; entries, size and write buffer wraps are for the whole cache file. The statistics page shows totals for all processes.
- **Current entries / Current size bytes** — how full the cache is.
- **RAM cache bytes / RAM cache hits / RAM cache misses** — activity of the optional RAM tier (`CycloneRamCacheKb`).
- **Reads served (RAM + disk)** — every read the cache served, whether the RAM tier or the disk volume answered; the cache does not count misses, so no misses row is shown.
- **Evictions / Tag collision evictions / Bucket full evictions** — entries displaced by capacity pressure, by a key colliding with another entry's, or by the directory bucket the entry maps to being full.
- **Write buffer wraps / Wraps deferred by lease / Writes dropped by lease / Wraps forced past lease** — write-buffer turnover and how zero-copy serving interacts with it; sustained deferred or dropped counts indicate a cache that is too small for its write rate.
- **Resets under degraded gate / Resets gate verified** — times the cache was reset, split by whether the cache could confirm that no other process still had it open.

The statistics page also has counters for zero-copy serving (all 0 while the feature is off): `zerocopy_serve_aliased`, `zerocopy_serve_copied_out`, `zerocopy_serve_renew_fail_reset`, `zerocopy_serve_aborted`, and `zerocopy_serve_ring_refills`. A persistently nonzero `zerocopy_serve_renew_fail_reset` rate is the signal that a cache stripe is hot enough to warrant tuning; see [Caching](/docs/cache-modes/#zero-copy-serving) for the zero-copy options.

## Optimizer status page {#optimizer-daemon-panels}

When a server is set up with the optimizer worker (see [Caching](/docs/cache-modes/) for `DaemonSocketPath` and `DaemonVolumePath`), the sidebar has an "Optimizer" entry. It opens the page "Optimizer status", read through the module's read-only `/v1/daemon/` proxy. The page has three tabs:

- **Status**: the optimizer's version, uptime and health checks, browser analysis, how busy its threads and connections are, and how many notifications came in from the web server.
- **Optimizer's cache**: the number of entries, the cache size, the optimizer's own count per content type, and **URLs on hold**: each URL the optimizer is holding back, why, and for how much longer.
- **Work**: the optimized copies written, per type, and what the optimizer declined or had trouble with.

The retired `Daemon Status`, `Daemon Cache` and `Daemon Back-pressure` routes redirect to this page: `#/daemon/status` opens it, `#/daemon/cache` opens its Optimizer's cache tab and `#/daemon/back-pressure` opens the load part of its Status tab, so old bookmarks and documentation links keep working.

The worker is an optional companion, so a section with nothing to show renders an honest empty state rather than an error, naming why:

- **not configured on this server** — this server has no optimizer API connection: its `DaemonApiSocketPath` is empty, or the port (IIS) has none. On nginx and Apache `DaemonApiSocketPath` defaults to `/run/pagespeed-optimizer/api.sock`, so the state appears there only when you clear it; the module optimizes on its own.
- **unreachable** — the worker is configured but the module can't reach it right now; the module keeps serving pages without it.
- **this optimizer version does not provide this panel** — an older optimizer build that predates the endpoint this console reads. Update the optimizer package.

None of these states raise the [connection banner](#refresh-and-connectivity) or flip the top bar to "Not connected" — only the module's own web server being unreachable does that. The Overview page's optimizer card summarizes the same states as Not configured, Not answering, Outdated, or Checking (transient — the next refresh tries again).

## Graphs {#console}

The Graphs page ("Graphs" in the sidebar's top group) plots statistics over time. Without a logged history it draws what it reads while the page is open; to keep history, turn on `StatisticsLogging`:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed StatisticsLogging on;
pagespeed LogDir /var/log/pagespeed;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedStatisticsLogging on
ModPagespeedLogDir /var/log/pagespeed
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed StatisticsLogging on
pagespeed LogDir %ProgramData%\We-Amp\PageSpeed\Logs
```

The log directory must be writable by the IIS app pool identity.

</div>

### Graphs empty states

When the logged history has nothing to draw, the Graphs page says why above the graphs:

- **No logged history** — `StatisticsLogging` is off, or has not written a sample yet. The graphs start when the page opens and grow while it stays open; turn on `StatisticsLogging` to keep history (samples are written every `StatisticsLoggingIntervalMs`).
- **No logged samples in this time range** — the log has samples, just none in the selected range; the graphs draw what the page reads while it is open. Choose a longer range for logged history. On the whole-server console with per-virtual-host statistics on, the whole-server log stops receiving samples, and the page links to each host's own graphs.
- **This build does not serve graphs data** — the server has no graphs endpoint; the [Statistics](#statistics) page still shows the current counters.

## Logs page {#message-history}

The Logs page shows the recent log messages the module keeps in memory. Set the message buffer size to enable it:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

Put this line in the `http` block, for example in `/etc/nginx/conf.d/pagespeed.conf`. In a `server` block the module ignores it and nginx logs a warning. Every `server` block then needs a `pagespeed FileCachePath`, or nginx does not start: [step 5 of the nginx install](/docs/installation-module/#native-nginx-module) sets one for all of them.

```nginx
pagespeed MessageBufferSize 100000;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMessageBufferSize 100000
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MessageBufferSize 100000
```

The Logs page (`/pagespeed_global_admin/#/logs`) shows the messages of the application you open it on, from the worker process that answers the request. The history starts empty after an application pool recycle and after a configuration change. See [Statistics and messages per worker process](/docs/iis-configuration/#per-worker-process).

</div>

The default is 0 (disabled) on nginx and Apache (the Apache package sets 100000), and 131072 on IIS and Envoy.

### Repeated messages

- An info message that comes back unchanged is kept at most once a minute. The next one that is kept ends with `(repeated N times)`. Warnings and errors are all kept, and the server's error log is not affected.
- The warning "intended for loopback" means that the admin pages were opened from another machine. Each server process logs it once per kind of page, so it can come back when the server starts new processes. Check that the pages are restricted as under [Setup](#setup).

### Filtering by severity

The Logs page has a severity filter (Fatal, Error, Warning, Info, Debug) with a live count of each, and shows the most recent messages first. A link of the form `#/logs?level=warning` opens Logs already filtered to that severity and anything more severe (`#/logs?level=error` shows fatal and error only, and so on); without a level, the page shows warnings and worse; an unrecognized level shows everything. The Overview page's fetch-failures figure and its "Resources the module could not use" alert both open Logs this way, preset to warnings and worse. The filter is a starting point, not a lock: change or clear it from the page once it's open (a "Show all" link is always there when a level is preset).

## Views turned off on this console {#views-turned-off}

From 2.7.0, a web server or proxy in front of the console can refuse some of its read-only views: a `location` block that denies the path, a WAF rule, or an access rule. When a view answers 401, 403, 404 or 410, the console no longer shows an error. The affected page (Logs, Configuration, URLs, a URL's detail view, Rule packs, and the message-log findings on Overview) shows a card that reads "Not available on this console. The server administrator has turned this view off." with a link to this page.

A view refused with 401, 403 or 410 stays off until you reload the console, or until the console reconnects after losing the server. While it is off the console does not ask for it again, and shows no error or reconnect banner. A refusal of a single entry, such as one cache entry or one URL's variants, shows the card for that entry only. A sidebar entry gets a muted "off" marker once every view its page reads is refused. To turn a view back on, lift the restriction in the web server or proxy and reload the console. This is a state of the view, not a fault in the module.

## URL-path ACLs are brittle

A WAF, CDN rule or other filter in front of the web server that blocks the admin pages by matching the text of the URL can be bypassed: the filter and the web server do not always read a request as the same path. Restrict access where the web server itself decides which page a request reaches:

- **nginx:** `location =` and `location ^~` blocks for each handler path, in every `server` block where the module is on or in standby (see [Setup](#setup)).
- **Apache:** a `<Location>` block that carries both the restriction and the `SetHandler`.
- **IIS:** the module's own `InfoUrlsLocalOnly` check (on by default).

A filter in front of the server can add to that restriction, but should not replace it.

## Keyboard shortcuts

Press `?` (or the **?** button in the top bar) to open the shortcut list. None of these fire while typing in a field, or with Ctrl, Alt, or Cmd held, so they never collide with browser or assistive-technology shortcuts.

| Key          | Action                                                                                          |
| ------------ | ----------------------------------------------------------------------------------------------- |
| `?`          | Show the keyboard shortcuts dialog                                                              |
| `r`          | Refresh the current page's data now (About and Help and diagnostics have nothing to refresh) |
| `/`          | Jump to the page's search box                                                                   |
| `g` then `o` | Go to Overview                                                                                  |
| `g` then `v` | Go to Savings                                                                                   |
| `g` then `u` | Go to URLs (whole-server console only)                                                          |
| `g` then `s` | Go to Statistics                                                                                |
| `g` then `c` | Go to Configuration                                                                             |
| `g` then `p` | Go to Rule packs                                                                                |
| `g` then `h` | Go to Histograms                                                                                |
| `g` then `a` | Go to Cache                                                                                     |
| `g` then `t` | Go to the HTML cache report                                                                     |
| `g` then `m` | Go to Logs, showing the module's messages                                                       |
| `g` then `l` | Go to Logs                                                                                      |
| `g` then `g` | Go to Graphs                                                                                    |
| `g` then `d` | Go to Optimizer status                                                                          |
| `Esc`        | Close the shortcuts dialog                                                                      |

`g` starts a two-key sequence: press it, then the page's letter within about a second and a half, or the sequence is dropped.

## Accessibility

The console is built to work with a keyboard or a screen reader, not just a mouse:

- **Navigation:** the sidebar has an unlabelled top group (Overview, Savings, Graphs, URLs, Cache, HTML cache, Logs), then Optimizer, then the groups Module and Help; each item is a real link that marks the current page, and a "Skip to content" control leads the tab order. Moving to a new page puts focus on its heading and names the page in the browser tab title. Every interactive control shows a visible focus ring, headings don't skip levels, and an error that leaves a page empty is announced to assistive technology. If the initial configuration read fails when the console first opens, it's retried automatically once the connection to the server is next seen restored.
- **Tables:** sortable column headers (on Statistics and in a URL's variants table) are real buttons that announce the current sort order; each histogram row is a tab stop, so a histogram can be chosen from the keyboard as well as the mouse.
- **Tabs:** the Cache page's views (Summary, Purge, Storage) are proper tabs that work with the arrow keys; on a server where cache purging is off, the page explains how to turn purging on instead of offering a purge.
- **Color schemes:** both the light and the dark theme meet the WCAG AA contrast ratio for secondary text (timestamps, hints, empty states, table headers), warning and success text, and links — including the Overview page's "All statistics" and "Optimizer status" links and an alert's "Details" link, which previously used the browser's default link color and were too faint against the dark background. Every console page passes an automated accessibility check in both color schemes.

## Important notes

- `pagespeed_admin` and `pagespeed_global_admin` are read-write (can purge the cache and re-arm the HTML cache breaker). Other handlers are read-only.
- Always restrict admin page access in production.

## See also

- [Caching](/docs/cache-modes/#purge-via-admin-page) — cache purging via the admin interface
- [Flush and purge](/docs/cache-configuration/#flush-and-purge) — what a purge clears and what it leaves
- [The breaker](/docs/html-cache/#the-breaker) — the HTML cache breaker, and re-arming it on a public console
- [Configuration](/docs/configuration/) — general configuration reference
