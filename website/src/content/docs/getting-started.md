---
title: 'Getting started'
h1: 'Install mod_pagespeed'
seoTitle: 'Install mod_pagespeed: nginx, Apache, Docker, IIS'
description: 'Pick an integration and get mod_pagespeed serving optimized pages: Apache or nginx module, Docker, IIS or ASP.NET Core, then run the same check.'
order: 1
group: 'Start here'
menu: true
lastUpdated: 2026-12-26
faq:
  - q: 'Which mod_pagespeed integration should I pick?'
    a: 'The native module when you run Apache or nginx on Debian, Ubuntu or Enterprise Linux; the Docker reverse proxy when you are container-native or your origin is something else; the IIS module on Windows Server; the NuGet middleware inside an ASP.NET Core app. The defaults differ: the native module changes pages with its own filters, the Docker reverse proxy with the optimizer worker.'
  - q: 'How do I verify mod_pagespeed is working?'
    a: 'Request a page twice with GET (`curl -s -o /dev/null -D -`). The native module adds `X-Mod-Pagespeed` (Apache) or `X-Page-Speed` (nginx and IIS) to the responses it handles, with the generic value `on` by default. The Docker reverse proxy and the ASP.NET Core middleware answer `X-PageSpeed: MISS` first and `X-PageSpeed: HIT` when the response comes from the cache; the optimized variant follows once the worker has written it.'
  - q: 'Does the native nginx module need the optimizer worker?'
    a: 'It runs without it, on its own filters only; the install path installs the worker too. Install the `pagespeed-optimizer` and `nginx-module-pagespeed` packages, in either order, and set `pagespeed DaemonSocketPath` and `pagespeed DaemonVolumePath` in the server block so the module hands in-place optimization to the worker. The Apache packages install that wiring for you.'
  - q: 'What are the prerequisites?'
    a: 'For the native module: Debian 12 or 13, Ubuntu 22.04, 24.04 or 26.04, or RHEL, AlmaLinux or Rocky 9 or 10, with Apache 2.4 or newer or the stock nginx of the distribution. For Docker: Docker 24 or newer; nginx ships inside the image. For IIS: Windows Server 2016 or later. For ASP.NET Core: .NET 8 or .NET 10.'
  - q: 'What is safe cache mode and why is it the default?'
    a: 'Safe mode is the default in the Docker and Helm reverse proxy and in the ASP.NET Core middleware. When your origin sends no `Cache-Control`, it caches optimized resources for short periods (5 minutes for CSS/JS, 30 minutes for images) with mandatory revalidation, so misconfigurations self-correct quickly. It is the recommended mode while validating a new setup before switching to aggressive. The Apache, nginx and IIS modules have no cache modes: they give a rewritten file a new URL and a lifetime of one year.'
---

mod_pagespeed is one product in two parts: a module that runs inside your
web server and an optimizer worker that does its work in a separate process beside it. Pick the
integration that matches how you serve pages, run the few lines under it, then
check the result with the same two requests. Every path below is free to
install and run; the software is licensed under the Apache License 2.0.

## Pick an integration

| You run                                                        | Install this                                                                               | Guide                                                                                                       |
| -------------------------------------------------------------- | ------------------------------------------------------------------------------------------ | ----------------------------------------------------------------------------------------------------------- |
| Apache or nginx on Debian, Ubuntu or Enterprise Linux          | the native module and the `pagespeed-optimizer` worker from the signed package repository | [Install the module on Apache and nginx](/docs/installation-module/)                                        |
| cPanel / WHM with EasyApache 4                                 | the signed EA4 RPM                                                                         | [cPanel / EasyApache 4](/docs/cpanel/)                                                                      |
| Containers, Kubernetes, or an origin that is not Apache or nginx | the Docker reverse proxy, or the Helm chart, in front of your origin                     | [Install with Docker](/docs/installation-docker/) · [Deploy with Helm](/docs/helm-deployment/)              |
| IIS on Windows Server                                          | the native IIS module (MSI)                                                                | [Install on IIS](/docs/install-iis/)                                                                        |
| An ASP.NET Core application                                    | the `WeAmp.PageSpeed.AspNetCore` NuGet middleware                                          | [Install ASP.NET Core middleware](/docs/aspnet-getting-started/)                                            |

