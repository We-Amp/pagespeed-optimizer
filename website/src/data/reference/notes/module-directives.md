# Notes for the native module directives

Operator prose appended to the generated blocks on `/docs/configuration/`.
One `## <directive>` section per directive; the name must exist in
`module-directives.json` or rendering fails. Syntax, default and context are
generated from the source and must not be repeated here.

## RewriteLevel

The baseline filter set. `CoreFilters` is the production default most sites
start from; `PassThrough` runs only the filters you enable by name;
`OptimizeForBandwidth` optimizes resources in place without rewriting URLs;
`AllFilters` switches on every filter outside the dangerous set, including the
opt-in AVIF filters. `MobilizeFilters` and `TestingCoreFilters` exist for the
project's own testing. See [Filter selection](/docs/filter-selection/#rewritelevel).

## EnableFilters

The filter names are on the [filters reference](/docs/filters/). See
[Filter selection](/docs/filter-selection/#enablefilters) for scoping and
interaction with `RewriteLevel`.

## DisableFilters

See [Filter selection](/docs/filter-selection/#disablefilters).

## Disallow

<a id="pagespeed_disallow"></a>

The thin nginx module's `pagespeed_disallow` is the equivalent for the Docker and
reverse-proxy shape; see
[Worker and reverse-proxy configuration](/docs/worker-configuration/#pagespeed_disallow).

## ForbidFilters

A forbidden filter cannot be re-enabled by a more specific scope or by a query
parameter. See [Filter selection](/docs/filter-selection/#forbidfilters).

## ForbidAllDisabledFilters

See [Filter selection](/docs/filter-selection/#forbidalldisabledfilters).

## HonorCsp

Enabled by default. The module reads `Content-Security-Policy` response headers
and meta tags and suppresses optimizations the policy would block, such as
inlining resources or injecting scripts. Set it to `off` to optimize without
consulting CSP, and verify pages that rely on strict policies. Since
v1.15.0+r18 the filters that inject inline scripts also back off cleanly when
the policy disallows inline script.

**Policies with a nonce.** From 2.14.0, when the policy allows inline scripts by
nonce (`script-src 'nonce-…'`, with or without `'strict-dynamic'`), these
scripts of the module carry the nonce of the response they are in:

- the critical images beacon, which `lazyload_images`,
  `prioritize_critical_images` and other image filters use (nginx, Apache and
  IIS; Envoy never sends this script);
- `add_instrumentation`;
- `insert_speculation_rules`.

The other filters that add or move inline scripts, `defer_javascript` and
`inline_javascript` among them, still leave such pages alone. Good to know:

- If several policies apply, one nonce has to be in all of them. A policy with
  only hashes, with more than four nonces, or with a nonce longer than 256 bytes
  gets no scripts.
- The beacons are requests to your own site. `connect-src` (or `default-src`
  when there is none) has to allow them, usually with `'self'`. If it does not,
  the script is left out.
- The module has to see the policy. It sees one that the application sends or
  that nginx sets with `add_header`. It does not see one that Apache's
  mod_headers adds (`Header set`), one from `customHeaders` in the IIS
  `web.config`, or one added by a proxy in front of the server. The scripts are
  then written without a nonce and the browser blocks them. Send the policy from
  the application, or repeat it in a `<meta>` tag.
- `Content-Security-Policy-Report-Only` is not read. It blocks nothing, but
  your report endpoint keeps receiving reports about the module's scripts.
- The `sandbox` directive is not read either. On a page with `sandbox` without
  `allow-scripts` no script runs, those of the module included.
- A cache that stores the HTML, such as a CDN, sends the same nonce to every
  visitor. Do not store pages that carry a nonce.

## RespectVary

When enabled, resources whose `Vary` header indicates per-request variation are
not rewritten.

## DisableRewriteOnNoTransform

When enabled, resources served with `Cache-Control: no-transform` are left
alone.

## LowercaseHtmlNames

When enabled, HTML tag and attribute names are lowercased during parsing.

## ModifyCachingHeaders

Controls whether the module sets caching headers on HTML responses. Do not
disable it unless you fully understand the interaction with downstream caches:
disabling it can cause stale optimized content to be served.

## XHeaderValue

Sets the value of the `X-Mod-Pagespeed` (Apache) or `X-Page-Speed` (nginx, IIS)
[response header](/pagespeed-markers/#x-page-speed). From 2.7.0 the default is the generic
value `on`, which does not disclose the installed version. A value set here
takes precedence over the default and over
[`ExposeVersionInHeaders`](#expose-version-in-headers), the server-wide option that
restores the module version string.

## PreserveUrlRelativity

When enabled, relative URLs in rewritten HTML stay relative instead of being
converted to absolute URLs.

## StaticAssetPrefix

URL prefix the module serves its own static assets from (the JavaScript
libraries and images some filters inject). The default is `/pagespeed_static/`.

## AddResourceHeader

Repeatable: specify it once per header, up to 20. Since v1.15.0+r18 the limit is
enforced exactly.

From 2.7.0, a configured header replaces the origin's header of the same name: if the origin
already sends `Access-Control-Allow-Origin` and you configure that name, the
response carries only your value. Several directives with the same name are all
sent, one header line each. In 2.6.0 and earlier your value is added after the
origin's, so a response can carry both.

```apache
ModPagespeedAddResourceHeader "X-Custom" "value"
```

```nginx
pagespeed AddResourceHeader "X-Custom" "value";
```

## CssFlattenMaxBytes

Set it in the server or directory configuration. From 2.8.0 it can no longer
be set on a single request: a `PageSpeedCssFlattenMaxBytes` query parameter,
request or response header, or cookie has no effect. In 2.7.0 and earlier it
could also be set per request.

## ListOutstandingUrlsOnError

Enable it only while debugging fetch problems; it is noisy in production.

## NumRewriteThreads

On Apache and nginx this is global: set it once per server, not per virtual host
or location. On IIS a site's own `pagespeed.config` can set it too. How `auto`
resolves per server, and when to override it, is in
[Optimization threads](#optimization-threads).

## NumExpensiveRewriteThreads

Set in the same places as `NumRewriteThreads`. See [Optimization threads](#optimization-threads).

## MaxSegmentLength

Why and when to lower it is in [URL segment length limits](#max-url-segments).

## DaemonSocketPath

Set together with `DaemonVolumePath` to hand in-place optimization to the
optimizer worker installed beside the module. The worker's own flags are on
[Worker and reverse-proxy configuration](/docs/worker-configuration/).

## DaemonVolumePath

Keep this on a different path from `FileCachePath`. The worker creates the
volume under its `--cache-dir`; see
[Worker and reverse-proxy configuration](/docs/worker-configuration/#--cache-dir).

## UseExperimentalJsMinifier

Deprecated since v1.15.0+r21: the tokenizer-based minifier is the only
JavaScript minifier. The directive is accepted for compatibility, ignored, and
logs a deprecation warning at configuration load. Remove it from your
configuration.

## UseNativeFetcher

Settable in the `http` block only. The native fetcher handles HTTP and HTTPS
fetches.

IIS accepts `pagespeed UseNativeFetcher on|off` in `pagespeed.config`, but it
has no effect there: IIS always fetches with its WinHTTP fetcher.

## WebBotAuthBotDetection

Opt-in: a cryptographically verified Web Bot Auth signature (RFC 9421)
classifies the request as automated for the module's own bot detection, so a
signed agent is recognized even when it presents a browser user agent. Requires
`WebBotAuth`. See [Web Bot Auth](/docs/web-bot-auth/).

## RslCapEnforcement

See [RSL-CAP enforcement](/docs/rsl-cap/).

## RulePackFile

Repeatable: each line adds a pack file, up to eight per server or virtual host
(a ninth is a configuration error, and two lines naming the same path count
once). The packs run in the order of the lines. A virtual host that sets
`RulePackFile` uses its own list instead of the server-wide one. See
[Rule packs](/docs/rule-packs/#enable).

## AutoCreateCachePath

Creation applies only to a cache directory inside
`C:\ProgramData\We-Amp\PageSpeed\cache\` or
`C:\ProgramData\We-Amp\IISWebSpeed\cache\`; a cache directory anywhere else
must already exist when the site serves its first request, whatever this is set
to. With `off`, a missing directory is not created and the site does not start
optimizing. See
[IIS configuration](/docs/iis-configuration/#automatic-cache-directory-creation).

## InfoUrlsLocalOnly

A request is local when it comes from the server itself and carries no
reverse-proxy forwarding headers; `TreatProxiedRequestsAsLocal` changes that
for one site. See [Admin console access control](/docs/admin-console/#access-control).

## TreatProxiedRequestsAsLocal

Turning it on serves these pages to anyone who reaches the site through that
proxy or tunnel; prefer the `*Domains` allowlists.

## PublicAdminAccess

Turning it on does not change who can open the pages, but limits what readers
from elsewhere can do and see. Purging from the console, deleting a cache entry
and re-arming the HTML cache breaker then work only for requests from the server
itself. The query values of URLs are hidden from other readers; this needs the
optimizer of the same release or newer, and an older one still shows them.

If a proxy or tunnel on the same machine passes requests on without a header such
as `X-Forwarded-For`, all its visitors count as the server itself, and none of
these limits apply to them. nginx does not add that header by default.

`BlockPurges none`, set for the server or the site, allows purging and deleting
from everywhere again. `BlockPurges all`, or a list with `console` in it, refuses
purging and deleting on the admin pages for everyone, also on the server itself.
Neither changes who can re-arm the breaker. `PURGE` requests are not restricted by
this option; `BlockPurges method` refuses them for everyone. See
[Refuse purges over the network](/docs/cache-modes/#block-purges) and
[Admin console access control](/docs/admin-console/#access-control).

## WebpTimeoutMs

The longest a WebP conversion of one image may take, in milliseconds. An image
whose conversion takes longer is served in its own format. A negative value
turns the timeout off. See also [Changed defaults](/docs/upgrade/#changed-defaults).

## BlockingRewriteKey

On IIS this has no effect: the module does not read the header there.

## BeaconUrl

The default above is the Apache and IIS value. nginx defaults to
`/ngx_pagespeed_beacon` and Envoy to `/envoy_pagespeed_beacon`.

## DaemonHtmlCacheIgnoreCookie

Never list a cookie that your site uses to recognize a visitor, such as a login
or "remember me" cookie: the page made for one visitor can then go to others.
The server recognizes only well-known session names and does not let you turn
those off. It cannot know the names your own site uses.
