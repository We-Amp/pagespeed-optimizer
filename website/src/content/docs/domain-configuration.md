---
title: 'Domain configuration'
description: 'Domain mapping in mod_pagespeed on nginx, Apache and IIS: Domain, MapOriginDomain, MapRewriteDomain, MapProxyDomain, ShardDomain and LoadFromFile.'
order: 25
group: 'Configure'
lastUpdated: 2026-12-25
---

mod_pagespeed rewrites and optimizes resources referenced by HTML pages. To do this safely, it must know which domains it is allowed to fetch from and how domain names map between the public-facing URL and the actual origin.

## Domain authorization

mod_pagespeed only fetches and optimizes resources from authorized domains. By default, the domain that serves the HTML page is authorized automatically. Resources hosted on any other domain are left untouched unless that domain is explicitly authorized.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed Domain cdn.example.com;
pagespeed Domain *.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDomain cdn.example.com
ModPagespeedDomain *.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed Domain cdn.example.com
pagespeed Domain *.example.com
```

</div>

Wildcards are supported. A wildcard entry like `*.example.com` authorizes all subdomains under `example.com`. Without authorization, mod_pagespeed ignores resources from unlisted domains entirely — it does not fetch, rewrite, or cache them.

## MapOriginDomain

Maps a public-facing domain to a different origin server for fetching. Use this when mod_pagespeed sits behind a load balancer, CDN, or reverse proxy and the public hostname does not resolve to the machine running mod_pagespeed.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapOriginDomain localhost www.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapOriginDomain localhost www.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapOriginDomain localhost www.example.com
```

</div>

This directive tells mod_pagespeed to fetch resources for `www.example.com` from `localhost` instead. The rewritten URLs in the HTML still reference `www.example.com` — only the fetch target changes. This also authorizes the public domain (`www.example.com`) for rewriting. The origin (`localhost`) is only a fetch target and is not authorized: resources referenced on it are left alone unless you add a `Domain` line for it.

The front server's access rules do not apply to these fetches: see [Access rules and mapped servers](#access-rules-and-mapped-servers).

## MapRewriteDomain

Rewrites resource URLs in the HTML output to use a different domain. Use this to serve optimized resources from a CDN or a cookie-free domain.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapRewriteDomain cdn.example.com www.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapRewriteDomain cdn.example.com www.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapRewriteDomain cdn.example.com www.example.com
```

</div>

The URLs of resources the module optimizes are written with `cdn.example.com` in the HTML output. To move the URLs of other resources too, enable the `rewrite_domains` filter. The target domain (`cdn.example.com`) must serve the same optimized resources — typically by proxying back to the mod_pagespeed server or by using `MapOriginDomain` on the CDN's origin.

### JavaScript module scripts {#module-scripts}

With `rewrite_domains` on, the URL of a `<script type="module">` moves to the target domain like any other script. Two things then need attention. Most pages need only the first, the CORS header: the second matters only when an inline module or an import map imports a module script, or when a module file imports another by an absolute URL.

**The target domain must send CORS headers.** Browsers fetch module scripts, and every module they import, in CORS mode. A module from another host loads only if its response carries an `Access-Control-Allow-Origin` header that allows your page; without it, the browser blocks the script and the code in it does not run. Add the header to JavaScript files on the server the CDN pulls from (or in the CDN's own settings). If your CDN has already cached these files, purge them so the header is served.

```nginx
# nginx: map goes in the http block
map $uri $js_cors_origin {
    ~*\.m?js$  "*";
    default    "";
}

# in the server block, at the same level as your other add_header lines
add_header Access-Control-Allow-Origin $js_cors_origin;
```

```apache
# Apache, with mod_headers
<FilesMatch "\.m?js$">
    Header set Access-Control-Allow-Origin "*"
</FilesMatch>
```

nginx sends no header when the value is empty, so other files are unaffected. A `location` block with an `add_header` line of its own does not inherit the `add_header` lines of the `server` or `http` level, so if your JavaScript is served from such a location, add the line there too. On nginx, `add_header` adds a header next to any the response already has: if you also set `Access-Control-Allow-Origin` with [`AddResourceHeader`](/docs/configuration/#addresourceheader), the files the module optimizes can carry it twice, which browsers reject, so set it one way only. `AddResourceHeader` alone is not enough, because it covers only the optimized files the module serves, and module scripts keep their own URLs.

`*` suits public script files. To allow only your own site, send its origin instead, for example `https://www.example.com`.

