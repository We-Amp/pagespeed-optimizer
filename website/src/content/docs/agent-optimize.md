---
title: 'Serve Markdown to AI agents'
description: 'Serve AI agents a Markdown variant of each page at the same URL (Accept: text/markdown) and an /llms.txt. Off by default; nothing leaves your server.'
order: 60
group: 'Agents'
menu: true
lastUpdated: 2026-12-27
faq:
  - q: 'Does this change what browsers and search engines see?'
    a: 'No. Browsers and crawlers receive your normal HTML at the same URL. Only a request that explicitly negotiates the agent representation (Accept: text/markdown), on a deployment where you have enabled agent optimization, receives the Markdown variant. The response carries Vary: Accept so shared caches never mix the two.'
  - q: 'Is it on by default?'
    a: 'No. The capability is part of the optimizer worker but stays off until you enable it with the `--agent-optimize` worker flag. There is no separate build.'
  - q: 'Does my content leave my server?'
    a: 'No. Rendering, cleaning, caching, and serving all happen on your own server. Serving a cached response performs zero outbound network I/O.'
  - q: 'Does this work with the module alone, or does it need the optimizer worker?'
    a: 'It needs the optimizer worker, which produces the Markdown variant. In the reverse-proxy deployment the worker renders the page in headless Chrome behind nginx. With the module''s HTML cache (DaemonHtmlCache serve-variants or serve-cached-html) the worker derives the Markdown from the stored page without a browser, and the module serves it. The module alone never produces Markdown: without the worker an agent request gets the normal HTML.'
  - q: 'What is the synthesized /llms.txt, and is it your /llms.txt?'
    a: 'The optimizer worker can publish a synthesized /llms.txt for YOUR site — a Markdown index built from your own sitemap, off by default and enabled by its own worker flag. It is unrelated to the /llms.txt on modpagespeed.com, which describes our product. The index is built off the serving path and serving it performs zero outbound network I/O. It needs the worker: the module alone does not produce it.'
---

AI agents and LLM crawlers fetch your pages to read, summarize, and act on them —
but a JavaScript-rendered site often
[looks empty to a client that does not execute scripts](/blog/can-ai-read-your-website/).
The mod_pagespeed optimizer worker can serve those agents a **rendered,
readable copy** of each page, at the **same URL**, without changing anything a
browser or search engine sees.

For what AI crawlers and agents cost a server and which features address
each, see [AI agent traffic at your origin](/ai-agent-traffic/).

:::caution[Experimental]
Agent optimization — the rendered-Markdown variant and the synthesized
`/llms.txt` — ships off by default. Its flags and behavior may change in a
future release, so evaluate it in staging before enabling it in production.
:::

:::warning[Does not work with the optimizer nginx module and ASP.NET Core]
This applies to versions 2.10.0 through 2.14.0 of that module, also in the
Docker images and the Helm chart:

- **No Markdown copy is made.** An agent that asks for `text/markdown` gets the
  normal HTML.
- **`/llms.txt` lists your pages by address only,** without their titles and
  descriptions.
