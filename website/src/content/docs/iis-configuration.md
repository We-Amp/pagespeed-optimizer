---
title: 'IIS configuration'
description: 'mod_pagespeed on IIS via pagespeed.config, the native IIS module and successor to IISpeed: directive syntax, path matching, server and site-level config.'
order: 27
group: 'Configure'
lastUpdated: 2026-12-27
---

mod_pagespeed runs on IIS as a native, in-process module — the successor to IISpeed. This page documents the `pagespeed.config` file format it reads. For the directives that apply across every platform (Apache, nginx, IIS), see [Configuration](/docs/configuration/); to install the module first, see [Install on IIS](/docs/install-iis/).

## Install the module {#install-the-module}

<a id="requirements"></a><a id="migrating-from-iispeed"></a><a id="iis-express"></a><a id="verify-it-works"></a>Installation moved to [Install on IIS](/docs/install-iis/): requirements, the signed MSI, IIS Express and the optional optimizer service. Coming from IISpeed, read [Migrate from IISpeed](/docs/migrate-from-iispeed/) first.

### Disable optimization

To disable optimization for a site, either delete or rename its `pagespeed.config` file, or add:

```text
pagespeed off
```

With `pagespeed off`, a request's `PageSpeed=on` (query parameter, header or
cookie) and an application's own `PageSpeed: on` response header do not turn
the module on. If requests should be able to turn it on, use
`pagespeed EnableRewriting standby` instead: it rewrites nothing by itself
and serves optimized resources.

## File format

`pagespeed.config` is a flat text file with one directive per line. Lines starting with `#` are comments.

A malformed line does not prevent module startup, unknown options are reported instead of silently ignored, and option scoping is enforced.

```text
# Enable optimization
pagespeed on

# Set the cache path
pagespeed FileCachePath %ProgramData%\We-Amp\PageSpeed\Cache

# Enable specific filters
pagespeed EnableFilters collapse_whitespace,remove_comments
pagespeed DisableFilters combine_css
```

### Directive prefixes

Three directive prefixes are accepted:

| Prefix         | Example                         |
| -------------- | ------------------------------- |
| `pagespeed`    | `pagespeed EnableFilters ...`   |
| `ModPagespeed` | `ModPagespeed EnableFilters ...` |
| `iispeed`      | `iispeed EnableFilters ...`     |

The `pagespeed` prefix is recommended. `ModPagespeed` and `iispeed` are accepted for compatibility with Apache configurations and legacy IISpeed installations. The prefix is a separate word followed by a space. An Apache line such as `ModPagespeedEnableFilters ...` is not accepted unchanged: the module logs a warning and ignores it. Add a space after `ModPagespeed`, or use `pagespeed`.

## Config file locations

The module searches for configuration files in two locations:

### Server-level config

```text
%ProgramData%\We-Amp\PageSpeed\pagespeed.config
```