**Keep the entry script under one URL.** Browsers keep one copy of a module per URL, so the same file reached through two hosts is loaded and run twice, once from each host, and an app built from it starts twice. Inside the module files, import other modules with relative URLs such as `./index.js`: they resolve against the importing file's own address, so they follow it to the target domain. The module does not rewrite URLs inside JavaScript, so an absolute URL on the origin host, such as `https://www.example.com/assets/index.js`, stays as it is, and the browser loads that module from the origin host as well. An inline module or an import map in the page resolves its URLs against the document's base URL (the page URL, or a `<base href>` if the page sets one), so even a relative URL there usually names the origin host. If one of them imports the entry script, keep that script on the origin host with [`Disallow`](/docs/configuration/#disallow), for example `pagespeed Disallow "*/assets/index.js";` (Apache: `ModPagespeedDisallow "*/assets/index.js"`).

## ShardDomain

Distributes optimized resource URLs across multiple domains. Browsers enforce a per-domain connection limit under HTTP/1.1, so spreading resources across shards increases parallel downloads. `ShardDomain` is deprecated: the module logs a warning asking you to remove it, because sharding hurts performance with HTTP/2 and HTTP/3, which multiplex requests over a single connection.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed ShardDomain www.example.com shard1.example.com,shard2.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedShardDomain www.example.com shard1.example.com,shard2.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed ShardDomain www.example.com shard1.example.com,shard2.example.com
```

</div>

The directive authorizes the shard domains it names. They must serve the same content as the primary domain. mod_pagespeed assigns resources to shards deterministically based on the resource URL, so a given resource always maps to the same shard.

## MapProxyDomain

Proxies and optimizes content from an entirely separate origin through the mod_pagespeed server. This effectively creates a reverse proxy for the mapped domain.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapProxyDomain www.example.com/external https://other-site.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapProxyDomain www.example.com/external https://other-site.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapProxyDomain www.example.com/external https://other-site.example.com
```

</div>

Requests to `www.example.com/external/` are fetched from `https://other-site.example.com/`, optimized, and served through the local server. Use this directive with caution — it exposes the mod_pagespeed server as a proxy for external content.

The requests the module sends to the mapped origin do not carry the visitor's cookies, credentials or client-address headers: `X-Forwarded-For`, `Forwarded`, `X-Real-IP`, `X-Client-IP`, `True-Client-IP`, `CF-Connecting-IP`, `Fastly-Client-IP`, `X-Cluster-Client-IP`, `X-ARR-ClientIP`, `X-Azure-ClientIP`, `X-Azure-SocketIP` and `X-Envoy-External-Address` are removed. `X-Forwarded-Proto`, `X-Forwarded-Host` and `Via` are passed on. A response that sets a cookie is fetched from the origin for every request.

If a front proxy on the same host passes the client address to this server, use one of the header names above (for example `X-Forwarded-For` or `X-Real-IP`) for `RemoteIPHeader` (Apache) or `real_ip_header` (nginx), so that the module removes it from the requests it proxies. A client-address header you add to the module's own fetches with `CustomFetchHeader` is honoured by mod_remoteip (Apache) and realip (nginx) for those fetches, so access rules judge them by that address.

The front server's access rules do not apply to these fetches: see [Access rules and mapped servers](#access-rules-and-mapped-servers).

## Access rules and mapped servers

With `MapOriginDomain` and `MapProxyDomain`, mod_pagespeed fetches files directly from the server you map to. That fetch does not pass through the front server's own request handling, so access rules of the front server (`deny`, `Require`, a login, an address list) do not apply to it. mod_pagespeed can then use such a file in a page or in an optimized file.

So for everything that the mapped server can deliver:

- Let the mapped server check access itself, or do not keep restricted files on it.
- Or exclude the path from optimization with `Disallow`. Use the address as visitors see it, not the address of the mapped server:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapOriginDomain "http://127.0.0.1:8080" "https://www.example.com";
pagespeed Disallow "*/private/*";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapOriginDomain "http://127.0.0.1:8080" "https://www.example.com"
ModPagespeedDisallow "*/private/*"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapOriginDomain "http://127.0.0.1:8080" "https://www.example.com"
pagespeed Disallow "*/private/*"
```

</div>

With `MapProxyDomain`, use the path on your own site, for example `Disallow "https://www.example.com/static/private/*"`. A rule with the address of the mapped server has no effect.

`Disallow` stops new optimization. Files that were optimized before you added the rule stay in the cache and are still served, so purge the mod_pagespeed cache after adding it.

`Disallow` only controls what mod_pagespeed optimizes. It is not an access rule: requests for the original address are still handled by the web server and its own rules.

## LoadFromFile

Loads resources directly from the local filesystem instead of fetching them over HTTP. This eliminates fetch latency and HTTP overhead for resources that are stored on the same machine.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed LoadFromFile "http://www.example.com/static/" "/var/www/static/";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedLoadFromFile "http://www.example.com/static/" "/var/www/static/"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed LoadFromFile "http://www.example.com/static/" "C:\inetpub\wwwroot\static\"
```

Windows-style backslash paths are converted to forward slashes internally.

</div>

The first argument is the URL prefix. The second is the filesystem path that corresponds to it. Resources loaded from files bypass the HTTP cache entirely. When mod_pagespeed looks up its own stored result, it compares the file's modification time and optimizes the file again when that time has changed. If the module uses the optimizer worker (`DaemonSocketPath`), a request for the file's original URL can be answered from the optimizer's cache, without this check, until the lifetime of the stored response ends.

**Access control.** Files served through a `LoadFromFile` mapping are read by mod_pagespeed directly from disk, so the web server's own access rules for those paths (Apache `<Directory>`, `<Files>` and `Require`; nginx `location` allow/deny and authentication) are not applied to them. To control access per path, use the mapping's own rules: `LoadFromFileRule Disallow` for a filename prefix, or `LoadFromFileRuleMatch Disallow` for a filename pattern. A disallowed file is fetched over HTTP instead, where the web server's rules apply as usual. Do not map a folder with files that not everyone may read. That is the safest way on every server.

## See also

- [Configuration](/docs/configuration/) — general configuration reference
- [Caching](/docs/cache-control/#rewrite_domains) — how domain configuration affects caching behavior
- [Configuration reference](/docs/configuration/) — the full list of mod_pagespeed directives
