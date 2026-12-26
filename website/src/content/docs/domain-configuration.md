---
title: 'Domain configuration'
description: 'Domain mapping in mod_pagespeed on nginx, Apache and IIS: Domain, MapOriginDomain, MapRewriteDomain, MapProxyDomain, ShardDomain and LoadFromFile.'
order: 25
group: 'Configure'
lastUpdated: 2026-12-26
---

mod_pagespeed rewrites and optimizes resources referenced by HTML pages. To do this safely, it must know which domains it is allowed to fetch from and how domain names map between the public-facing URL and the actual origin.

## Domain authorization

mod_pagespeed only fetches and optimizes resources from authorized domains. By default, the domain that serves the HTML page is authorized automatically. Resources hosted on any other domain are left untouched unless that domain is explicitly authorized.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed Domain https://cdn.example.com;
pagespeed Domain https://*.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDomain https://cdn.example.com
ModPagespeedDomain https://*.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed Domain https://cdn.example.com
pagespeed Domain https://*.example.com
```

</div>

Wildcards are supported. A wildcard entry like `https://*.example.com` authorizes all subdomains of `example.com`, over HTTPS. Do not add a path to a name with a wildcard: it then matches nothing. Without authorization, mod_pagespeed ignores resources from unlisted domains entirely — it does not fetch, rewrite, or cache them.

**A name without a scheme means `http://`.** `Domain cdn.example.com` does not cover `https://cdn.example.com`. If your pages load files over HTTPS, write the scheme, as in the examples on this page.

The same goes for the mapping directives below: `MapRewriteDomain cdn.example.com www.example.com` moves only `http://` URLs. For a site that answers on both schemes, write one line for each.

A path limits the rule to that directory: `Domain https://static.example.com/css/` authorizes the files under `/css/` and nothing else on that host.

You do not need a `Domain` line for the host your pages are on. Adding one changes how the module fetches that host's files: it looks the name up in DNS instead of asking its own server. See [how the module fetches your resources](/docs/cdn-integration/#behind-a-tls-terminator-load-balancer-or-cdn).

## MapOriginDomain

Maps a public-facing domain to a different origin server for fetching. Use this when mod_pagespeed sits behind a load balancer, CDN, or reverse proxy and the public hostname does not resolve to the machine running mod_pagespeed.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapOriginDomain http://localhost https://www.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapOriginDomain http://localhost https://www.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapOriginDomain http://localhost https://www.example.com
```

</div>

This directive tells mod_pagespeed to fetch resources for `www.example.com` from `localhost` instead. The rewritten URLs in the HTML still reference `www.example.com` — only the fetch target changes. The directive also authorizes the public domain (`www.example.com`) for rewriting. The origin (`localhost`) is only a fetch target and is not authorized: resources referenced on it are left alone unless you add a `Domain` line for it.

The server on `localhost` must answer requests for `www.example.com` on port 80 with the files themselves. If it redirects them to HTTPS, nothing is optimized.

The rules for the arguments:

- The first argument is the origin and cannot contain a wildcard. The module logs `Cannot map to a wildcarded domain` and ignores the line, but the server still starts, so check the error log after a change.
- The second argument may be a list separated by commas, and may contain wildcards.
- The optional third argument is the `Host` header to send to the origin. Without it, the origin gets the public host name.
- Both names may end in a path, but not a name with a wildcard: together with a path, a wildcard matches nothing.

For example, to fetch the files of `https://img.example.com/` from the directory `/site-a/` on an internal server that expects the name `storage.internal.example`:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapOriginDomain "http://10.0.0.5/site-a" "https://img.example.com" "storage.internal.example";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapOriginDomain "http://10.0.0.5/site-a" "https://img.example.com" "storage.internal.example"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapOriginDomain "http://10.0.0.5/site-a" "https://img.example.com" "storage.internal.example"
```

</div>

`https://img.example.com/logo.png` is then fetched as `http://10.0.0.5/site-a/logo.png`.

The front server's access rules do not apply to these fetches: see [Access rules and mapped servers](#access-rules-and-mapped-servers).

## MapRewriteDomain