- **A page with `noai` is listed there too.** To prevent that, see
  [Keep a page out of /llms.txt](#keep-a-page-out).

The ASP.NET Core package makes no Markdown copy in these versions either, and in
2.14.0 it does not serve `/llms.txt`.

The Markdown copy that the mod_pagespeed module for Apache and nginx serves is
not affected: see
[Serve the Markdown copy from the module](#serve-the-markdown-copy-from-the-module-apache-and-nginx).
:::

## How it works

When an agent requests a page with `Accept: text/markdown` and you have enabled
agent optimization, the optimizer worker serves a Markdown
representation produced from the **fully-rendered DOM** — JavaScript executed,
layout settled. JS-heavy pages that are otherwise invisible to agents become
clean, structured text. Everyone else gets your normal optimized HTML at that
same URL.

The Markdown copy is chosen only when the request ranks it at least as high as
HTML: `text/markdown` must be listed by name with a q-value above 0 and at
least the q-value that `text/html` gets (directly, or through `text/*` or
`*/*`). `Accept: text/markdown`, `Accept: text/markdown, text/html, */*`
(equal q) and `Accept: text/markdown, text/html;q=0.9` get Markdown;
`Accept: text/markdown;q=0`, `Accept: text/markdown;q=0.5, text/html`,
`Accept: */*` and a malformed `Accept` get HTML.

The agent response is content-negotiated, with these guarantees:

- `Vary: Accept` — shared caches never serve the Markdown copy to a browser, or
  the HTML to an agent.
- `X-Robots-Tag: noindex` and `Cache-Control: private` — the agent copy stays
  out of search indexes and shared caches.
- The page **body and Content-Type for browsers are unchanged** — standard
  content negotiation on `Accept`, not cloaking.

To check that a page answers `Accept: text/markdown` with Markdown and
`Vary: Accept`, use the
[Markdown for AI agents checker](/ai-readability/markdown-negotiation/).

In the pagespeed-optimizer nginx module, while agent optimization is on,
the HTML responses of your pages name `Accept` in their `Vary` too (for example
`Vary: Accept-Encoding, User-Agent, Accept`), whether or not a Markdown copy
exists yet, so a CDN in front of nginx keys the two apart from the first
request. With agent optimization off, `Vary` is as before. Stylesheets,
scripts and images are not affected. The mod_pagespeed modules add
`Vary: Accept` with `AgentOptimize` on only to a response for a request that
accepts `text/markdown`, or to every client once `DaemonHtmlCache` is
`serve-variants` or later.

On Apache with `DaemonHtmlCache serve-variants`, the HTML responses of your
pages name `Accept` in their `Vary` as well, so a CDN in front of the server
keys the two apart.

- `x-markdown-tokens` (pagespeed-optimizer nginx module) — an estimate of the number of tokens in
  the Markdown body, so an agent can budget its context before reading it. The estimate is
  the body size in bytes divided by four, rounded down; no tokenizer is run, so
  a model's own count differs. Treat it as an order of magnitude.
- `content-signal` (pagespeed-optimizer nginx module) — only when you configure
  one (see below).

The Markdown copy served by the mod_pagespeed modules (Apache, nginx, IIS) has
neither `x-markdown-tokens` nor `content-signal`.

The rendering runs in the optimizer worker process behind nginx, reusing
the same headless-Chrome subsystem as [browser analysis](/docs/browser-analysis/).

## Off by default

The capability is part of the optimizer worker, but it does nothing until you enable
agent optimization on the worker (`--agent-optimize`, or
`PAGESPEED_AGENT_OPTIMIZE=true` in the Docker images). It also requires browser
analysis (`--enable-browser-analysis`), since the Markdown copy is produced from
the rendered DOM.

The module's HTML cache path (below) derives the Markdown copy without a
browser and does not need `--enable-browser-analysis`. That HTML cache is off
by default too. Its first step is `report-only`: it only counts and logs what it
would store, stores and serves nothing, and stays quiet without an optimizer
library that publishes the HTML store policy (C API minor version 14 or later).

A page whose Markdown copy would have fewer than 200 non-whitespace bytes gets none, and agents
receive the HTML.

While the flag is off, an agent request **transparently receives the normal
HTML** of the same URL — never an error, never a half-rendered page. Turning the
feature off is always safe.

## Name your site in the server block

In the pagespeed-optimizer nginx module (the one in the Docker images), agent
optimization works only for a host name that the `server` block vouches for. A
block vouches for a host when:

- its `server_name` lists the host as an exact name (`www.example.com`), a
  leading-wildcard name (`*.example.com`) or a dot name (`.example.com`), or
- the block lists the host with `pagespeed_vouch_hosts`, which takes one or more
  names:

  ```nginx
  server {
      server_name _;
      pagespeed_vouch_hosts www.example.com example.com;
  }
  ```

The host alias table also vouches for the hosts it lists. A regular-expression name and a trailing-wildcard name (`www.example.*`) never
vouch. Neither do the catch-all name `_` and an empty `server_name`. The
`nginx.conf.template` in the Docker images uses `server_name _;`, so on the
stock image you must set `server_name` to your site or add
`pagespeed_vouch_hosts` before agent optimization does anything.

For a host the block does not vouch for, while agent optimization is on:

- an agent request gets your normal HTML, even when a Markdown copy of the page
  already exists;
- there is no `/llms.txt`;
- the page is not sent to the worker, so it is not optimized either. The
  response itself is served as usual.

A catch-all block (`server_name _;`) gets no startup warning for this. nginx
logs a warning only for a block whose names are all regular expressions or
trailing wildcards. To check, request a page with `Accept: text/markdown` and
look for `Content-Type: text/markdown` in the answer.

## Serve the Markdown copy from the module (Apache and nginx)

On Apache and nginx the mod_pagespeed module can keep a copy of each HTML page
and answer an agent request with the Markdown copy that the worker derives from
it, with no browser rendering. This is the `DaemonHtmlCache serve-variants`
mode. It is opt-in, and it needs both halves: the module configuration and a
worker started with the right flags. The module alone stores and serves
nothing.

The module's HTML cache is experimental: its behaviour, counters and decision
log may change between releases. It is off by default. The first step is
`report-only`, which never stores or serves anything and never changes a
response. It reports only with an optimizer library that publishes the HTML
store policy (C API minor version 14 or later); without one it does nothing at all. The
serving modes need C API minor version 15 or later. `DaemonHtmlCache off` turns it off again.

1. Install the optimizer and restart it before you reload the web server. A
   worker from an earlier release refuses the module's notifications.
2. Start the worker with `--agent-optimize`, and leave `--html-mode` at its
   default, `full`, or at any other value but `off`. A module or optimizer from
   before 2.12.0 also needs `--html-mode markdown-static` (or
   `markdown-rendered`). In the Docker images, set
   `PAGESPEED_AGENT_OPTIMIZE=true` and leave `PAGESPEED_HTML_MODE` unset; in the
   Helm chart, pass `--agent-optimize` in `worker.extraArgs`. Use images from
   2.13.0 or later: earlier images do not pass arguments through, and the
   earlier quick-start image ignores the variable. If the module is from before
   2.12.0, also set `PAGESPEED_HTML_MODE=markdown-static`, or in the Helm chart
   add `--html-mode` and `markdown-static` to `worker.extraArgs`. The mode
   applies to the whole worker: in a `markdown-*` mode it writes no optimized
   HTML variants for any site it serves, and variants already stored are served
   until the page changes, is refreshed or is purged.
3. In the module, turn on `AgentOptimize` and start with `report-only`:

   ```nginx
   pagespeed AgentOptimize on;
   pagespeed DaemonHtmlCache report-only;
   ```

   On Apache the directives are `ModPagespeedAgentOptimize on` and
   `ModPagespeedDaemonHtmlCache report-only`. Set both in the virtual host. At
   server level they work only for virtual hosts that have a PageSpeed directive
   of their own, such as `ModPagespeed on`. Do not set them inside `<Location>`,
   `<Directory>` or `.htaccess`: there, `AgentOptimize on` does not turn serving on. To keep
   private pages such as `/account/` out, the safest way is that your application
   sends `Cache-Control: private` or `no-store` with them: such a page is never
   stored. A copy from before you added the header can still be answered until it
   expires, so [purge](/docs/html-cache/#purging) those pages. You can also add a rule at the same level as the two directives,
   `ModPagespeedDaemonHtmlCachePolicy /account* off` (from 2.13.0; on nginx
   `pagespeed DaemonHtmlCachePolicy /account* off;`). See [HTML cache rules per path](/docs/html-cache-path-rules/#keep-paths-out).
   `AgentOptimize off` inside a location or directory keeps out only requests
   that also end there. It does **not** work for `/account/` when your site sends
   that to `index.php`, as WordPress, Drupal and Laravel do. In 2.12.0 and
   earlier, use `ModPagespeedDisallow "*/account*"` in the virtual host, not
   inside `<Location>`. It matches the full URL, so start the pattern with `*`. It
   also turns off all other optimization for these pages.
   `report-only` changes nothing a client receives. It counts which pages the
   module could store and why it would refuse the others, so you can see what
   `serve-variants` would do for your site first.
4. When the counters look right, change the value to `serve-variants` and
   reload. If the module or worker does not allow serving, the module logs why
   when the state changes and keeps running as `report-only`.
   `DaemonHtmlCache report-only` stops serving again, and `off` (the default)
   turns the HTML cache off entirely.

With the module and the optimizer both on 2.12.0 or later, `--html-mode` governs
only the optimizer's own nginx front, so a worker that also serves that front can
keep optimizing its HTML in `full`. `off` still turns the copies off.

Only pages that your origin gives an explicit lifetime (`max-age`, `s-maxage`
or `Expires`), and that a shared cache may keep, are stored, unless you set
`DaemonHtmlCacheAgentDefaultMaxAge` (see the table below) or a path rule with
`default-max-age=`. A `no-cache` page,
or a static file nginx serves without an upstream `Cache-Control` while that
setting is 0, gains nothing. On nginx, an `add_header Cache-Control` beside the origin's own line
also leaves the page with no lifetime, so set the lifetime at the origin. The
first request for a page gets HTML; the Markdown copy is derived after the page is stored. The Markdown answer
carries only a fixed set of headers, so server-wide headers such as
`Strict-Transport-Security` are not applied to it: set those at a stage in front
of the server. With the optimizer library of `pagespeed-optimizer` 2.11.0 or later
it is sent as a brotli or gzip copy when the request prefers one; see
[The Markdown response](/docs/html-cache/#the-markdown-response).

The [HTML cache operator guide](/docs/html-cache/) lists what
is stored and served on each server, how purging works, the limits and the
counters. The IIS module serves Markdown copies with `DaemonHtmlCache serve-variants`
too; the guide's [IIS section](/docs/html-cache/#iis) lists what differs there. Answering HTML requests
from a stored page (below) is Apache and nginx only.

## Serve stored pages from the module (Apache and nginx)

On Apache and nginx the module can also answer an HTML request from the page
it stored, instead of passing the request to the origin. This is the
`DaemonHtmlCache serve-cached-html` mode. It is experimental and opt-in, and it
serves the Markdown copies as `serve-variants` does. By default it answers only
known AI agents and AI crawlers (a `User-Agent` product token from the built-in
table or, in the nginx module, or the Apache module from 2.14.0, with `WebBotAuth on`, a valid Web Bot Auth
signature, which [identifies the agent but does not authorize the request](/docs/web-bot-auth/#signature-freshness)): ordinary browsers and search engines get
nothing from it unless you set `DaemonHtmlCacheServeScope all`.

It needs everything the Markdown copies need:

- `AgentOptimize on` in the module.
- The optimizer worker with `--agent-optimize` and an `--html-mode` other than
  `off`, as in the steps above.
- An optimizer library that publishes C API minor version 15 or later. With an older
  library the server only reports: nothing is stored or served from the HTML
  cache, Markdown copies included.
- On nginx, nginx 1.13.10 or later. With an older nginx nothing is stored or
  served.

Start with `report-only` as in the steps above, then set the mode:

```nginx
pagespeed AgentOptimize on;
pagespeed DaemonHtmlCache serve-cached-html;
```

On Apache the directives are `ModPagespeedAgentOptimize on` and
`ModPagespeedDaemonHtmlCache serve-cached-html`. Set the settings below in the
same place. nginx spells each one `pagespeed <setting> <value>;` (for example
`pagespeed DaemonHtmlCacheMaxAge 600;`) and Apache `ModPagespeed<setting> <value>`
(for example `ModPagespeedDaemonHtmlCacheMaxAge 600`).

| Setting | Values | Default |
|---|---|---|
| `DaemonHtmlCacheServeScope` | `agents` or `all` | `agents` |
| `DaemonHtmlCacheMaxAge` | Seconds, 0 to 86400. It only shortens the lifetime the origin gives a page; 0 means no cap. | `3600` |
| `DaemonHtmlCacheCredentialed` | `anonymous-only` or `explicit-public` | `anonymous-only` |
| `DaemonHtmlCacheIgnoreCookies` | `on` or `off`: whether the built-in list of analytics cookies is ignored | `on` |
| `DaemonHtmlCacheAgentDefaultMaxAge` | Seconds, 0 to 86400. The lifetime given to a page that arrives with no caching header; such a page is answered to agents (`DaemonHtmlCacheServeScope agents`), and to any client that asks for Markdown. 0 means off. Only safe when every page without caching headers is the same for every anonymous visitor: see [the reference](/docs/configuration/#daemonhtmlcacheagentdefaultmaxage). | `0` |
| `DaemonHtmlCacheIgnoreCookie` | One cookie name, or a prefix ending in `*`, per line; repeat it for more. Never list a cookie that your site uses to recognize a visitor, such as a login or "remember me" cookie: the page made for one visitor can then go to others. The server recognizes only well-known session names and does not let you turn those off. It cannot know the names your own site uses. | none |

If a page has parts that not every visitor may see, keep the whole page out of the
HTML cache: see [Pages with restricted parts](/docs/html-cache/#restricted-parts).

Only pages that the origin marks cacheable are stored, unless you set
`DaemonHtmlCacheAgentDefaultMaxAge` or a path rule with `default-max-age=`. A stored page is served while it is fresh,
and after its lifetime only inside the grace window described below, never longer
than `DaemonHtmlCacheMaxAge` in total. A conditional request for HTML goes to the
origin; one for a Markdown copy can get a `304`. Pages that a front controller serves, such as WordPress,
Drupal or Laravel pretty URLs that a `RewriteRule` or `try_files` sends to
`index.php`, are stored and served under the URL the visitor asked for, with
one internal redirect only.

With an optimizer library that publishes C API minor version 18, under
`DaemonHtmlCache serve-cached-html` a stored page past its lifetime can still
be answered for a while, inside a grace window,
while one request per page every 30 seconds in each server process goes to
the origin to refresh it. Set the window with `DaemonHtmlCacheGrace` (seconds,
0 to 86400). When you do not set it, the window is 3600 under
`DaemonHtmlCacheServeScope agents` (the default scope) and 0 under `all`,
capped by `DaemonHtmlCacheMaxAge`, and pages stored through
`DaemonHtmlCacheAgentDefaultMaxAge` get none unless you set a value; `auto` is
not a value you can write. Other modes, such as `serve-variants`, get no grace
window, except Markdown copies on IIS. `DaemonHtmlCacheMaxAge` is a hard ceiling for grace: no page is
answered past its lifetime once its age reaches it. Pages whose origin
says `must-revalidate`, `proxy-revalidate` or `no-cache`, and requests that
send `max-age` or `min-fresh`, never get a stale answer. A stale HTML answer
is sent with the same headers as a fresh one and the page's true `Age`; a
stale Markdown answer has the fixed Markdown header set. A conditional request
whose validator matches a Markdown copy answered under grace gets a `304`. See
[the grace window](/docs/html-cache/#the-grace-window).

**Upgrading.** With an optimizer library that publishes C API minor version 18,
`DaemonHtmlCache serve-cached-html` with `DaemonHtmlCacheServeScope agents`
answers agents a stored page past a shorter origin lifetime, up to
`DaemonHtmlCacheMaxAge`. A stored page past its lifetime is also removed when
its origin now answers with a `200` the cache refuses for another reason,
such as no lifetime, or with a redirect or a `4xx` other than `404`, `410` and
`429`. Removal on these answers applies only
while the grace window is not 0. Other modes are unchanged. Turn this off
with `DaemonHtmlCacheGrace 0`.

By default only anonymous requests are stored and answered. A request with
credentials, a TLS client certificate, or a cookie outside the built-in list of
analytics cookies goes to the origin. `DaemonHtmlCacheCredentialed
explicit-public` lets requests with other cookies use pages the origin marks
`public` or gives an `s-maxage`; requests with credentials never do. Such a
page is also stored from a request with other cookies, so use it only if your site
never marks a personal page `public`. A page
that repeats the value of an ignored cookie is not stored. A page sent with
`Cache-Control: no-transform` is stored and can be answered as HTML, unrewritten,
but it never gets a Markdown copy. On nginx, a page that includes a
subrequest's output (SSI `include`, `add_before_body`, `add_after_body`) is not
stored, nor a stale, updating or revalidated answer from nginx's own
`proxy_cache` or `fastcgi_cache`.

A `POST`, `PUT`, `DELETE` or other unsafe request answered with a success or
redirect status removes the stored page for its URL: at once in the server
process that answered it, and in the other processes within
`DaemonHtmlCacheMaxAge`, so keep it short on sites with frequent writes. A URL
purge, by the purge method or the admin page's `?purge=` with
`EnableCachePurge on`, removes the stored page. A stored page still runs
through the rewriter on every answer; what it saves is the origin's render.

## State a content-use policy (`content-signal`)

A Markdown response can tell agents how you allow your content to be used,
with a `content-signal` header in the [Content Signals](https://contentsignals.org/)
format. The pagespeed-optimizer nginx module sends it only when you set one; there is no default
policy, and the module never states one for you:

```nginx
pagespeed_agent_content_signal "search=yes, ai-input=yes, ai-train=no";
```

The directive works in `http`, `server` and `location` blocks and is inherited
like other directives; `pagespeed_agent_content_signal off;` stops an inherited
value. The header goes out with the Markdown copy and with `/llms.txt`, not with
HTML. The value must be printable ASCII on one line, up to 512 bytes; nginx
refuses to start with any other value. The module does not read a
`content-signal` header from your origin's response: the directive is the only
source. The mod_pagespeed modules do not have this directive, and nginx refuses
it there as an unknown directive. To state the same policy to crawlers that read `robots.txt`, add a
`Content-Signal:` line there as well. The
[robots.txt checker for AI crawlers](/ai-readability/robots-txt/) shows the `Content-Signal:`
lines it finds in a site's `robots.txt`.

## Serve an `/llms.txt` site index

The optimizer worker can also publish a synthesized **`/llms.txt`** for your
site — a compact Markdown index that points AI agents at your important pages,
in the [llmstxt.org](https://llmstxt.org/) format. The worker builds it from your own
`sitemap.xml` (intersected with the paths you allow), with a one-line title and
summary per page, and nginx serves it at `/llms.txt` with `X-Robots-Tag: noindex`,
`Cache-Control: private`, and `Content-Type: text/markdown`.

`/llms.txt` carries the same `x-markdown-tokens` estimate and `content-signal`
as the Markdown copy.

It is off by default and enabled with its own flag (`--agent-optimize-llms-txt`,
which requires `--agent-optimize`). Per-page summaries come for free: from a page's
already-rendered agent copy when one exists, or from a cheap title/description
read otherwise. The file is **never** built by rendering pages on demand. The
index is generated and cached off the serving path and rebuilt on the first
`/llms.txt` request after the refresh interval (one day by default, set with
`--agent-optimize-cache-ttl`). A sitemap change shows up only then.

Content is left out if a page opts out with `noai` / `X-Robots-Tag: noai`. Only
a site-wide block in `robots.txt` counts: `Disallow: /` for `User-agent: *` or
for a known AI crawler. A site with such a block gets no `/llms.txt` at all;
path-level `Disallow` rules are not applied. While AI directives are respected, a
page is listed only after it has been checked for `noai`, so the index covers at
most `--agent-optimize-llms-summary-fetch-cap` pages (200 by default). With the
pagespeed-optimizer nginx module 2.10.0 through 2.14.0, `noai` on a page does not
work: see [Keep a page out of /llms.txt](#keep-a-page-out).

:::note[Not the same file as ours]
The `/llms.txt` on modpagespeed.com describes the *product*; this feature
publishes an `/llms.txt` for *your* site, from *your* content. They are
unrelated.
:::

Like the rendered-Markdown copy, `/llms.txt` needs the optimizer worker and its
headless-Chrome substrate; the module alone does not produce it.

To check that a site answers at `/llms.txt`, use the
[llms.txt checker](/ai-readability/llms-txt/).

### Keep a page out of `/llms.txt` {#keep-a-page-out}

With the pagespeed-optimizer nginx module, versions 2.10.0 through 2.14.0,
`noai` does not keep a page out of `/llms.txt`. Do one of these instead:

- **Leave the page out of your sitemap.** An `/llms.txt` that already exists
  stays as it is until the next refresh. To renew it now, change the sitemap
  first and then [purge](/docs/http-api/#post-v1cachepurge) `/llms.txt` for your
  host name.
- **Switch `/llms.txt` off.** Start the worker without
  `--agent-optimize-llms-txt`, or in the Docker images without
  `PAGESPEED_AGENT_OPTIMIZE_LLMS_TXT=true`. The existing file is then no longer
  served either.

## Nothing leaves your server

Rendering, cleaning, caching, and serving all happen on your own server. Serving a cached response — a page, the agent Markdown copy, or
`/llms.txt` — makes **no third-party network call**: no DNS, no telemetry, no
analytics, no beacon.

The only network activity happens off the serving path:

- Building the `/llms.txt` index fetches your own `sitemap.xml` and pages.
- Rendering may fetch a page's *own* resources.
- Both go through the same SSRF-guarded fetcher, IP-pinned to your origin.

This makes agent optimization suitable for sovereign and regulated environments
where content must not leave the premises.

## What the Markdown copy contains

The Markdown copy reproduces the page's own content. It is built from the page
as the headless browser renders it, after the page's scripts have run. Those
scripts run only inside that browser, as they would for any visitor; the
conversion step never executes them. The converter treats every piece of text
as data: it does not run it, follow instructions written in it, or fetch
anything it links to. Text and link targets are escaped, so the copy's
structure follows the page's markup. The copy has a fixed size limit.

Content a reader is not meant to see is left out:

- elements hidden in their own markup (`style="display:none"`,
  `style="visibility:hidden"`, the `hidden` attribute, or `aria-hidden="true"`),
  with everything inside them;
- `<noscript>` and `<template>` content;
- scripts, stylesheets, the document head, SVG graphics, and form drop-downs
  and labels;
- page-level navigation, header, and footer regions, unless the page's main
  content sits inside them.

Text hidden by CSS classes or an external stylesheet stays in the copy, because
the conversion works from the page's markup, not from computed styles. Treat the
copy as untrusted page content, not as instructions.

## What the render fetches

The render fetches the page's own stylesheets, scripts, fonts and data
requests from your site, and third-party hosts only when they are listed in
`--agent-render-allow-hosts`.

When your site's name resolves to a loopback or private address (for example
`127.0.0.1`, `10.0.0.0/8` or `192.168.0.0/16`), the worker does not fetch from
it for the Markdown copy or `/llms.txt`. To fetch from such an origin, list it
with `--agent-render-private-origins`, for example
`--agent-render-private-origins https://www.example.com` or
`--agent-render-private-origins www.example.com:8080` (a name without a scheme
stands for both http and https; no wildcards). The flag can be given more than
once. The worker logs a warning naming the flag the first time it skips an
origin.

## How the page cache treats signed-in visitors

The page cache is shared between visitors, so it follows rules about requests
that carry credentials or cookies. The cookie rules also apply to the Markdown
copy and `/llms.txt`, which follow the page they were made from.

**Never stored.** A response is not stored when it sets a cookie
(`Set-Cookie`), or when it carries `Cache-Control: private` or
`Cache-Control: no-store`.

A response is stored only when its `Vary` names
nothing beyond `Accept-Encoding`. Any other field, including `Vary: Accept`,
`Vary: User-Agent`, `Vary: Save-Data`, `Vary: Cookie` and `Vary: *`, means it is
not stored, and each request is answered by your origin. This is the `Vary`
your origin sends; the `Vary` mod_pagespeed adds to its own responses (such as
`Accept` with agent optimization on) does not count.

**Requests with a cookie.** A request that carries a `Cookie` header is treated
by the kind of response:

- A page (every response except css, js and images) fetched for such a request
  is stored and shared only when the origin marks it `Cache-Control: public` or
  gives a single `s-maxage` greater than 0. A stored page is served to a request
  with a cookie only under the same mark. Otherwise the request goes to your
  origin. A request that carries a session cookie from the built-in list
  (WordPress, WooCommerce, PHP, Java such as `JSESSIONID`, ASP.NET, Django, Laravel and Express sessions),
  a malformed `Cookie` line or a `Cookie2` header never gets or records a
  stored page, even one marked `public`.
- A static asset (css, js, images) fetched for such a request is stored only when
  the origin states a lifetime, with `max-age` or `s-maxage` above 0 (or
  `Expires`, when no `Cache-Control` is sent). Without one, nothing is stored.

**Requests with `Authorization`.** A request that carries an `Authorization`
header is served from a shared copy, and its response is stored, only under the
permit in RFC 9111 section 3.5: the response says `public`, `must-revalidate`
or `s-maxage`. Without one of those, the request goes to your origin and the
response is not stored. Once a copy is stale, it is served to such a request only
when the response said `public`. The Markdown copy is served to a request that
carries `Authorization` at most when the page itself was stored under that
permit. `/llms.txt` is never served to a request that carries `Authorization`.
When license enforcement (`rsl_cap_enforcement`) is on, a request whose
Authorization header carries valid credentials under that scheme is treated as an
agent, not as a signed-in visitor, and may be served the Markdown copy and
/llms.txt. See [RSL-CAP](/docs/rsl-cap/) for details.

### What to do on your origin

- Mark every personalised page `Cache-Control: private`, or send
  `Vary: Cookie`, which is never stored. `public` or `s-maxage` on a page that
  differs per visitor makes it shared.
- A response of any type that differs per visitor must carry
  `Cache-Control: private` or `no-store`; a response with an explicit lifetime
  and no `private` may be stored and shared.
- If your site sets a cookie on every request (analytics, consent), pages that
  are the same for every visitor are shared only when you mark them, for example
  `Cache-Control: public, max-age=600`. Give css, js and images an explicit
  `max-age`.

## Enabling it

Start the worker with `--agent-optimize` (and `--enable-browser-analysis`), then
add `--agent-optimize-llms-txt` if you also want the synthesized `/llms.txt`.
Evaluate it in staging first: the capability is experimental and its flags may
change.

To have the module serve the Markdown copy, follow the steps in
[Serve the Markdown copy from the module](#serve-the-markdown-copy-from-the-module-apache-and-nginx)
and try `report-only` before `serve-variants`.

See also: [Analyze pages with headless Chrome](/docs/browser-analysis/). For the
design and rationale,
read [Serve Markdown to AI agents](/blog/serve-markdown-to-ai-agents/) and the
deep-dive on
[serving Markdown and a synthesized /llms.txt to AI crawlers](/blog/serve-markdown-to-ai-crawlers-llms-txt/).
