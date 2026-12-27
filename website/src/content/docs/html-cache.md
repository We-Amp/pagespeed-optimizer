---
title: 'HTML cache for AI agents'
description: 'Operator guide to the experimental HTML cache: report-only first, then Markdown variants for agents, what is stored and served, purging and counters.'
order: 60.5
group: 'Agents'
menu: true
lastUpdated: 2026-12-27
---

This page is the operator guide to the module's HTML cache in `serve-variants`
mode. `serve-cached-html` (Apache and nginx), which also answers HTML requests
from the stored page, needs the same setup steps and stores pages under the
same rules; what it adds (its scope, its age cap and its cookie policy) is in
[Serve stored pages from the module](/docs/agent-optimize/#serve-stored-pages-from-the-module-apache-and-nginx).
For how agent optimization works as a whole, see
[Serve Markdown to AI agents](/docs/agent-optimize/).

> **Experimental.** The HTML cache (`DaemonHtmlCache` and the
> `DaemonHtmlCache*` settings) is experimental: its behaviour, counters and
> decision log may change between releases.

`DaemonHtmlCache serve-variants` lets Apache, nginx and IIS keep a copy of each
HTML page they serve and answer a request that prefers `text/markdown` with a
Markdown copy of that page, at the same URL. Browsers, search engines and every
request that does not ask for Markdown keep getting the HTML page.

The HTML cache is off by default, and serving is opt-in: nothing is stored or
served unless every step in [Turn it on](#turn-it-on) is done. The safe first step is
`report-only`, which only counts and logs (see [First step: report-only](#first-step-report-only)
below), and `off` turns the HTML cache off entirely.

On IIS the notes in the [IIS section](#iis) below apply. To treat some paths
differently, see [HTML cache rules per path](/docs/html-cache-path-rules/).

## First step: report-only

`DaemonHtmlCache` is `off` by default on Apache, nginx and IIS. Set
`report-only` first to see what could be cached:

```apache
ModPagespeedDaemonHtmlCache report-only
```

```nginx
pagespeed DaemonHtmlCache report-only;
```

On IIS, in the configuration file: `pagespeed DaemonHtmlCache report-only`.

- **What it does.** With an optimizer library that publishes the HTML store
  policy (C API minor version 14 or later), it judges each HTML response the module
  rewrites (a `200` with a body, not a `HEAD`) and counts whether the policy
  would store it (`daemon_html_evaluated`, `daemon_html_would_store`,
  `daemon_html_refused_<reason>`). It never stores or serves anything, never
  changes a response or its headers, and sends nothing to the optimizer
  worker. Without such a library it does nothing at all: no
  per-request work, no counters, no log line.
- **What it costs** once turned on, on Apache, nginx and IIS with such a
  library:
  - For every request the module handles, images and stylesheets included:
    the request's `User-Agent` is classified against the built-in list of AI
    agent tokens and counted in `daemon_html_agent_class_*`; on nginx the main
    request's URL is parsed and its host checked; on Apache the
    handler, file, path info and query of the request are noted; on IIS
    the URL the request executes is read.
  - For each HTML response the module rewrites: the request's facts and the
    response's header lines are copied (as the origin sent them and as the
    server sends them; on Apache also a baseline, and a small per-response
    object is allocated), up to the first 64 KiB of the body is copied, and
    the library classifies the response. With C API minor version 15 or later the request
    policy (credentials, request headers, path) is also evaluated and the body
    is scanned for the values of listed analytics cookies the request carries.
  - Where `LogDir` is set, a decision log is written to
    `<LogDir>/daemon-html/decisions-YYYY-MM-DD.jsonl` (UTC date), at most 100
    lines per second per server process and about 50 MB per day, and day
    files are kept for 14 days, so at most about 700 MB per `LogDir`.
    Turning the mode off stops new lines but leaves the existing day files
    in place. Without `LogDir` the server logs a warning that the decision
    log is off.
  - The daily cap is shared by every server process and virtual host that
    writes to that `LogDir`. A burst of traffic can reach it early in the
    day, and that day's later decisions are then dropped: disk use stays
    bounded, and the drops (like those over the per-second limit) count in
    `daemon_html_log_dropped`.
  - Each decision line records the request's host and path. The path is cut
    at the query string, a fragment or `;` parameters, which are never
    written, but it is still a record of what was requested: treat the
    decision log like an access log.
- **Serving** (`serve-variants`, `serve-cached-html`) needs an optimizer
  library with C API minor version 15 or later; see [What you need](#what-you-need) below.

From 2.13.0 the `daemon_html_agent_class_*` counters are no longer part of
the HTML cache's work. They count only `200` HTML pages and Markdown answers, on
every server, with or without an optimizer library and whatever
`DaemonHtmlCache` says. See [Agent traffic](/docs/monitoring/#agent-traffic).

## What you need

The module alone does not produce the Markdown copy. A worker does, and the
module and the worker have to agree:

- The optimizer library installed with the module must publish C API minor version 15 or
  later, on every server. `pagespeed-optimizer` 2.11.0 is the first release
  whose library publishes C API minor versions 15 and 16. Each stored page is bound to the target the request
  ran (on Apache the handler, file, path info and query; on IIS the URL after
  URL Rewrite) and carries the record of the policy it was stored under, which
  needs it. With an older library the module logs one warning and stays in
  `report-only`: nothing is stored or served, Markdown copies included.
- The optimizer worker must run with `--agent-optimize`, and its `--html-mode`
  must not be `off`; the default, `full`, works. A module or optimizer from
  before 2.12.0 needs `--html-mode markdown-static` (or `markdown-rendered`).
  `html_mode` is a setting of the whole worker, not of one site. The worker
  derives the copy from the stored page alone: no browser runs and no request
  leaves the worker. In the Docker images, set `PAGESPEED_AGENT_OPTIMIZE=true`
  and leave `PAGESPEED_HTML_MODE` unset; in the Helm chart, pass
  `--agent-optimize` in `worker.extraArgs`. Use images from 2.13.0 or later:
  earlier images do not pass arguments through, and the earlier quick-start
  image ignores the variable. If the module is from before 2.12.0, also set
  `PAGESPEED_HTML_MODE=markdown-static`, or in the Helm chart add `--html-mode`
  and `markdown-static` to `worker.extraArgs`.
- The module needs `AgentOptimize on` and `DaemonHtmlCache serve-variants`.
  Neither turns the other on.
- `LogDir` is optional. Without it there is no decision log, but serving works.
- nginx must be 1.13.10 or later.

With the module and the optimizer both on 2.12.0 or later, `html_mode` governs only
the optimizer's own nginx front, so a worker that also serves that front keeps
optimizing its HTML in `full`. A new module next to an older worker, or an older
optimizer library, still asks for a Markdown mode.

### What is missing, and how to fix it {#what-is-missing}

When serving is off, the module logs one line for each missing piece, with the
fix:

```text
DaemonHtmlCache: agent serving is off: <what>; fix: <fix>
```

Two pieces have a line in other words: a `LogDir` that is not set, and an optimizer
library that is one version too old.

The admin console's HTML cache report shows the pieces of the last 10 minutes
under "Serving is off because". Each piece also has a statistic,
`daemon_html_serve_gap_<code>`: the time, in Unix seconds, it was last seen. Only
a time in the last 10 minutes counts; an older one is solved, or the site had no
traffic. `restart_order` has no statistic and no log line: only `pagespeed-doctor`
reports it.

| Code | What to do |
|---|---|
| `library_missing` | Install `pagespeed-optimizer`, set `DaemonSocketPath`, then restart the web server. |
| `library_below_1_15` | Upgrade `pagespeed-optimizer` and restart it. Then restart the web server; a reload is not enough. |
| `module_agent_optimize_off` | Add `AgentOptimize on` in the `server` block or virtual host of the site. |
| `module_report_only` | Nothing is wrong: `DaemonHtmlCache` is `report-only`. Set `serve-variants` when you are ready. |
| `worker_config_missing` | Start the optimizer, and check that `DaemonVolumePath` names the directory it uses. |
| `worker_agent_optimize_off` | Start the optimizer with `--agent-optimize`. |
| `worker_html_mode` | Upgrade `pagespeed-optimizer`, and do not set `--html-mode off`. |
| `policy_rule_refused` | Correct the [`DaemonHtmlCachePolicy`](/docs/html-cache-path-rules/) line that the log names, then restart. Until then nothing is stored or served. This happens on IIS; Apache and nginx [refuse such a line](/docs/html-cache-path-rules/#check-a-rule-before-you-use-it) in the config test. |
| `logdir_unset` | Serving works. Set `LogDir` if you want the decision log. |
| `restart_order` | The web server or the optimizer still runs files from before an upgrade, so serving can stop. Restart the optimizer, then restart the web server; a reload is not enough. |

`pagespeed-doctor` [checks the same chain](/docs/pagespeed-doctor/#what-it-checks)
on Apache and nginx.

## Turn it on

Do the steps in this order.

1. Install the optimizer and restart it before you reload the web server. A
   worker from before 2.11.0 refuses the module's notifications.
2. Start the worker with `--agent-optimize`. Before 2.12.0, set the HTML mode as
   well, as described above.
3. Set `report-only` first, with `AgentOptimize on`, and let traffic run:

   Apache. Set both directives in the `VirtualHost`. At server level they work
   only for virtual hosts that have a PageSpeed directive of their own, such as
   `ModPagespeed on`. Inside `<Location>`, `<Directory>` or `.htaccess`,
   `AgentOptimize on` does not turn serving on. To keep
   private pages such as `/account/` out, see [Keep a path out](#keep-a-path-out)
   before you go on.

   The two directives for this step:

   ```apache
   ModPagespeedAgentOptimize on
   ModPagespeedDaemonHtmlCache report-only
   ```

   nginx, in the `server` block (or `http`):

   ```nginx
   pagespeed AgentOptimize on;
   pagespeed DaemonHtmlCache report-only;
   ```

   In `report-only` nothing a client receives changes. Each HTML response is
   judged and counted: `daemon_html_would_store` against
   `daemon_html_refused_<reason>`, and the decision log in
   `<LogDir>/daemon-html`
   gives the reason for each page. Read them before going on. If most of your
   pages are refused for `no_lifetime`, `vary`, `headers` or `private`, they
   would gain nothing from `serve-variants`.
4. Change the value to `serve-variants` and reload. The log then says that the
   optimizer library and worker allow serving. If they do not, the module logs
   [what is missing](#what-is-missing) each time that state
   changes, and keeps running as `report-only`;
   `daemon_html_serve_unavailable` counts the HTML responses seen in that
   state.
5. Check with a `GET` that prefers Markdown:

   ```sh
   curl -s -o /dev/null -D - -H 'Accept: text/markdown' https://example.com/page
   ```

   The first `GET` for a page gets HTML: it stores the page, and the worker then
   derives the copy. Repeat the request after a few seconds; it then gets
   `Content-Type: text/markdown`. A `HEAD` request never stores a page, so do
   not use `curl -I` for this check.

`DaemonHtmlMaxBytes` (default 5 MiB) is the largest HTML body that is stored.
To switch back, set `DaemonHtmlCache report-only` and reload, or `off` (the
default) to stop the report too; either is the kill switch.

### Keep a path out

For private pages, the safest way is that your application sends
`Cache-Control: private` or `no-store` with them: such a page is never stored.
A copy from before you added the header can still be answered until it expires, so
[purge](#purging) those pages.

You can also use a [path rule](/docs/html-cache-path-rules/#keep-paths-out) with `off`. It looks
at the address the visitor asked for, so it also works when your site sends every
page to `index.php`:

```apache
ModPagespeedDaemonHtmlCachePolicy /account* off
```

```nginx
pagespeed DaemonHtmlCachePolicy /account* off;
```

Pages that were stored earlier are not answered while the rule is there.

These rules need 2.13.0 or later. In 2.12.0 and earlier, use
`ModPagespeedDisallow "*/account*"` in the virtual host, not inside `<Location>`. It
matches the full URL, so start the pattern with `*`. It also turns off all other
optimization for these pages.

You can also turn `AgentOptimize` off for a location or directory. Then the
location where the request **ends** decides. If your site sends `/account/` to
`/index.php`, as WordPress, Drupal and Laravel do, turning it off for `/account/`
does **not** keep the page out.

### Pages with restricted parts {#restricted-parts}

:::warning[Keep the whole page out if not every visitor may see all of it]
If a page contains a part that not every visitor may see, for example a
server-side include with its own access rule, keep the whole page out of the HTML
cache. A setting on the part alone does not keep the page out. The same goes for a
CDN or another shared cache in front of your server.
:::

Do one of these:

- **Add a [path rule](/docs/html-cache-path-rules/#where-rules-go) with `off`** (from
  2.13.0), in the Apache virtual host or the nginx `server` block. Put it before
  other rules that match these pages, because the first rule that matches decides.
  Use the path the visitor sees, also when your site sends every page to
  `index.php`:

  ```apache
  ModPagespeedDaemonHtmlCachePolicy /members* off
  ```

  ```nginx
  pagespeed DaemonHtmlCachePolicy /members* off;
  ```

  If you want to remove the rule later, [purge](#purging) these pages first.
- **Let the page itself send `Cache-Control: private` or `no-store`**, and then
  [purge](#purging) the page. A copy stored before is otherwise served until it
  expires.

The path rule covers only the module's HTML cache. For a CDN or another cache in
front, send the header or leave the pages out there as well, and purge them there.

## What is stored and what is served

A page is stored only when all of these hold:

- It was served for one of the virtual host's own names (Apache `ServerName` or
  an exact `ServerAlias`; nginx an exact `server_name`). Wildcard aliases and
  requests that reach the default host are not stored.
- The origin gave it an explicit lifetime (`max-age`, `s-maxage` or
  `Expires`). A page without one, and a `no-cache` page, is refused as
  `no_lifetime`, unless it has an `ETag` or `Last-Modified`: then it is stored
  but never served, and it still counts in `daemon_html_would_store`.
  You can give a page with no caching headers a lifetime; see
  [below](#pages-without-caching-headers).
  On nginx, an `add_header Cache-Control` beside the origin's own line leaves
  the page with no lifetime (see [nginx](#nginx) below).
- Its headers allow a shared cache to keep it: no `Set-Cookie`,
  `Cache-Control: private` or `no-store`, and no `Vary` naming anything other
  than `Accept-Encoding`.
- The response as your server configuration sends it allows it too. Headers
  added by `Header set` and `mod_expires` (Apache) or `add_header` and `expires`
  (nginx) count: a header that refuses caching refuses the store, and where the
  configuration replaces the lifetime the shorter of the two applies. Those
  headers do not become part of the stored copy.
- The request was answered on its first pass under the URL exactly as sent.
  A request the server and the module read differently (merged slashes,
  percent-escaped paths, dot segments, a request line naming another host than
  `Host`) is left to the server. A page a front controller answers after one
  internal redirect (WordPress, Drupal or Laravel pretty URLs sent to
  `index.php`, or a directory URL served by its index file) is stored and
  served under the URL the client asked for, the HTML page and its Markdown
  copy, bound to the target the server ran. Other internal redirects are
  neither stored nor served; see [Apache](#apache) and [nginx](#nginx) below.

A page whose response carries a `CDN-Cache-Control` or `Surrogate-Control`
header added by your server configuration is refused, so a site that adds one
to every HTML response gets no HTML cache.

The Markdown copy is served only for a `GET` or `HEAD` request that prefers it
(`text/markdown` listed with a q-value at least that of `text/html`). A request
with credentials (`Authorization`), `Range`, `If-Range`, `Origin`, or cookies
other than the listed analytics cookies (`DaemonHtmlCacheIgnoreCookies`,
`DaemonHtmlCacheIgnoreCookie`) gets the HTML page. Access, authentication and authorization run before any Markdown answer.
A location where PageSpeed is off never serves Markdown, and Markdown is served
with in-place optimization off.

The Markdown copy lives only in the cache, so a request that asks to bypass or
revalidate the cache gets the HTML page from your server: `Cache-Control:
no-cache` or `max-age=0`, or `Pragma: no-cache` without `Cache-Control`.
Browsers send these for `fetch()` with `cache: 'no-cache'`, `'reload'` or
`'no-store'`, on every request while the developer tools' "Disable cache"
option is on, and on a forced reload. A plain same-origin `fetch()` with
`Accept: text/markdown` gets the Markdown copy, unless it sends cookies other
than the analytics cookies listed above; a cross-origin one carries `Origin`
and gets HTML. The first Markdown request for a page, and the first
after the stored page expires, also gets HTML.

With `reload-html` in
[`IgnoreClientDirectives`](/docs/cache-modes/#ignore-client-directives), these
requests get the stored Markdown copy as well.

### Pages without caching headers

By default the cache does not serve a page whose origin says nothing about
caching. `DaemonHtmlCacheAgentDefaultMaxAge` gives such pages a lifetime in
seconds (0 to 86400; the default 0 is off). Such pages are answered to any client
that asks for Markdown and, with `serve-cached-html` on Apache and nginx, also to AI
agents. Set it at server or virtual host level:

```apache
ModPagespeedDaemonHtmlCacheAgentDefaultMaxAge 300
```

```nginx
pagespeed DaemonHtmlCacheAgentDefaultMaxAge 300;
```

> **Use it only when every anonymous visitor gets the same page.** If a page
> differs by country, language, IP address or A/B test, and says so in no `Vary`
> or cookie, every agent gets the copy made for the first visitor. Give such
> pages `Cache-Control: private` first.

- It applies only when `DaemonHtmlCache` serves, `AgentOptimize` is on and
  `DaemonHtmlCacheServeScope` is `agents` (the default). Otherwise the log says at
  startup that it has no effect.
- A page with any caching header is not affected: `Cache-Control`, `Expires`,
  `Pragma`, `Surrogate-Control`, `CDN-Cache-Control`, `Edge-Control` or
  `X-Accel-Expires`, from the origin or from your server configuration. `ETag`
  and `Last-Modified` do not count as caching headers. By default IIS sends only
  those two with static `.html` files, so there the setting covers all of them.
- A header that is added after the module has run, for example by
  `more_set_headers` on nginx, is not seen. Send `Cache-Control: private` from the
  origin.
- The page is stored only from a request without a login, and without cookies
  other than the [ignored ones](/docs/html-cache-path-rules/#ignored-cookies).
- `DaemonHtmlCacheMaxAge` limits the value. When you change either value, these
  pages are not answered until they are stored again.
- Before you turn it on, `daemon_html_refused_no_lifetime_absent` and
  `daemon_html_would_store_validators_only` show how many pages it could add.
  Afterwards, `daemon_html_would_store_agent_default` counts them.

To set a lifetime for some paths only, use a
[path rule](/docs/html-cache-path-rules/#give-pages-without-caching-headers-a-lifetime).

### The Markdown response

The response carries exactly: `Content-Type: text/markdown; charset=utf-8`,
`Content-Length`, `Cache-Control: private`, one `Vary` line (`Accept`, plus any
`Vary` tokens the origin sent), `X-Robots-Tag: noindex`, `Age` and a weak
`ETag`, besides the server's own transport lines (`Date`, `Server` and the
like), and `Content-Encoding` when a compressed copy is sent (below). A
matching `If-None-Match` gets a `304` with `ETag`, `Cache-Control` and `Vary`.

Consequences to plan for:

- Headers your configuration adds to every response, including
  `Strict-Transport-Security` and `X-Content-Type-Options`, are not applied to
  the Markdown copy. Set them at a stage in front of the server.
- With an optimizer library that publishes C API minor version 16 the optimizer stores a
  brotli and a gzip copy of each Markdown copy beside the plain one, and a
  request is answered with the one its `Accept-Encoding` prefers (q-values
  honoured; a coding the request ranks below the plain copy is not used). The
  answer then carries `Content-Encoding: br` or `gzip`, the coded length and an
  entity tag of that coding, so a `304` is given only for the tag of the coding
  asked for. The copies are compressed once by the optimizer, never per
  request, and the server's own compression never compresses them again. A
  request that accepts no coding the copy is stored in (`identity;q=0` with no
  coded copy ready) goes to the origin. A page stored before the optimizer
  wrote coded copies gets them after its first Markdown request (asked once
  per page per server process). With an older library the copy is never
  compressed.
- Every Markdown answer's `Vary` line lists `Accept-Encoding` after `Accept`
  when the library publishes C API minor version 16, the plain copy's too.
- With `AgentOptimize on` and `serve-variants`, every rewritten HTML response
  carries `Vary: Accept`, on Apache and on nginx. An HTML `304` does not, and on
  Apache neither does an HTML `HEAD` answer; a cache keeps the `Vary` of the
  `200`.
- `Cache-Control: private` keeps the copy out of shared caches, including CDNs
  that ignore `Vary`. Behind a CDN, `Age` can cost extra cache misses.
- A script's request is never stored and never answered with the Markdown
  copy: one whose `X-Requested-With` contains `XMLHttpRequest` anywhere
  (any case, also in a value joined from repeated lines), or that carries a
  non-empty `X-MicrosoftAjax` or `X-Prototype-Version`. It counts in
  `daemon_html_refused_request_header` (see [Counters](#counters)).
- With optimizer C API minor version 15, `report-only` applies the whole request policy the same way, so its
  numbers say what serving would keep: a request with only listed analytics
  cookies counts as one that would be stored, unless the page repeats the
  value of one of those cookies (counted refused, in
  `daemon_html_refused_cookie_echo`, as a store refuses it), and one refused
  for a request header, its path or a mismatched `X-Forwarded-Proto` counts
  as evaluated and refused for that reason. A request with more than 32
  listed cookie values, or with values more than 4 KiB long together
  (counting their percent-decoded forms), is treated as carrying a cookie
  outside the ignore list.

### Apache

- A page a front controller's `RewriteRule` (in `.htaccess` or a `<Directory>`
  block) sends to a local script, such as the stock WordPress rules, is stored
  and served under the URL the client asked for. It is bound to the handler,
  file, path info and query the redirected request ran, and answered only after
  that request's access, authentication and authorization checks. `DirectoryIndex`
  works too: `/` served as `index.html` is stored and served.
- A request that goes through more than one internal redirect, an
  `ErrorDocument`, or a redirect another handler made (an `Action` handler, a CGI
  script's local `Location`) is neither stored nor served. Each is counted once
  in `daemon_html_internal_refused` when its response would otherwise be stored,
  with the cause in the decision log.
- A decoded path containing `?`, `#`, a space, a control byte or DEL is neither
  stored nor served.
- A compressed copy is written as stored and never encoded again. A stage
  outside the content filters that encodes it a second time is kept (both
  codings are named, so the body still decodes) and counted in
  `daemon_markdown_transport_conflict`, unless it applies the same coding the
  copy is in, which is not detected.
- Content filters (every output filter ahead of the protocol stage) do not run
  on a Markdown answer, so
  `mod_security` response-body scanning and `mod_substitute` do not see it.
  Set security headers at a front stage.

### nginx

- A page behind a front controller (`try_files $uri $uri/ /index.php?$args;`,
  or the `index` directive for a directory URL) is stored and served under the
  client's URL, the HTML page and its Markdown copy. It is bound to the URI the
  redirect sends the request to, its arguments and the file that URI maps to,
  and answered in the target's location after its access phase (`allow`/`deny`,
  `auth_basic`, `auth_request`).
- Only one redirect from the client's URL qualifies. `error_page` (except
  `error_page 404 = /index.php` with `recursive_error_pages on`, which nginx makes
  indistinguishable from `try_files`),
  `X-Accel-Redirect`, named locations, a `rewrite` ahead of the redirect and a
  second redirect are neither stored nor served; each is counted once in
  `daemon_html_internal_refused`, with the cause in the decision log, when its
  response would otherwise be stored.
- A static file nginx serves without an upstream `Cache-Control` has no
  lifetime of its own, because `expires` is applied after the store decision.
  Such pages are never served as Markdown on nginx, unless you give them a
  lifetime; see [Pages without caching headers](#pages-without-caching-headers).
- `add_header Cache-Control ...` adds a second `Cache-Control` line beside the
  origin's. Two lines with different `max-age` values conflict, so the page
  keeps no lifetime and is never served as Markdown. Set the lifetime at the
  origin and do not add a `Cache-Control` line with `add_header`.
- Body filters still run on a Markdown answer. When one would rewrite it
  (`sub_filter`, `ssi`, `addition` or another filter that clears the length
  for `text/markdown`), a request that prefers a compressed copy gets the plain
  copy instead, with the plain copy's entity tag, so the filter sees text; it
  counts `daemon_markdown_coded_fallback`. That happens also for a request
  that refused the uncompressed form (`identity;q=0`), and such a client gets
  a full `200` each time, as its `If-None-Match` names the compressed copy's
  tag. `charset` recoding never applies to
  a compressed copy (nginx skips an encoded response). With `gunzip on` the
  gzip copy reaches a client that accepts gzip unchanged.
- A `proxy_hide_header` does not hide a `Set-Cookie`, `Cache-Control`, `Vary`
  or `Pragma` from the store decision.

## The grace window

With an optimizer library that publishes C API minor version 18, under
`DaemonHtmlCache serve-cached-html`, the module can answer a stored page past
its lifetime for a while, inside a grace window, while a later request fetches
it from the origin again. This is the cache's own `stale-while-revalidate`:
nothing in the response says so.

```nginx
pagespeed DaemonHtmlCacheGrace 600;
```

On Apache the directive is `ModPagespeedDaemonHtmlCacheGrace 600`.

- **Default.** When `DaemonHtmlCacheGrace` is not set, the window is 3600
  seconds under `DaemonHtmlCacheServeScope agents` (the default scope), 0 under
  `all`, and 0 for pages stored through `DaemonHtmlCacheAgentDefaultMaxAge` or
  through `default-max-age=` of a [path rule](/docs/html-cache-path-rules/),
  always capped by `DaemonHtmlCacheMaxAge`. `auto` is not a value you can
  write; it only names this default. A value you set (0 to 86400) applies to
  every page, and takes effect only under `serve-cached-html`: in any other
  mode, such as `serve-variants`, no page is answered stale, except Markdown
  copies on IIS (see "Servers" below). `DaemonHtmlCacheGrace 0` turns it off
  and keeps the earlier behaviour: only fresh pages are answered.
- **Ceiling.** `DaemonHtmlCacheMaxAge` is a hard ceiling for grace: no page,
  nor its Markdown copy, is answered past its lifetime once its age reaches the
  cap. Grace adds time only for pages whose lifetime is shorter than the cap,
  or when there is no cap. A Markdown copy is also never answered stale past
  its render lifetime. A fresh Markdown copy keeps its earlier bound, which the
  cap does not shorten.
- **The origin decides first.** There is no grace for a page whose origin sent
  `must-revalidate`, `proxy-revalidate` or `no-cache`, for one with `s-maxage`
  but no `stale-while-revalidate`, or past the origin's own
  `stale-while-revalidate` when it sent one. Grace is never longer than the
  origin's `stale-while-revalidate`; without one, a stale page is answered only
  within your setting and the cap.
- **The client decides too.** A request that sends `max-age` or `min-fresh` in
  its `Cache-Control`, or a cookie the cache does not ignore, gets no stale
  page.
- **Refresh.** Of the requests that would get a page past its lifetime, one per
  page every 30 seconds in each server process goes to the origin instead, and
  its answer is stored again. That request gets the origin's answer, as it
  would without grace. A `HEAD` request and a request that prefers Markdown
  never refresh. A request a front controller answers after an internal
  redirect counts once. Each server process counts its own 30 seconds, so with
  many processes a page can see several refresh requests in that time. There is
  no background fetch: a page never sees more origin requests than it would
  without grace.
- **Markdown.** Under `serve-cached-html` (on IIS, under `serve-variants` too)
  a Markdown copy is answered inside the window as well, but a Markdown request
  never refreshes the page: a page read only as Markdown is refreshed by its
  HTML traffic, or when its window ends. A conditional request whose validator
  matches a Markdown copy answered under grace gets a `304`, as it would for a
  fresh copy.
- **Headers.** A stale HTML page is sent with the same headers as a fresh
  answer of that page, `Cache-Control` included; a `stale-*` directive appears
  only if the origin sent it. A stale Markdown copy is sent with the same fixed
  Markdown header set as a fresh one. `Age` is its true age, which a cache in
  front that honours `Age` takes into account. No `Warning` is added. If a
  shared cache in front of the server ignores `Age`, an agent's stale answer
  under the agents scope may reach other visitors through it.
- **Purges and unsafe methods** end the window at once, as they end a fresh
  page. The unsafe-method fence lasts the cap plus the grace window, where
  grace applies.
- **Removal.** While the grace window is not 0, a page past its lifetime is
  also removed when its origin now answers a plain `GET` with a `200` the
  cache refuses for another reason, such as no lifetime, or with a `3xx` or
  `4xx` other than `304`, `404`, `410` and `429`. A `5xx` leaves it. This
  applies only while the grace window is not 0 and `DaemonHtmlCache` is
  `serve-cached-html` (on IIS, `serve-variants` too). A `404`, a `410`, or a
  `200` refused for `private`, `no-store`, `Set-Cookie` or `Vary` removes the
  page in every mode, as before. A fresh page, and every page in another mode,
  keeps the earlier rule.
- **Servers.** Apache and nginx answer HTML and Markdown inside the window
  under `serve-cached-html`; IIS answers Markdown only, under `serve-variants`
  or `serve-cached-html`; Envoy has no HTML cache.
- **Access log.** Apache sets the note `pagespeed-html-cache` (use
  `%{pagespeed-html-cache}n` in a `LogFormat`) and nginx the variable
  `$pagespeed_html_cache`: `fresh`, `grace` (answered past its lifetime) or
  `refresh` (sent to the origin to refresh the page).
- **Older libraries.** Below C API minor version 18 the setting has no effect:
  only fresh pages are answered.

**Upgrading.** With an optimizer library that publishes C API minor version 18,
`DaemonHtmlCache serve-cached-html` with `DaemonHtmlCacheServeScope agents`
answers agents a stored page past a shorter origin lifetime, up to
`DaemonHtmlCacheMaxAge`. A stored page past its lifetime is also removed when
its origin now answers with a `200` the cache refuses for another reason,
such as no lifetime, or with a redirect or a `4xx` other than `404`, `410` and
`429`. Removal on these answers applies only
while the grace window is not 0. Other modes are unchanged. Turn this off
with `DaemonHtmlCacheGrace 0`.

## Purging

A URL purge (the purge method or `?purge=`) removes the stored page and its
copy; one that cannot remove it reports a failure. The URL is matched with its
host in lowercase and a default port removed, but a purge for a different
scheme does not match. A global purge, from the admin page or a touch of
`cache.flush`, fences everything stored before it. In 2.13.0 and earlier,
`cache.flush` is read only while `EnableCachePurge` is off.

From 2.14.0, a touch of `cache.flush` is a global purge with `EnableCachePurge on` as well,
unless `CacheFlushFilename` names that same file. See
[Flush the entire cache](/docs/cache-modes/#flush-the-entire-cache).

After you add an access rule, or remove a file that was public, purge the
affected addresses, or the whole cache.

- A purge takes effect in other server processes within one poll interval
  (`CacheFlushPollIntervalSec`, default 5 seconds).
- A global purge is kept in a per-site file beside the cache volume, named
  `<volume>.purge-epoch.<site>`. If that file cannot be read, none of the site's
  stored pages is served until it can. The log then says `purge epoch read
  failed`, or `write failed`, with the reason, and `daemon_html_epoch_read_failed`
  or `daemon_html_epoch_write_failed` rises. Check the permissions of the file
  and its directory.
- When you empty the optimizer's whole cache, a server process can serve a page
  stored before that for about one more second.
- A `cache.flush` file with a time in the future takes effect when that time
  comes. The error log names it. Touch the file again to purge now.
- After touching `cache.flush`, wait at least 5 seconds, or
  `CacheFlushPollIntervalSec` if that is longer, before wiping the file cache. A wipe before any
  server process has seen the touch loses that purge.

What a purge from the admin console clears, for this cache and the module's:

- Purging a URL clears everything the cache holds for that URL: its rewritten
  copy and rewrite results, and, with the optimizer, its stored page and its
  optimized files, on every host that uses the optimizer.
- Purge entire cache clears the rewrite cache and the stored pages for every
  host that shares the console's cache path. Optimized files are not removed
  at once, but a page or file stored before the purge is never served again.
- Optimized files are served again once the optimizer has checked them again
  and made new copies. After a few hundred URL purges, older optimized files
  are refreshed once.

Where a purge may not make room in a full record, such as from the admin page of
a single site, it fails instead. See
[Refuse purges over the network](/docs/cache-modes/#block-purges).

The console's purge result says what each part did. The full rules, including
cache paths and servers without the optimizer, are under
[What a purge clears](/docs/cache-configuration/#what-a-purge-clears).

## The breaker

The HTML cache checks itself while it runs. When a check fails, the breaker
trips for that site, in every server process and across restarts, and stays
tripped until an operator fixes the cause and re-arms it. What stops depends on
the check that failed:

- A stored page could have been answered to another client: the site serves no
  stored pages and no Markdown copies, and stores nothing. Re-arming also purges
  the site's stored pages, so none stored before the trip is served again.
- The path that answers with stored pages misbehaved: the site serves no stored
  HTML pages. Markdown copies are still served, and pages are still stored.

The console's HTML cache report shows the breaker's state and the reason it
tripped, and on a private console it has the Re-arm control.

On a server whose admin pages are public by configuration
([`PublicAdminAccess`](/docs/configuration/#publicadminaccess) on), HTML cache
breaker re-arm requests are refused unless they come from the server itself.
This covers scripted re-arm requests too. On such a server the console's
report offers no Re-arm control; it links to the steps below.

To re-arm on such a server, run these two commands on the server itself
(inside the container, for a containerised server):

```sh
# 1. read the breaker's state; note record.generation and record.trip_time_s
curl -s -H 'Host: <a host name this server answers for>' \
  'http://127.0.0.1:<port>/pagespeed_admin/html_cache_breaker'

# 2. re-arm with the two values from step 1
curl -s -X POST -H 'Host: <the same host name>' -H 'X-Requested-With: XMLHttpRequest' \
  'http://127.0.0.1:<port>/pagespeed_admin/html_cache_breaker?rearm=<generation>:<trip_time_s>'
```

The commands use `/pagespeed_admin`; use the admin path your configuration
sets (`AdminPath` on nginx and IIS, the `<Location>` with
`SetHandler pagespeed_admin` on Apache).

The request must reach a listener on the loopback address and carry the Host
of the site whose breaker tripped. A listener on a Unix socket and a request
over HTTP/3 are not treated as local. Alternatively turn `PublicAdminAccess`
off, restart, re-arm from the console, and turn it on again.

On IIS, the request must come from the server itself, by its loopback or its
own address.

A proxy on the same server that forwards requests without marking them as
forwarded, or a tunnel that ends on the server, makes every client look local.
This is the default of many reverse-proxy configurations. Do not rely on this
rule behind such a set-up; restrict the admin path there.

## Limits

- The Markdown copy is extracted from the stored HTML without running a browser
  (`markdown-static` style). Text hidden only by a CSS class or an external
  stylesheet stays in the copy.
- A page whose Markdown body is too small to be useful gets no copy, and agents
  get the page itself.
- If your origin refuses caching for some requests based on a request header
  (for example `Cache-Control: private` for one `User-Agent`), such a request
  removes the stored copy, and agents get HTML until the page is stored again.
  Mark such pages `private` for every request, or let them vary only on
  `Accept-Encoding`.
- One entry is stored per site path, whatever port it is requested on.
- The decision log is a file under `<LogDir>/daemon-html`; the admin console's
  HTML cache report (opened from the Summary of its Cache page) shows the mode,
  the counters and the reasons serving is not active, but does not show the
  log.

## Counters

All are on the statistics page and in the admin console's HTML cache report.

A request the request policy refuses (for its credentials, cookies, a request
header or its path) is counted once when its response would be stored, and once
more at each lookup the cache makes for it: for a Markdown request, and in
`serve-cached-html` for an HTML request the server answers from the stored page.
Only the count at the store is part of `daemon_html_evaluated` and
`daemon_html_refused`.

| Counter | Meaning |
|---|---|
| `daemon_html_evaluated`, `daemon_html_would_store`, `daemon_html_refused` | HTML responses judged, ones the policy would store, and ones it refused, in every mode. |
| `daemon_html_refused_<reason>` | Refusals by reason, for example `no_lifetime`, `vary`, `headers`, `private` or `cookie_echo`. |
| `daemon_html_refused_no_lifetime_absent`, `daemon_html_refused_no_lifetime_no_cache` | The two parts of `daemon_html_refused_no_lifetime`: the page has no caching header, or it has one that gives no usable lifetime, such as `no-cache`. |
| `daemon_html_would_store_validators_only`, `daemon_html_would_store_agent_default`, `daemon_html_would_store_rule_fill` | Parts of `daemon_html_would_store`: pages with only an `ETag` or `Last-Modified`, which are never served; pages stored through `DaemonHtmlCacheAgentDefaultMaxAge`; and pages stored through a path rule's `default-max-age=`. |
| `daemon_html_refused_request_header` | Requests refused for a request header: a script's request, or (C API minor version 15) a header the cache key does not contain. |
| `daemon_html_refused_auth`, `daemon_html_refused_cookie_request`, `daemon_html_refused_path` | Requests refused for credentials, for cookies outside the ignore list, or for their path (C API minor version 15). |
| `daemon_html_refused_url_disagree`, `daemon_html_refused_budget` | Requests the module itself would not record: a URL the server and the module read differently, or a body over the budget. Not part of `daemon_html_evaluated` or `daemon_html_refused`. |
| `daemon_html_internal_refused` | Responses after an internal redirect that does not qualify (more than one hop, an error page other than nginx's `error_page 404 = /index.php` with `recursive_error_pages on`, `X-Accel-Redirect`, a named location, a `rewrite` ahead of the redirect, a redirect another handler made). The cause is in the decision log. |
| `daemon_html_internal_stored`, `daemon_html_internal_served_html`, `daemon_markdown_internal_served` | Front-controller pages stored, answered as HTML from the stored page, and answered with their Markdown copy. |
| `daemon_html_stored`, `daemon_html_removed`, `daemon_html_removed_on_refusal` | Entries written, entries removed, and entries removed because a later response for the URL refused caching. |
| `daemon_html_serve_unavailable` | HTML responses seen while the optimizer library or worker does not allow serving. |
| `daemon_html_serve_gap_<code>` | When a missing piece was last seen. See [What is missing](#what-is-missing). |
| `daemon_optimizer_api_minor` | The C API minor version of the loaded optimizer library; 0 when none is loaded. |
| `daemon_html_notify_sent`, `daemon_html_notify_limited` | Requests to the worker to derive a Markdown copy, and ones skipped by the rate limit. |
| `daemon_markdown_served`, `daemon_markdown_not_modified` | Markdown `200` and `304` answers. |
| `daemon_markdown_served_br`, `daemon_markdown_served_gzip`, `daemon_markdown_served_identity` | Markdown `200` answers by the coding sent (C API minor version 16). |
| `daemon_markdown_encoded_copy_missing`, `daemon_markdown_encoded_copy_unbound`, `daemon_markdown_compress_demand_sent` | A compressed copy a request preferred that was not stored yet, or was made from an earlier copy; and the requests to the optimizer to write one. |
| `daemon_markdown_coded_fallback` | Compressed answers sent as the plain copy because a body filter would have rewritten them (nginx). |
| `daemon_markdown_fallthrough_<reason>` | Requests that preferred Markdown and got HTML, by reason, for example `absent`, `stale`, `withheld`, `url_disagree`, `request_header`, `cookie_request`, `range` or `no_acceptable_encoding`. |
| `daemon_html_fallthrough_<reason>` | Requests that could have used the stored page and went to your server, by reason, for example `absent`, `stale`, `scope`, `cookie_request`, `client_no_cache`, `purged` or `rule_off`. `mode` and `other` should stay 0. |
| `daemon_markdown_fallthrough_busy`, `daemon_html_fallthrough_busy` | Parts of the two rows above: another process held the stored page for too long (about 10 ms). A few are normal. When it keeps rising, processes wait for the CPU or the disk. |
| `daemon_markdown_unconditional_hit`, `_miss_no_copy`, `_miss_no_page`, `_miss_stale_page`, `_excluded` | `GET` requests that prefer Markdown and send no validator, each counted once: answered with the copy; page stored but no copy yet; no page stored; stored page expired; or not allowed to get a copy, for example because of a cookie. |
| `daemon_html_sidecar_write_failed`, `daemon_html_epoch_read_failed`, `daemon_html_epoch_write_failed`, `daemon_html_purge_remove_failed` | Write and purge failures: investigate when they grow. |
| `daemon_markdown_served_without_preference`, `daemon_markdown_transport_conflict` | Should stay 0. |
| `daemon_html_served_stale_grace_html`, `daemon_html_served_stale_grace_markdown` | Pages and Markdown copies answered past their lifetime, inside the grace window. Part of `daemon_html_served_html` and `daemon_markdown_served`. |
| `daemon_html_grace_refresh` | Requests sent to the origin to refresh a page past its lifetime. |
| `daemon_html_grace_vetoed_<cause>` | Lookups of a page past its lifetime that got no grace, by cause: `no_stale` (`must-revalidate` or `proxy-revalidate`; a `no-cache` page falls through as `needs_validation` on the HTML path instead), `s_maxage`, `client` (`max-age` or `min-fresh`), `cookie`, `agent_default`, `rule_fill` (a page stored through `default-max-age=` of a path rule), `unparsed` (a page whose stored header block predates C API minor version 15; it gets grace once stored again). |
| `daemon_html_removed_stale_refused`, `daemon_html_removed_stale_status` | Pages past their lifetime removed on an answer that removes them only while a grace window is on: a `200` the store refused for another reason, such as no lifetime (`daemon_html_removed_stale_refused`), or a `3xx` or `4xx` other than `304`, `404`, `410` and `429` (`daemon_html_removed_stale_status`). Removals on a `404`, a `410`, or a `200` refused for `private`, `no-store`, `Set-Cookie` or `Vary` happen in every mode and count only under `daemon_html_removed_on_refusal`. |

## IIS

`DaemonHtmlCache serve-variants` serves Markdown copies on IIS as on Apache and
nginx, with these differences:

- A page is stored and served only for a host name one of the site's bindings
  names. A binding with an empty host name (`*:80:` or an address only) vouches
  for no name.
- Only the plain spelling of a URL path is stored or served: lowercase ASCII,
  without percent-escapes, merged or doubled slashes, dot segments, 8.3 short
  names, a trailing dot, `;` parameters, `::$DATA` or path info after the file.
  A site whose URLs carry capitals or non-ASCII characters gets no Markdown copy
  for them.
- The Markdown answer is sent by the `PageSpeedFinalView` module entry; see the
  [2.11.0 release notes](/docs/release-notes-2-11/#v2-11-0) for that entry.

The compressed copies are served on IIS with the same guarantees as on Apache
and nginx: the copy the request's `Accept-Encoding` prefers, with its own
`Content-Encoding`, length and entity tag, `Accept-Encoding` in `Vary`, and
never compressed again by IIS dynamic compression. A `Range` or `If-Range`
request is answered by IIS itself, never from a copy, and one that asks for
Markdown counts `daemon_markdown_fallthrough_range` as on the other servers.
With an optimizer library that publishes C API minor version 15, a request rewritten by URL
Rewrite carries `X-Original-URL` with the request target as the client sent it;
the HTML cache accepts it because it equals the target the page is keyed on. A
request whose `X-Original-URL` differs from its target is neither stored nor
answered, and the site logs one warning saying so.

### Markdown answers in the IIS log {#iis-markdown-log}

In versions 2.11.0 through 2.14.0, IIS logs every Markdown answer from the HTML
cache as status `500`, sub-status `61`, although the client received the right
answer, a `200` or a `304`. HTML answers are logged with their own status. Two
other places count the logged status:

- Failed request tracing with a rule for status `500` writes a file for each
  Markdown answer.
- The ASP.NET performance counter "Requests Failed" goes up with each one.

What you can do:

- In log reports and alerts, leave out requests with `sc-status` 500 and
  `sc-substatus` 61.
- Ignore the trace files with sub-status 61. A tracing rule for `500` cannot tell
  a Markdown answer from an error of your application. A rule with other
  sub-statuses, such as `500.19`, skips the Markdown answers, but also your
  application's own 500 errors. Do not write `500.0` in the rule: IIS does not
  accept it there and answers requests with an error.

There is one exception: a Markdown answer that the module could not send. The
client then really gets an error. This happens, for example, when the
[`PageSpeedFinalView` module entry](/docs/release-notes-2-11/#v2-11-0) is removed
from `web.config` while the site is running. After that, the site answers with
HTML until the application pool restarts. The failed answer is logged with
sub-status 61 too, so look for it in the
[message history](/docs/admin-console/#message-history): the module writes the
warning "a Markdown answer could not be sent on this site" there. If the entry is
missing from the start, the site sends no Markdown copies: those requests get the
HTML page.