The server-level file is `%ProgramData%\We-Amp\PageSpeed\pagespeed.config`. If no file exists there, the module looks in `%ProgramData%\We-Amp\IISWebSpeed\` instead. The first directory with a config file is used and the two are not merged. A new installation creates the file under `PageSpeed\`. If the installer (2.13.0 and later) finds a server-level IISpeed file, it leaves its own out, and the module reads the `IISWebSpeed` directory. Settings here are the defaults for every website that has its own `pagespeed.config` or `iiswebspeed.config`; this file alone turns no website on.

### Site-level config

```text
<website root>\pagespeed.config
```

Place a `pagespeed.config` file in the website's physical root directory (e.g., `C:\inetpub\wwwroot\pagespeed.config`). Site-level settings override server-level settings. The `FileCachePath` must be included in per-site configs if not set in the server-level config.

An IIS application below a site that has its own physical folder needs its own `pagespeed.config` in that folder. Without one, the module does not optimize that application.

### Lookup order

1. Check for `pagespeed.config` in the website root
2. If not found, check for `iiswebspeed.config` in the website root (the filename used by IISpeed installs)
3. Load the server-level `pagespeed.config` (or `iiswebspeed.config`) as the base configuration
4. Merge site-level settings on top of server-level settings

### Migration note

If you are migrating from IISpeed, the module accepts both `pagespeed.config` (preferred) and `iiswebspeed.config` (the filename used by IISpeed installs). When both files exist in the same directory, `pagespeed.config` takes priority. The directives need no changes. Uninstalling IISpeed deletes its server-level file, so save it first and put it back before you run the MSI; otherwise the installer adds its own `pagespeed.config` files, and these take precedence over your IISpeed files. [Migrate from IISpeed](/docs/migrate-from-iispeed/) has the steps.

## Cache directory

The IIS worker process needs write access to the cache directory set by `FileCachePath`. The installer creates the default cache directory and grants the worker identity the access it needs, so a standard install requires no manual setup.

Set the path explicitly with `FileCachePath`:

```text
pagespeed FileCachePath %ProgramData%\We-Amp\PageSpeed\Cache
```

To validate the cache path, make a request to any page on your server and check that files appear in the cache directory.

### Automatic cache-directory creation

The module creates each website's cache subdirectory on first request and grants the worker identity write access — no manual `mkdir` or permission step. This applies to paths strictly underneath `C:\ProgramData\We-Amp\PageSpeed\cache\` or `C:\ProgramData\We-Amp\IISWebSpeed\cache\` (the second is the tree used by installs upgraded from IISpeed). For any other path, create the directory and grant the worker identity access yourself.

To require that the cache directory already exist instead, turn auto-creation off:

```text
pagespeed AutoCreateCachePath off
```

### "FileCachePath does not exist"

A site that serves a local-only diagnostic page reporting that the configured `FileCachePath` does not exist is running a build from before automatic cache-directory creation, or has a `FileCachePath` outside the paths listed above. On an older build, upgrade to the current release. Otherwise create the directory and grant the worker identity — the app pool identity, or `IIS_IUSRS` — Modify access, then recycle the app pool.

### When a site does not start {#init-status}

If the module cannot start for a site, visitors get the site without optimization. A request from the server itself gets a page with the reason instead, with status `200` and the header `X-Pagespeed-Init-Status`, which a script can check:

```powershell
(Invoke-WebRequest http://localhost/ -UseBasicParsing).Headers
```

If another site answers on `localhost`, use your site's own address, on the server itself.

| `X-Pagespeed-Init-Status`  | Meaning                                                                                        |
| -------------------------- | ---------------------------------------------------------------------------------------------- |
| `cache-path-empty` | No `FileCachePath` is set, and optimization is off or on standby for the site |
| `cache-path-missing`       | The `FileCachePath` directory does not exist, and the module did not create it                 |
| `cache-path-not-writable`  | The worker identity cannot write to the `FileCachePath` directory                              |
| `cache-path-create-failed` | The module tried to create the cache directory and failed, for example because security software blocked it |
| `log-dir-create-failed` | The same for the `LogDir` directory |
| `daemon-volume-split` | 2.13.0 only: the module could not attach to the cache of the optimizer service. Check that the service is running, then recycle the application pool |
| `post-config-failed` | Another error in the settings or at start-up, such as no `FileCachePath` in any `pagespeed.config`, the server-wide one included, while optimization is on; the page gives the reason |
| `startup-failed`           | The module did not start and has no details; look in the Windows event log                     |

Correct the cause, then recycle the application pool. Two more values are about the optimizer service and appear on normal responses: see [Check that it works](/docs/install-iis/#optimizer-check).

## Environment variable expansion

Windows environment variables are expanded in path values:

```text
pagespeed FileCachePath %ProgramData%\We-Amp\PageSpeed\Cache
pagespeed LogDir %ProgramData%\We-Amp\PageSpeed\Logs
```

Common variables:

| Variable        | Typical value              |
| --------------- | -------------------------- |
| `%ProgramData%` | `C:\ProgramData`           |
| `%SystemRoot%`  | `C:\Windows`               |
| `%TEMP%`        | `C:\Windows\TEMP` (system) |

Path separators: backslashes (`\`) are converted to forward slashes internally. Both formats work in the config file.

## Path-based matching with regex

Use match rules to apply different settings based on the request hostname or URL path. Match rules use [RE2 regular expressions](https://github.com/google/re2/wiki/Syntax).

Write a rule as `hostname:` or `path:` followed directly by the regex, with no space after the colon: everything after the colon up to the end of the line, spaces included, is the regex. The regex must match the whole value (an RE2 full match), so `path:^/blog/` matches only the exact path `/blog/`; end a prefix rule with `.*` to match everything under it. `hostname` is matched against the request's host name and `path` against the URL path without the query string. Trailing spaces are part of the regex too, so a rule that ends in `$ ` never matches. The host name is lowercased before it is matched, so write a `hostname` pattern in lowercase or prefix it with `(?i)`.

Write the word before the colon exactly as shown, in lowercase: the module gives no warning for a word it does not know. A block under `host:^www\.example\.com$`, for example, applies to no request, because the word is `hostname:`.

### hostname

Match by hostname:

```text
# Only optimize requests for this domain
hostname:^www\.example\.com$

pagespeed on
pagespeed EnableFilters rewrite_images,rewrite_css
```

### path

Match by URL path:

```text
# Aggressive optimization for the blog
path:^/blog/.*

pagespeed EnableFilters prioritize_critical_css,defer_javascript

# Conservative optimization for the checkout
path:^/checkout/.*

pagespeed RewriteLevel OptimizeForBandwidth
```

### Combining match rules

Match rules apply sequentially. Each rule sets a match context; directives following a rule apply only when that rule matches. A new match rule starts a new context.

```text
# Server-wide defaults
pagespeed on
pagespeed RewriteLevel CoreFilters

# Site A: full optimization
hostname:^site-a\.example\.com$
pagespeed EnableFilters collapse_whitespace,remove_comments

# Site B: bandwidth-only optimization
hostname:^site-b\.example\.com$
pagespeed RewriteLevel OptimizeForBandwidth

# Blog section on any site: add critical CSS
path:^/blog/.*
pagespeed EnableFilters prioritize_critical_css
```

### Clearing inherited settings

Use `clear` to reset accumulated options before applying new ones:

```text
hostname:^special\.example\.com$
clear
pagespeed on
pagespeed RewriteLevel PassThrough
pagespeed EnableFilters rewrite_images
```

The `clear` directive discards the options set by earlier matching blocks in the same file; the directives that follow apply instead. The site's base settings (lines outside any match rule, in the server-level and site files) still apply. `clear` also stops evaluation: later match blocks in that file are ignored for the request, and when `clear` is used in the server-level file, so are all match blocks of the site's file.

## Custom fetch headers

Add custom headers to resource fetch requests using the `header_` prefix:

```text
header_X-PageSpeed-Fetch true
header_Authorization Bearer token123
```

These lines do not take the `pagespeed` prefix. The `header_` prefix is stripped; the rest of the first word is the header name and the rest of the line, as written, is the value. Do not quote the value: the quotes would be sent as part of it.

## Complete examples

### Minimal configuration

```text
pagespeed on
pagespeed FileCachePath %ProgramData%\We-Amp\PageSpeed\Cache
```

### Production configuration

```text
# Enable optimization with CoreFilters
pagespeed on
pagespeed FileCachePath %ProgramData%\We-Amp\PageSpeed\Cache
pagespeed FileCacheSizeKb 2097152

# Add image optimization and critical CSS
pagespeed EnableFilters prioritize_critical_css
pagespeed EnableFilters lazyload_images

# Disable combining (breaks some sites)
pagespeed DisableFilters combine_css,combine_javascript

# HTTPS resource fetching
pagespeed FetchHttps enable

# Admin interface (local access only)
pagespeed AdminPath /pagespeed_admin
pagespeed GlobalAdminPath /pagespeed_global_admin
pagespeed MessageBufferSize 100000
pagespeed StatisticsLogging on
pagespeed LogDir %ProgramData%\We-Amp\PageSpeed\Logs
```

### Multi-site configuration

```text
# Server-wide defaults
pagespeed on
pagespeed FileCachePath %ProgramData%\We-Amp\PageSpeed\Cache
pagespeed RewriteLevel CoreFilters

# Marketing site: aggressive optimization
hostname:^www\.example\.com$
pagespeed EnableFilters prioritize_critical_css,defer_javascript
pagespeed EnableFilters lazyload_images,collapse_whitespace

# API: no HTML optimization, bandwidth only
hostname:^api\.example\.com$
pagespeed RewriteLevel OptimizeForBandwidth

# Admin portal: disable optimization
hostname:^admin\.example\.com$
pagespeed off
```

## Configuration reload

The module checks the modification timestamp of `pagespeed.config` periodically (every 1000 ms). When a change is detected, the configuration is reloaded automatically without restarting IIS or recycling the app pool.

## See also

- [Configuration](/docs/configuration/) — general configuration reference (all platforms)
- [Filter selection](/docs/filter-selection/) — choosing and tuning filters
- [IIS Tuning](/docs/iis-configuration/#iis-tuning) — IIS-specific web server tuning
- [Install on IIS](/docs/install-iis/) — installation guide

## IIS tuning

IIS has its own performance controls that sit alongside mod_pagespeed. Configure them through IIS Manager or `web.config` — not through the [`pagespeed.config` file](/docs/iis-configuration/) that controls mod_pagespeed itself. This guide covers the settings worth changing when mod_pagespeed is active: request filtering for combined resources, gzip compression, CDN integration, Application Request Routing, and TCP slow start.

One setting that does belong in `pagespeed.config` is the size of the optimization thread pools. `NumRewriteThreads` and `NumExpensiveRewriteThreads` set the thread count for each pool, per site in each worker process. A positive value in a site's `pagespeed.config` wins over the server-level file. A site's `auto` or `0` does not override it: the site then uses the server-level count, and the built-in size applies only when neither file sets a positive count. See [Configuration](/docs/configuration/) for what the two pools do. The built-in size is half the logical processors, and at least 4. A value above 1024 is lowered to 1024, with a warning. A new value takes effect when the module reloads the configuration. The message "PageSpeed optimization threads" in the [message history](/docs/admin-console/#message-history) shows the sizes in use.

### Statistics and messages per worker process {#per-worker-process}

On IIS the module does not share memory between processes. Each application has its own statistics, message history and in-memory metadata cache in each worker process, so:

- With more than one worker process in an application pool (a web garden), the admin pages show the numbers and messages of the process that answers the request. Another request can reach another process, but many requests in a row can go to the same one. Use one worker process per pool for usable numbers.
- The whole-server pages, such as `/pagespeed_global_admin`, show the statistics and messages of the application you open them on, not of every site.
- Statistics and messages start empty after an application pool recycle, and after a change to the `pagespeed.config` of the site or the server.

The cache on disk is not affected.

### HTML is sent in one piece {#html-buffering}

The module sends a rewritten page when it has rewritten all of it. If your application flushes the first part of a page early, the browser does not get that part earlier. Pages that the module does not rewrite are not affected.

### IIS output caching {#output-caching}

IIS can answer repeated requests from its own caches: the kernel cache of HTTP.sys, and the output cache you set under `system.webServer/caching`. Such an answer does not pass through the module. The module therefore keeps these responses out of both caches, also when an output cache profile covers them:

- HTML pages that it rewrites
- stylesheets, scripts and images that it can optimize in place
- HTML pages that it leaves as they are for one request, such as an AJAX request

Documents, fonts, video and other files keep the caching that IIS or your profile gives them. There is nothing to configure for this.

A profile also changes the `Cache-Control` header. Without a `location`, IIS sends `no-cache`, and the module does not optimize a stylesheet, script or image with that header in place. Leave those extensions out of your profiles, or set `location="Any"`:

```xml
<system.webServer>
  <caching>
    <profiles>
      <add extension=".css" policy="CacheUntilChange" kernelCachePolicy="CacheUntilChange" location="Any" />
    </profiles>
  </caching>
</system.webServer>
```

### Request filtering for combined resources

If you enable the [`combine_css`](/docs/css-filters/#combine_css) or [`combine_javascript`](/docs/javascript-filters/#combine_javascript) filters, the combined resource URLs contain a `+` character — for example `a.css+b.css.pagespeed.cc.HASH.css`. IIS request filtering rejects these as double-escaped and returns **HTTP 404.11** unless you allow them in the site's `web.config`:

```xml
<system.webServer>
  <security>
    <requestFiltering allowDoubleEscaping="true" />
  </security>
</system.webServer>
```

The installer ships this snippet as a `web.config.sample` file in the installation folder. If you do not use the combine filters, this setting is not required.

### Gzip compression

#### Static vs dynamic compression

IIS supports two types of gzip compression: static (pre-compressed files cached to disk) and dynamic (compressed on the fly). When mod_pagespeed is active, disable static compression and enable dynamic compression:

```xml
<system.webServer>
  <urlCompression doStaticCompression="false" doDynamicCompression="true" />
</system.webServer>
```

**Why disable static compression?** mod_pagespeed rewrites resource URLs with content hashes. Static compression caches compressed files by URL, but mod_pagespeed's URL rewriting means the compressed cache is rarely hit. Dynamic compression handles the constantly changing URLs more efficiently.

#### Gzip MIME types

Add MIME types for file formats that benefit from compression but are not compressed by IIS by default:

```xml
<system.webServer>
  <staticContent>
    <remove fileExtension=".woff" />
    <mimeMap fileExtension=".woff" mimeType="application/x-woff" />
    <remove fileExtension=".svg" />
    <mimeMap fileExtension=".svg" mimeType="image/svg+xml" />
    <remove fileExtension=".svgz" />
    <mimeMap fileExtension=".svgz" mimeType="image/svg+xml" />
    <remove fileExtension=".json" />
    <mimeMap fileExtension=".json" mimeType="application/json" />
  </staticContent>
</system.webServer>
```

#### Files that you store compressed {#files-stored-compressed}

You can store a file already compressed, such as `site.css.br`, and link to it directly. IIS then needs its type and its `Content-Encoding`. For a file `css/site.css.br`, add this to the `web.config` in the root of the site, directly inside `<configuration>`. Each file needs its own `<location>` block:

```xml
<location path="css/site.css.br">
  <system.webServer>
    <staticContent>
      <remove fileExtension=".br" />
      <mimeMap fileExtension=".br" mimeType="text/css" />
    </staticContent>
    <urlCompression doStaticCompression="false" doDynamicCompression="false" />
    <httpProtocol>
      <customHeaders>
        <add name="Content-Encoding" value="br" />
      </customHeaders>
    </httpProtocol>
  </system.webServer>
</location>
```

For a script, use the type `application/javascript`, and for an SVG image `image/svg+xml`. For `.gz` and `.zst` files, use that extension and the value `gzip` or `zstd`.

Give the file a name that ends in `.br`, `.gz` or `.zst`. Since 2.14.0, IIS then sends it as it is to every client, also to one that does not accept that encoding. mod_pagespeed does not optimize brotli and zstd files. It can still optimize a gzip file that a page links to. To have a file optimized everywhere, link to the uncompressed one.

Version 2.13.0 could make such files unreadable. See [A file that you store compressed is unreadable in the browser](/docs/troubleshooting/#compressed-files) for what to do.

### CDN integration

#### Gzip through proxies

By default, IIS disables compression for HTTP/1.0 clients and proxied requests. CDNs typically use HTTP/1.1 but may present a `Via` header that triggers IIS's proxy detection. Override this behavior:

```xml
<system.webServer>
  <httpCompression noCompressionForHttp10="false" noCompressionForProxies="false" />
</system.webServer>
```

#### CORS headers for CDN-served fonts

If your CDN serves web fonts from a different domain, browsers require CORS headers. Add the `Access-Control-Allow-Origin` header:

```xml
<system.webServer>
  <httpProtocol>
    <customHeaders>
      <add name="Access-Control-Allow-Origin" value="*" />
    </customHeaders>
  </httpProtocol>
</system.webServer>
```

Restrict the `value` to your specific domain instead of `*` if your security policy requires it.

### Application Request Routing (ARR)

ARR turns IIS into a reverse proxy with disk-based caching. When combined with mod_pagespeed, ARR can cache optimized resources at the edge and reduce load on the backend.

#### How it works with mod_pagespeed

1. mod_pagespeed's [`extend_cache`](/docs/cache-control/#extend_cache) filter rewrites cacheable resource URLs to include content hashes, extending their cache lifetime to one year.
2. ARR caches these long-lived resources. After the first request, subsequent requests are served directly from ARR's disk cache without reaching the backend. A proxy or CDN may cache `.pagespeed.` files for as long as their `Cache-Control` header says. You do not have to purge them when a file changes: the changed file gets a new URL.
3. The backend handles only dynamic HTML responses and cache misses.

#### Setup

Download ARR from Microsoft. Key configuration:

- Enable disk caching in ARR's proxy settings
- Set the cache drive to an SSD for best performance
- Configure the backend server farm to point to your mod_pagespeed-enabled application servers

ARR respects standard `Cache-Control` headers. mod_pagespeed sets appropriate caching headers on optimized resources automatically.

#### Admin pages behind ARR {#arr-admin-pages}

ARR adds headers such as `X-Forwarded-For` to the requests it passes on. The module does not count such a request as local, also when ARR runs on the same server, so the admin pages are not served through it by default. Open them on the server itself, without going through ARR.

To open them through ARR, use a separate host name that visitors of the site do not use, and keep `InfoUrlsLocalOnly on`:

```text
pagespeed AdminDomains Allow admin.example.com
```

For `/pagespeed_global_admin`, set `GlobalAdminDomains` in the same way. The module then serves these pages to every request with that host name. The client chooses the host name, so this is not a login: on the ARR server, limit by network address who can reach `/pagespeed_admin` and `/pagespeed_global_admin`. An address restriction on the back-end server normally sees only the address of ARR.

The module compares the name with the `Host` header it receives, so ARR must pass on the original one. Set `preserveHostHeader` to `true` on the ARR server: in the `system.webServer/proxy` section, or for a server farm in the `applicationRequestRouting/protocol` element of that farm. Never list the public name of the site or the back-end host name: every visitor's request can carry those.

### TCP slow start

TCP slow start controls how quickly a new connection ramps up its sending rate. A larger initial congestion window (ICW) allows more data in the first round trip, which benefits page load times.

All supported Windows Server versions (2016 and later) default to an initial congestion window of 10 (ICW10). No configuration change is needed.

### See also

- [Install on IIS](/docs/install-iis/) — IIS installation guide
- [Configuration](/docs/configuration/) — general configuration reference
- [IIS configuration](/docs/iis-configuration/) — pagespeed.config format reference