Rewrites resource URLs in the HTML output to use a different domain. Use this to serve optimized resources from a CDN or a cookie-free domain.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapRewriteDomain https://cdn.example.com https://www.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapRewriteDomain https://cdn.example.com https://www.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapRewriteDomain https://cdn.example.com https://www.example.com
```

</div>

The URLs of resources the module optimizes are written with `cdn.example.com` in the HTML output. To move the URLs of other resources too, enable the `rewrite_domains` filter. The target domain (`cdn.example.com`) must serve the same optimized resources — typically by proxying back to the mod_pagespeed server or by using `MapOriginDomain` on the CDN's origin.

The target cannot contain a wildcard; the names after it can, and may be a list separated by commas. A name with a wildcard cannot have a path as well: it then matches nothing. The target may end in a path. With that, several sites can share one CDN host name:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapRewriteDomain "https://cdn.example.com/site-a" "https://www.site-a.example";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapRewriteDomain "https://cdn.example.com/site-a" "https://www.site-a.example"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapRewriteDomain "https://cdn.example.com/site-a" "https://www.site-a.example"
```

</div>

`https://www.site-a.example/css/main.css` becomes a URL under `https://cdn.example.com/site-a/css/`. Set up the CDN so that it fetches `/site-a/` from `https://www.site-a.example/`.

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
pagespeed ShardDomain https://www.example.com https://shard1.example.com,https://shard2.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedShardDomain https://www.example.com https://shard1.example.com,https://shard2.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed ShardDomain https://www.example.com https://shard1.example.com,https://shard2.example.com
```

</div>

The directive authorizes the shard domains it names. They must serve the same content as the primary domain. mod_pagespeed assigns resources to shards deterministically based on the resource URL, so a given resource always maps to the same shard.

## MapProxyDomain

Proxies and optimizes content from an entirely separate origin through the mod_pagespeed server. This effectively creates a reverse proxy for the mapped domain.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapProxyDomain https://www.example.com/external https://other-site.example.com;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapProxyDomain https://www.example.com/external https://other-site.example.com
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapProxyDomain https://www.example.com/external https://other-site.example.com
```

</div>

Requests to `www.example.com/external/` are fetched from `https://other-site.example.com/`, optimized, and served through the local server. Use this directive with caution — it exposes the mod_pagespeed server as a proxy for external content.