Already running a predecessor? The [upgrade and migration pages](/docs/upgrade/)
cover mod_pagespeed 1.15, ModPageSpeed 2.0, ngx_pagespeed, IISpeed and the
archived open-source module.

Installing with a coding agent? [Install with a coding agent](/docs/agent-install/) lists one machine-readable recipe per server, indexed at [modpagespeed.com/recipes/README.md](https://modpagespeed.com/recipes/README.md).

## Prerequisites

- **Native module:** Debian 12 or 13, Ubuntu 22.04, 24.04 or 26.04, or RHEL, AlmaLinux
  or Rocky 9 or 10, with Apache 2.4 or newer or the distribution's stock nginx.
- **Docker reverse proxy:** Docker 24 or newer and Docker Compose v2; nginx
  ships inside the image, so you do not install it yourself.
- **IIS:** Windows Server 2016 or later with IIS 10, 64-bit.
- **ASP.NET Core:** .NET 8 or .NET 10.

## Words used in these pages {#terms}

- **Worker**, or optimizer: one program beside the web server, under two names. The
  deb and rpm packages install it as `/usr/bin/pagespeed-optimizer`, with
  `pagespeed-optimizer.service`, settings in `/etc/default/pagespeed-optimizer` and
  its cache under `/var/cache/pagespeed-optimizer/v4`. The container images and the
  NuGet package call it `factory_worker`. `DaemonSocketPath` and `DaemonVolumePath`
  connect the module to it.
- **In-place optimization**: a file that is asked for by its own address, such as
  `/photo.jpg`, keeps that address and gets smaller contents. With the Apache, nginx
  and IIS modules, the worker does this when it is installed; without it, the module
  can do it itself. The module always does the page and the files the page names.
- **Variant**: one optimized version of a file, such as the WebP of a JPEG.
- **Standby**: the module is loaded and still serves files it optimized before, but
  it changes no pages.
- **Origin**: your own site or server, where the original pages and files come from.
- **Beacon**: a small request from a script in the page that tells the module what
  the visitor's browser showed. Only some filters use it.

## Quickstart: Apache or nginx module

Add the signed repository. The script detects apt or dnf:

```bash
curl -fsSL https://packages.modpagespeed.com/install.sh | sudo sh
```

Then follow the steps for your web server. On Enterprise Linux, use
`dnf install` in place of `apt-get install`; the package names are the same.

### Install on Apache {#quickstart-apache}

```bash
sudo apt-get install mod-pagespeed    # also installs pagespeed-optimizer
sudo systemctl restart apache2        # httpd on Enterprise Linux
```

Apache starts optimizing from the first requests: the package enables the module, its default
`pagespeed.conf`, and the configuration that points it at the worker. Now
[verify](#verify-it-works). The
[Apache install steps](/docs/installation-module/#native-apache-module) have the
details, and [the Apache page](/apache/) is a short summary.

### Install on nginx {#quickstart-nginx}

First [see which nginx you have](/docs/installation-module/#which-nginx). The
commands below are for the distribution's own nginx. With nginx.org's nginx, use
the package name and the extra `include` line from that step instead. On Debian
and Ubuntu, if nginx is not installed yet, run `sudo apt-get install nginx` first.

```bash
sudo apt-get install pagespeed-optimizer
sudo apt-get install nginx-module-pagespeed
```

This package loads the module itself (through `/etc/nginx/modules-enabled/` on
Debian and Ubuntu, `/usr/share/nginx/modules/` on Enterprise Linux), so do not
add a `load_module` line: nginx refuses to load the module twice.
`sudo grep -Rns '^[[:space:]]*load_module.*pagespeed' /etc/nginx /usr/share/nginx/modules`
shows the line the package added. Only a module you built or copied in by hand
needs `load_module modules/ngx_pagespeed_module.so;` (on Enterprise Linux
`load_module /usr/lib64/nginx/modules/ngx_pagespeed_module.so;`) at the top of
`nginx.conf`; without it, nginx stops with
[unknown directive "pagespeed"](/docs/nginx-unknown-directive-pagespeed/). Then turn the module on in a `server` block, pointed at the
worker:

```nginx
pagespeed on;
pagespeed FileCachePath /var/cache/ngx_pagespeed;
pagespeed DaemonSocketPath /run/pagespeed-optimizer/notify.sock;
pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache;
```

Stylesheets, scripts and SVG images are compressed without further settings,
unless your configuration has its own `gzip_types` or a similar directive
([Compression](/docs/installation-module/#nginx-compression)). Restart nginx
(`sudo nginx -t && sudo systemctl enable nginx && sudo systemctl restart nginx`),
then
[verify](#verify-it-works). The worker package adds the nginx user to its
`pagespeed` group, so the install order does not matter. If nginx runs as
another user, run `sudo usermod -a -G pagespeed <user>` and restart nginx.

That is a complete setup for one site. What it leaves out is the admin console: nginx
serves none until you set its path. The
[nginx install steps](/docs/installation-module/#native-nginx-module) add it, with its
access restriction, and put the shared settings in one file for several sites.
Short summary: [the nginx page](/nginx/).

## Quickstart: Docker reverse proxy

```bash
docker run --rm -p 80:80 \
  --add-host=host.docker.internal:host-gateway \
  -e BACKEND_HOST=host.docker.internal -e BACKEND_PORT=8081 \
  ghcr.io/we-amp/pagespeed-combined:latest
```

Point `BACKEND_HOST` and `BACKEND_PORT` at your origin (`host.docker.internal`
is the Docker host; the `--add-host` line defines it on Linux). The combined image runs nginx with
the module and the worker in one container, for evaluation and small single-host
deployments. Then [verify](#verify-it-works) on port 80. For production, run the
worker and nginx as separate services from the
[Docker install guide](/docs/installation-docker/), or on Kubernetes with the
[Helm chart](/docs/helm-deployment/).

## Quickstart: IIS

Download the signed MSI from the [download page](/download/), run it on the
Windows Server host, then `iisreset`. Running the MSI takes every IIS site on
the server down for the duration; plan a maintenance window (details on
[Install on IIS](/docs/install-iis/#install-the-module)). The installer
registers the module as a native HTTP module and creates the default cache
directory.

A site is optimized only when its own root folder holds a `pagespeed.config`.
The installer puts one in the Default Web Site root, unless it finds IISpeed
configuration. For every other site, create the file with these two lines:

```text
pagespeed on
pagespeed FileCachePath %ProgramData%\We-Amp\PageSpeed\Cache
```

Then [verify](#verify-it-works).

Running IISpeed on that host? Save its
configuration files, then uninstall it first: running both is not supported.
The uninstall deletes IISpeed's server-level file, so put that one back before
you run the MSI. The [IIS install guide](/docs/install-iis/)
has the requirements, IIS Express and the optional optimizer service. The IIS
package ships as a signed installer on the mod_pagespeed GitHub release.
Summary: [the IIS page](/iis/).

## Quickstart: ASP.NET Core

Add the `WeAmp.PageSpeed.AspNetCore` package to your project, then register the
middleware in `Program.cs`:

```csharp
using WeAmp.PageSpeed.AspNetCore;
// ...
builder.Services.AddPageSpeed();
// ...
app.UsePageSpeed();
```

Set `PageSpeed:Enabled` to `true` in `appsettings.json`, run the app and
[verify](#verify-it-works) on your app's own port. The
[ASP.NET Core install guide](/docs/aspnet-getting-started/) has the exact
`dotnet add package` command, the `appsettings.json` section and the console at
`/console/`.

## Verify it works

<a id="quick-verification"></a>Request a page of your site twice with GET, at the
address your visitors use:

```bash
curl -s -o /dev/null -D - https://<your-domain>/
curl -s -o /dev/null -D - https://<your-domain>/
```

For Docker or ASP.NET Core on your own machine, use `http://localhost` with the
port you chose. For the Apache, nginx and IIS modules, do not ask `localhost`:
another site can answer there. An answer that starts with `301` or `302` is only
a redirect: ask the address in its `Location` line. If DNS does not point at the
server yet, use [this form](/docs/is-it-working/#before-dns). On Windows,
[write the command like this](/docs/is-it-working/#on-windows).

Use GET, not `curl -I`: the Docker reverse proxy does not cache HEAD requests,
so a HEAD never turns into a HIT there.

- **Apache module:** `X-Mod-Pagespeed: on` on both responses (from 2.7.0; 2.6.0 and earlier print the
  version). nginx and IIS module: `X-Page-Speed: on`. The header's presence means the module
  is loaded and active for that site. The value is generic by default; set the
  server-wide [`ExposeVersionInHeaders`](/docs/configuration/#expose-version-in-headers)
  option to send the version instead.
- **Docker reverse proxy and ASP.NET Core middleware** (mind the hyphen):
  `X-PageSpeed: MISS` on
  the first response, `X-PageSpeed: HIT` on the second. Optimization is
  asynchronous: the first request serves the original bytes and
  notifies the worker. A `HIT` comes from the cache and can still be the original;
  the worker's version follows once it is ready.
  With the Docker reverse proxy, from 2.14.0 this needs a page with a lifetime:
  `Cache-Control: max-age` above zero or `Expires` from your site, or
  [`pagespeed_html_max_age`](/docs/worker-configuration/#pagespeed_html_max_age)
  for pages without `Cache-Control`. A page with only an `ETag` or
  `Last-Modified` shows `REVALIDATED`, and a page with none of these shows
  `MISS` every time.

No header, or `MISS` on every request? [Is it working?](/docs/is-it-working/)
lists every marker and the first checks to run;
[Troubleshooting](/docs/troubleshooting/) has the fixes.

## How the parts fit together

<a id="how-the-docker--nginx-reverse-proxy-integration-works"></a>

1. The **module** runs inside the web server (Apache, nginx, IIS) or, in the
   Docker reverse proxy, inside the bundled nginx. It classifies each request,
   serves an optimized variant when the cache has one, and otherwise the
   original.
2. The **optimizer worker** runs beside it as its own process. It reads
   originals from the shared cache, builds optimized variants (image
   transcoding, CSS and JavaScript minification, critical CSS) and writes them
   back.
3. The **Cyclone Cache** is the shared, memory-mapped file both of them open.

The native nginx module optimizes on its own until you set
`pagespeed DaemonSocketPath` and `pagespeed DaemonVolumePath`; the Apache
packages install that wiring; the ASP.NET Core middleware starts the worker
itself as a child process. [How it works](/how-it-works/) covers the mechanics.

### Request flow (Docker reverse proxy and Helm) {#request-flow-nginx-integrations}

1. The module in the bundled nginx classifies the client's capabilities (image
   format support, viewport, accepted content encoding, Save-Data).
2. The cache is checked for the copy that fits that client best.
3. **On a hit**, that copy is served from the memory-mapped cache file with
   `X-PageSpeed: HIT`, without a request to your origin. It can still be the
   original.
4. **On a miss**, the request is proxied to your origin, the response is
   stored and served with `X-PageSpeed: MISS`, and the worker is notified. It
   optimizes the content and writes the variants back for later requests.

## Safe cache mode

The Docker and Helm reverse proxy and the ASP.NET Core middleware run in
**safe cache mode** by default. When your origin sends no `Cache-Control`,
optimized resources are cached for short periods (5 minutes for CSS/JS, 30
minutes for images) with mandatory revalidation, so misconfigurations
self-correct quickly. This is the recommended mode while you validate your
setup. The Apache, nginx and IIS modules have no cache modes: they give a
rewritten file a new URL and a lifetime of one year. See
[Cache modes](/docs/cache-modes/) for details and options.

## Next steps

- [Is it working?](/docs/is-it-working/): the header table and the first checks
- [Your first change](/docs/filter-selection/#first-change): which filter to try
  first, in which file, and how to see the effect
- [Worker configuration](/docs/worker-configuration/): all worker flags and
  tuning options
- [Configuration reference](/docs/configuration/): Apache and nginx directives
- [Run in production](/docs/deployment/): permissions, logging and cache sizing
  per deployment shape
- [Configure the cache](/docs/cache-configuration/): the module's cache path and
  size, memcached, Redis, flushing and purging
- [Monitoring](/docs/monitoring/): health, metrics and what to alert on
- [Troubleshooting](/docs/troubleshooting/): common issues and diagnostics

Since 2.5.0 every artifact of a release carries the release number, and since
2.6.0 the Sidecar package does too. Only the Helm chart keeps its own chart
version. The [version map](/docs/release-notes/#version-map) lists them per
release.
