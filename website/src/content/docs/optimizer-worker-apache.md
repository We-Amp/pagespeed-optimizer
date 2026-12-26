---
title: 'Use the optimizer worker with Apache'
description: 'How mod_pagespeed for Apache works with the optimizer worker: the two directives, the cache, start order, what is optimized in place, and checks.'
order: 3.7
group: 'Install'
lastUpdated: 2026-12-26
datePublished: 2026-12-26
---

On Apache, mod_pagespeed hands images, stylesheets and scripts that are
requested under their own URL to the optimizer worker (the `pagespeed-optimizer`
package). The module stores the original in the worker's cache, the worker makes
optimized copies, and the module serves the copy that fits the browser. This is
called in-place optimization.

The `mod-pagespeed` package sets this up when you
[install it](/docs/installation-module/#native-apache-module). Read this page to
check it, to change a path or the cache size, or to turn it off. For nginx, see
[Using the optimizer worker with nginx](/docs/installation-module/#using-the-optimizer-daemon-with-nginx).
The [cPanel package](/docs/cpanel/) does not use the worker: do not set these
directives there.

## The configuration

The package installs `pagespeed_daemon.conf` with two directives:

```apache
<IfModule pagespeed_module>
    ModPagespeedDaemonSocketPath /run/pagespeed-optimizer/notify.sock
    ModPagespeedDaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache
</IfModule>
```

| System | File |
| --- | --- |
| Debian, Ubuntu | `/etc/apache2/conf-available/pagespeed_daemon.conf` |
| AlmaLinux, RHEL, Rocky Linux | `/etc/httpd/conf.d/pagespeed_daemon.conf` |

- Set both directives or neither. They work for the whole server or for one
  virtual host.
- Change them only if you changed `SOCKET_PATH` or `CACHE_DIR` in
  `/etc/default/pagespeed-optimizer`. The volume path is the cache directory
  followed by `/cache`.
- If you edited this file before 2.14.0 and the volume path is still
  `/var/cache/pagespeed-optimizer/v3/cache`, change `v3` to `v4` after the
  upgrade. The packages keep your version of the file.
- Moving the worker's cache takes more steps than changing `CACHE_DIR`: follow
  the comments in `/etc/default/pagespeed-optimizer`. On AlmaLinux, RHEL and
  Rocky Linux, the SELinux policy in the package covers only the default paths.
  With SELinux enforcing, keep them, or label the new directory yourself.
- Keep `ModPagespeedFileCachePath` on another path. The module's own cache and
  the worker's cache are separate.
- Restart Apache after a change.

### Access to the worker's files

The worker runs as the user `pagespeed`, and only members of the `pagespeed`
group can use its cache and socket. The package adds Apache's user (`www-data`
or `apache`) to that group. If Apache runs as another user, add that user and
restart Apache:

```bash
sudo usermod -a -G pagespeed <user>
```

### Turn it off

To use the module's own in-place optimization instead of the worker, disable the
file on Debian and Ubuntu:

```bash
sudo a2disconf pagespeed_daemon
sudo systemctl restart apache2
```

On AlmaLinux, RHEL and Rocky Linux, put a `#` before both directives and restart
`httpd`.

## The size of the worker's cache

Set the size in bytes on the worker, with `CACHE_SIZE` in
`/etc/default/pagespeed-optimizer`. The default is 536870912 (512 MB). The module
has no setting for it: it reads the size from the worker. Restart the worker
first, then Apache:

```bash
sudo systemctl restart pagespeed-optimizer
sudo systemctl restart apache2   # httpd on AlmaLinux, RHEL and Rocky Linux
```

A new size gives the worker a new, empty cache file. A release that changes the
cache format does the same. Until the old file is gone, the disk needs room for
both, and the new file can grow to the full size you set. The worker removes the
old file when it starts, but not while Apache still has it open. To free the
space, restart the worker once more after Apache.

## Start order and upgrades

At boot, the worker starts before `apache2.service` and `httpd.service`. Apache
also starts when the worker is missing. If your Apache runs under another unit name,
give that unit a drop-in with `After=pagespeed-optimizer.service` under `[Unit]`.

When you upgrade, upgrade the two packages together; this also starts the new
worker. Then restart Apache, and after that the worker once more, which frees
the disk space of the old cache. If you go back to an older release, go back
with both.

## What is optimized in place

The module stores and optimizes a response only if:

- its status is `200`, and the request was a `GET`;
- its URL has no query string and no percent-encoded characters;
- its `Cache-Control` allows shared caching (not `private`, `no-cache` or
  `no-store`); with `no-transform` the original is kept as it is, unless
  [`DisableRewriteOnNoTransform`](/docs/configuration/#disablerewriteonnotransform)
  is `off` (from 2.14.0);
- if the request carried a cookie, the response states how long it may be cached,
  for example `Cache-Control: max-age=86400`;
- the request carried no `Authorization`, or the origin marked the response
  `public`;
- the response is not compressed yet, and not larger than 16 MB;
- Apache did not rewrite the request or redirect it internally to another file.

A response with a header that the module cannot repeat from the cache is served
as before, complete but not optimized in place. Examples are `Set-Cookie`, a
CORS header, a security header, or a `Vary` on anything other than
`Accept-Encoding`.

**On Apache this includes headers from your own configuration.** If a `Header`
line adds a security header to every response, little or nothing is optimized in
place. Limit such a line to HTML pages if the header is only needed there.

**Stylesheets and scripts that Apache proxies and compresses itself.** When Apache
gets these files from another server, for example with `ProxyPass`, and
compresses them itself, for example with `mod_deflate`, they are not optimized
when a browser requests them by their own address. Pages do get the optimized
versions.

**Module scripts, web fonts and files with a `crossorigin` attribute.** Browsers
can request these with an `Origin` header. From 2.14.0 they are optimized in place
when the page and the file have the same scheme, host and port, and the site uses
HTTPS. Behind a proxy that ends TLS, turn on
[`RespectXForwardedProto`](/docs/cdn-integration/#behind-a-tls-terminator-load-balancer-or-cdn).
Requests from other origins get the original from Apache, and so did all requests
with an `Origin` header in 2.10.0 through 2.13.0.

These rules are for requests to a file's own URL. The URLs that mod_pagespeed
writes into your pages (with `.pagespeed.` in the name) do not depend on them.

## When the worker is not available

If Apache cannot use the worker when it starts, it serves every request as usual,
and in-place optimization is off for that server. The module's own in-place
optimization does not take over. If the worker stops later, Apache keeps serving
the copies that are already in the cache, but no new ones are made.

The Apache error log says why the worker cannot be used:

| The log says | What to do |
| --- | --- |
| The worker is not running, or has no cache volume yet | Start it: `sudo systemctl start pagespeed-optimizer`. While requests come in, the module looks again about every 30 seconds and turns in-place optimization back on. |
| Permission denied | Add Apache's user to the `pagespeed` group, as [above](#access-to-the-workers-files), and restart Apache. |
| The cache has moved | Set `ModPagespeedDaemonVolumePath` to the path in the message, and restart Apache. |
| The worker's cache is damaged | Restart the worker. |
| Only one of the two paths is set | Set both, and restart Apache. |
| The versions do not match | Upgrade both packages, restart the worker, then restart Apache. |

The Overview of the [admin console](/docs/admin-console/) also shows when a
server process could not use the worker's cache for two minutes or longer.

## Check that it works

1. Run [`sudo pagespeed-doctor --host <your-domain>`](/docs/pagespeed-doctor/).
   Check D12 covers the worker.
2. Request an image or stylesheet of your site a few times by its own URL.
3. Open the statistics page of the admin console. `ipro_daemon_served` counts
   the requests answered with an optimized copy, and
   `ipro_daemon_served_original` those answered with the stored original. If only
   `ipro_daemon_fallthrough` rises, compare the response headers with
   [What is optimized in place](#what-is-optimized-in-place).

## Compressed copies

Apache compresses the optimized files as you configured it. The worker also
stores gzip and brotli copies, and
[`ModPagespeedDaemonServeStoredEncodings on`](/docs/configuration/#daemonservestoredencodings)
sends those instead. It is off by default. When it is on, exclusions such as
`no-gzip` do not apply to these responses.