On nginx and Apache, a file that the origin needs more than 5 seconds to send ends in an error from 2.14.0, or on nginx in a download that breaks off when part of it was already sent. Up to 2.13.0, visitors got only the first part of it, with status 200. For large or slow files, raise [`FetcherTimeOutMs`](/docs/configuration/#fetchertimeoutms) in the server or virtual host. It applies to everything the module fetches for that server. Files over 256 MB cannot be passed on this way, whatever the setting: use `proxy_pass` or `ProxyPass` for those.

The error also comes for an `https` origin that sends neither `Content-Length` nor chunks and closes the connection without ending TLS properly: the module cannot tell whether the file is complete. Let that origin send a `Content-Length`, or use `proxy_pass` or `ProxyPass` for it. Raising `FetcherTimeOutMs` does not help in this case.

Give each origin a path of its own, such as `/external-a` and `/external-b`. One path cannot stand for two origins: the module logs `has conflicting origins` and keeps the first. Wildcards are not allowed.

To serve the optimized files from a CDN, add the CDN address as a third argument. The HTML then names the CDN, and the CDN fetches the files from the path on your own site:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed MapProxyDomain "https://www.example.com/external" "https://other-site.example.com" "https://cdn.example.com/external";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedMapProxyDomain "https://www.example.com/external" "https://other-site.example.com" "https://cdn.example.com/external"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed MapProxyDomain "https://www.example.com/external" "https://other-site.example.com" "https://cdn.example.com/external"
```

</div>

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
pagespeed LoadFromFile "https://www.example.com/static/" "/var/www/static/";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedLoadFromFile "https://www.example.com/static/" "/var/www/static/"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed LoadFromFile "https://www.example.com/static/" "C:\inetpub\wwwroot\static\"
```

Windows-style backslash paths are converted to forward slashes internally.

</div>

The first argument is the URL prefix. The second is the filesystem path that corresponds to it. Resources loaded from files bypass the HTTP cache entirely. When mod_pagespeed looks up its own stored result, it compares the file's modification time and optimizes the file again when that time has changed. If the module uses the optimizer worker (`DaemonSocketPath`), a request for the file's original URL can be answered from the optimizer's cache, without this check, until the lifetime of the stored response ends.

Some rules to know before you map a directory:

- **The URL prefix includes the scheme.** `https://www.example.com/static/` does not match `http://` URLs. Write one line for each scheme, or use `LoadFromFileMatch`.
- **Only static file types are read from disk.** The module looks at the file name extension (`.css`, `.js`, `.png` and so on). A file with another extension, such as `.php`, or without one is fetched over HTTP.
- **The query string is ignored.** `main.css?v=2` is read from `main.css`.
- **Do not map files that the server changes or generates**, for example CSS that a handler compiles. The module reads the raw file.
- **Response headers from your server configuration are not seen.** If you mark files `Cache-Control: private` or `no-transform` in the server configuration, keep them out of the mapping. The module sets the content type from the extension and a lifetime of five minutes, which [`LoadFromFileCacheTtlMs`](/docs/configuration/#loadfromfilecachettlms) changes.
- **A missing file is not fetched over HTTP instead.** Its URL stays in the page as it was.
- **The last mapping that matches is used** when more than one matches the URL.

**Access control.** Files served through a `LoadFromFile` mapping are read by mod_pagespeed directly from disk, so the web server's own access rules for those paths (Apache `<Directory>`, `<Files>` and `Require`; nginx `location` allow/deny and authentication) are not applied to them. To control access per path, use the mapping's own rules: `LoadFromFileRule Disallow` for a filename prefix, or `LoadFromFileRuleMatch Disallow` for a filename pattern. A disallowed file is fetched over HTTP instead, where the web server's rules apply as usual. Do not map a folder with files that not everyone may read. That is the safest way on every server.

### Map with a pattern: LoadFromFileMatch {#loadfromfilematch}

`LoadFromFileMatch` takes a regular expression ([RE2 syntax](https://github.com/google/re2/wiki/Syntax)) that must start with `^`. `\1` in the file path stands for the first group. This line covers both schemes and one directory per user:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed LoadFromFileMatch "^https?://www.example.com/~([^/]*)/static/" "/var/www/users/\1/";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedLoadFromFileMatch "^https?://www.example.com/~([^/]*)/static/" "/var/www/users/\1/"
```

</div>

`https://www.example.com/~sam/static/site.css` is read from `/var/www/users/sam/site.css`.

On IIS, `\1` does not work in the file path. Write one `LoadFromFile` line for each directory.

## URLs in other attributes: UrlValuedAttribute {#urlvaluedattribute}

The module knows the standard HTML attributes that hold a URL, and `data-src` on `<img>`. If your pages keep a URL in another attribute, for example for a script that loads background images later, name the element, the attribute and the kind of URL:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed UrlValuedAttribute div data-bg image;
pagespeed UrlValuedAttribute a data-target hyperlink;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedUrlValuedAttribute div data-bg image
ModPagespeedUrlValuedAttribute a data-target hyperlink
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed UrlValuedAttribute div data-bg image
pagespeed UrlValuedAttribute a data-target hyperlink
```

</div>

The kind is one of:

| Kind | Use it for |
| --- | --- |
| `image`, `stylesheet` | A file of that type. The module optimizes it like any other. |
| `script` | A script. `extend_cache` gives it a long cache lifetime, but it is not minified. |
| `otherResource` | Something else that the browser loads with the page |
| `hyperlink` | A link to another page. The module does not load it. |

If you are not sure, use `hyperlink`.

## Inline files from other domains {#inline-unauthorized}

By default the module inlines only files from authorized domains. `InlineResourcesWithoutExplicitAuthorization` lets it also inline small scripts and stylesheets from any other host, without a `Domain` line for each:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed InlineResourcesWithoutExplicitAuthorization script,stylesheet;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedInlineResourcesWithoutExplicitAuthorization script,stylesheet
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed InlineResourcesWithoutExplicitAuthorization script,stylesheet
```

</div>

- It works with the inlining filters, such as `inline_css` and `inline_javascript`, and their size limits. The other filters still leave these files alone.
- It covers hosts on the standard ports, 80 and 443.
- The page keeps the copy that the module fetched until that copy expires, also when the other site changes the file.
- Use it only if you decide yourself which scripts and stylesheets your pages load. On a site where visitors can add HTML, authorize hosts one by one with `Domain`.

## See also

- [Configuration](/docs/configuration/) — general configuration reference
- [Caching](/docs/cache-control/#rewrite_domains) — how domain configuration affects caching behavior
- [Configuration reference](/docs/configuration/) — the full list of mod_pagespeed directives
