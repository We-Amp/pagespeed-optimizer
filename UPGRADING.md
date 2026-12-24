# Upgrading to mod_pagespeed

This document covers upgrading to mod_pagespeed:

- **To 2.9 through 2.13:** the one-time steps and settings to check for each
  release are in the sections "Upgrading to 2.13.0" to "Upgrading to 2.9.0"
  below; the site's [upgrade guide](https://modpagespeed.com/docs/upgrade/) has
  the fuller list.
- **From 2.13 or earlier 2.x:** the cache directory moves to `v4`, the cache
  starts empty, the old cache directories are now removed, and image dimensions
  and script deferral are off by default — see "Upgrading from 2.13" below.
  On nginx with the optimizer, change `v3` to `v4` in the `DaemonVolumePath`
  line of your nginx configuration.
  ASP.NET Core: if your `appsettings.json` started as a copy of the
  `BasicWebApp` sample, it has `"EnableImageDimensions": true` and the feature
  stays on. Remove the line unless you want it.
- **From 2.8.x or earlier 2.x:** the cache starts empty, and responses
  fetched for visitors with cookies are shared only when the origin marks
  them shareable — see "Upgrading from 2.8.x" below.
- **From 2.4.0 or earlier 2.x:** the cache directory moves from `v2` to `v3` and
  the cache starts empty — see "Upgrading from 2.4.0" below.
- **From 2.1.0:** the cache directory moves from `v1` to `v2` and the cache
  starts empty — see "Upgrading from 2.1.0" below.
- **From 1.x (1.15):** an in-place package upgrade — see "Upgrading from 1.x (1.15)" below.
- **From 2.0:** the cache cold-start, start-order and configuration notes in
  "Upgrading from 2.0" below.
- The long appendix at the end describes the 1.x → 2.0 architecture change
  for readers of the nginx line. It is background, not a migration guide:
  a 1.x install upgraded to 2.1.0 or later through the packages does not go through it.

## Upgrading from 2.13

The cache storage library moved to a new on-disk format (major 10). The
optimizer's cache directory moves with it: the default is now
`/var/cache/pagespeed-optimizer/v4` (2.5 through 2.13 used `.../v3`), and the
`cache_dir_generation` the optimizer publishes in `pagespeed-shared.conf` is now
`4`. This applies to the optimizer worker, the nginx module and the
`WeAmp.PageSpeed.NativeAssets.*` NuGet packages.

- **HTML pages without a stated lifetime are no longer used from the cache
  without asking your site.** This concerns the Docker images, the Helm chart,
  the optimizer's own nginx module and the ASP.NET Core middleware. A page
  states a lifetime with `Cache-Control: max-age` above zero or with `Expires`. A
  standard WordPress site does not.
  - **nginx, Docker and Helm:** a page without a lifetime and without an `ETag`
    or `Last-Modified` is passed on without HTML optimization. Its images,
    stylesheets and scripts are still optimized. With an `ETag` or
    `Last-Modified` the page is still stored and optimized, and your site is
    asked before every use.
  - **ASP.NET Core:** a page without a lifetime is still optimized, but your
    application now makes it again for every request. An `ETag` or
    `Last-Modified` does not change that.
  - **To check your site,** request one page a few times:
    `curl -s -o /dev/null -D - https://example.com/ | grep -i x-pagespeed`. If it
    says `MISS` every time, the page is not stored. The nginx error log then also
    has a line "HTML pages of ... are passed on without optimization".
  - **To get it back,** let the site send a lifetime, for example
    `Cache-Control: max-age=300`. If you cannot change the site, set the lifetime
    in seconds yourself: `PAGESPEED_HTML_MAX_AGE=300` for the Docker images,
    `nginx.htmlMaxAge: 300` for the Helm chart, `pagespeed_html_max_age` in your own
    nginx configuration, or `HtmlMaxAgeSeconds` in ASP.NET Core.
    On nginx, Docker and Helm, the setting counts only for pages that the site
    sends without a `Cache-Control` header, and browsers and a CDN may keep those
    pages for this time too.
  - **Do not set it** when pages differ per visitor (logged in, basket, language
    or location) and the site does not say so with its own `Cache-Control`.
    Pages with `Cache-Control: private` or `Set-Cookie` are never stored, and a
    visitor who sends a cookie always gets the page from your site.
- **The cache starts empty.** The new optimizer opens a new volume in `v4/`. The
  first requests after the upgrade are misses and the cache refills as traffic
  arrives. Pick a quiet hour if your origin is sensitive to that.
- **The savings counters start from zero once** with this release, also when you
  keep your own `--cache-dir`. From then on they survive restarts.
- **Old cache files are now deleted.** Earlier releases left them for you to
  delete. When it starts, the optimizer removes the cache volumes in `v2/` and
  `v3/` that no process has open. It also removes unused volumes from its own
  cache directory: those of another cache format, and those an earlier
  `--cache-size` left behind. After that, the package removes `v1/`, `v2/` and
  `v3/`. A running web server can still hold an old volume; the next upgrade,
  or for `v2/` and `v3/` the next restart of the optimizer, then removes it.
  Files are removed only on a local file system; on NFS, SMB or FUSE, delete
  them yourself. On Windows, and wherever the optimizer's own directory is not
  named `v4`, only its own directory is cleaned. The directories themselves are
  removed only by the Linux packages; elsewhere, delete `v1/`, `v2/` and `v3/`
  yourself if you have them.
- **The disk needs room for both volumes at the first start.** The optimizer
  opens the new volume before it removes the old one. If there is too little
  room, stop the web server and the optimizer, delete the `cache-*` files in the
  old directory, and start both again.
- **Stop the old optimizer before you start the new one** when both use the same
  parent directory, also in a rolling update of containers that share the path.
  The package upgrade does this for you. At its start, before it opens its own
  cache, the new optimizer marks the older directories as retired, and it cannot
  tell whether another optimizer still works in one. If one does, its volume is
  safe while it runs, but its web servers turn the cache off until that optimizer
  restarts. Do not name the directory of a second optimizer `v1`, `v2` or `v3`
  beside a `v4`, for the same reason.
- **What stays.** The package keeps an old directory when a file in the web
  server's configuration directories or the optimizer's own settings name it,
  and any file the optimizer did not write. If your configuration names the path
  only in a file outside the standard directories (`/etc/nginx`, `/etc/apache2`,
  `/etc/httpd` without its links, such as `logs`, and `conf` under
  `/usr/local/nginx` or `/usr/local/openresty/nginx`), change it before you
  upgrade.
- **Access rules (`rsl_cap_enforcement`).** When an old directory has them turned
  on, the package removes only its volumes. A web server that is still configured
  for it reads the rules and the keys from there. They are frozen as they were at
  the upgrade, so change the cache path soon. Delete the directory by hand once
  no web server uses it.
- **Saved settings move along.** Settings saved through the admin console or the
  API (`pagespeed.json`) are copied from the most recent older directory when
  `v4/` has none. If that fails, the optimizer starts with default settings and
  logs an error: saved access rules are then not in force until you copy the
  file by hand and restart it. The original is never deleted, so a rollback
  finds it. The old
  directory then stays, with that file and `pagespeed-shared.conf`. Keep the two
  together, or delete the whole directory.
- **Repoint web-server configuration that names `v3`. This includes most nginx
  servers that use the optimizer.** The packages do not set the path on nginx:
  our installation guide has you write
  `pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v3/cache;`. Change
  it to `pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache;`
  everywhere it occurs. If you come from a release before 2.5, the line has `v2`
  or `v1`; change that to `v4` as well. An Apache install with the packaged
  `pagespeed_daemon.conf`, IIS, and nginx without that line need nothing. If your
  configuration names the cache path explicitly
  (`pagespeed_cache_path` or `pagespeed DaemonVolumePath` in nginx,
  `ModPagespeedDaemonVolumePath` in Apache), change `.../v3/cache` to
  `.../v4/cache` and restart the web server, then `pagespeed-optimizer`, which
  frees the disk space of the old cache. Until then, the optimizer marks the
  old directory as retired and a module that uses it serves without the
  optimizer's cache. The new nginx module logs one error that names the path to
  set, and `$pagespeed_cache_generation` reads `retired`.
- **If only `v4/` is writable for the optimizer** (a unit override with
  `ReadWritePaths=.../v4`), it cannot mark or empty the older directories and
  logs that at each start. Allow the parent directory, or delete them yourself.
- **Rolling back to 2.13.** Roll the optimizer and the web-server modules back
  together, and change a configured cache path back to `.../v3/cache`. The 2.13
  package creates `v3/` again if it is gone (create it by hand on a host without
  `systemd-tmpfiles`). The cache starts empty. Settings saved after the upgrade
  are in `v4/pagespeed.json` and do not come back by themselves; when you upgrade
  again, that file is used, not newer settings saved under 2.13. The `v4/` volume
  stays on disk until you delete it.
- **Containers: rolling back to 2.13.** The images keep the cache directly in
  `/data`, so there are no `v3/` and `v4/` directories and no path to change.
  Move the worker and nginx back to the same 2.13 tag. The cache starts empty,
  because 2.14.0 deleted the old volume at its start. The files
  `/data/cache-10-*` stay until you delete them or upgrade again; 2.14.0 then
  uses them again. Both versions use the same `/data/pagespeed.json`, so
  settings saved under one are also used by the other. The exception is image
  dimensions and script deferral: if you save a setting under 2.13, check both
  after the next upgrade, because they are then off again. With the Helm chart
  the cache is an `emptyDir` of the pod, so `helm rollback` starts with an empty
  cache, and settings saved in the console are gone with the old pod.
- **Helm: the chart refuses a cache that does not fit its volume.** When
  `worker.cacheSize` is not smaller than `cache.sizeLimit`, `helm upgrade` stops
  with an error that names both values, and the running release stays as it is.
  Earlier charts accepted this, and Kubernetes could evict the pod once the cache
  grew past the limit. If you raised only `worker.cacheSize`, for example to
  `2Gi`, set `cache.sizeLimit` as well, to at least 1.5 times that size: the
  default is `1536Mi`.
- **Helm: the worker's default memory limit is now `2Gi`, and `--reuse-values`
  keeps the old `1Gi`.** Upgrade with your own values file
  (`helm upgrade pagespeed weamp/pagespeed -f my-values.yaml`), or add
  `--set worker.resources.limits.memory=2Gi` to the command with
  `--reuse-values`. If you set `worker.resources` yourself, check that the limit
  is large enough for your number of worker threads.
- **Helm: a new pod starts without the settings saved in the console.** They are
  in the pod's `emptyDir`, and an upgrade to a new version replaces the pod. To
  keep a setting, pass it as a
  [worker flag](https://modpagespeed.com/docs/worker-configuration/#config-file-keys)
  in `worker.extraArgs`, with the flag and its value as two list items:

  ```yaml
  worker:
    extraArgs:
      - --webp-quality
      - '80'
  ```

  With the flag and its value in one item, such as `--webp-quality=80` or
  `--webp-quality 80`, the worker refuses to start and its container keeps
  restarting, while `helm upgrade` without `--wait` still reports the release as
  deployed. `--reuse-values` keeps your `extraArgs`. After a restart, a flag in
  `extraArgs` wins over the same setting saved in the console. Cache mode, font
  preload and turning off the quality cap have no flag: set them again in the
  console.
- **Give each optimizer its own cache directory.** Two optimizers that share one
  directory, with different `--cache-size` values, now remove each other's
  volume while the other is stopped.
- **Screenshot and waterfall captures are removed.** They answered 504 for every
  page in 2.13. `POST /v1/capture/waterfall` and `POST /v1/capture/screenshot`
  on the optimizer's own API now answer `410 Gone`. The ASP.NET Core
  middleware no longer forwards them, so there they reach your application,
  which normally answers `404`. The console's Waterfall and Visual diff pages
  are gone. `--allow-private-urls` and
  `PAGESPEED_ALLOW_PRIVATE_URLS` are accepted and ignored with one warning;
  remove them from your configuration.

### Image dimensions and script deferral are off by default

Two optimizer features can break pages, so they no longer run unless you switch
them on:

- **Image dimensions** added `width` and `height` to images without them. An
  image that the stylesheet sizes in only one direction was stretched: for
  example `max-width: 100%` without `height: auto`, or `height: 60px` without
  `width: auto`.
- **Script deferral** added `defer` to scripts that did nothing before first
  paint. It ran only with browser analysis on. Pages whose other scripts
  needed the deferred one earlier could break.

**Where it applies.** To pages that the optimizer itself rewrites: with the
Docker images and the Helm chart, and in the ASP.NET Core package (image
dimensions only). Nothing changes for the Apache, nginx and IIS modules: their
filters `insert_image_dimensions` and `defer_javascript` were already off by
default.

**Who notices.** Most sites need to do nothing. If your pages counted on the
added `width` and `height`, layout shift (CLS) can go up. If you use browser
analysis, scripts load as your pages write them again.

**ASP.NET Core: check your `appsettings.json`.** The `BasicWebApp` sample up to
2.13.0 had `"EnableImageDimensions": true`. The optimizer cannot tell a copied
line from a choice, so with that line the feature stays on.

**To switch them on:**

| Where                                   | Image dimensions                           | Script deferral                           |
| --------------------------------------- | ------------------------------------------ | ----------------------------------------- |
| Optimizer flag                          | `--enable-image-dimensions`                | `--enable-script-deferral`                |
| Container variable                      | `PAGESPEED_ENABLE_IMAGE_DIMENSIONS=true`   | `PAGESPEED_ENABLE_SCRIPT_DEFERRAL=true`   |
| `pagespeed.json` or `PATCH /v1/config`  | `"enable_image_dimensions": true`          | `"enable_script_deferral": true`          |
| ASP.NET Core, under `PageSpeed:Html`    | `"EnableImageDimensions": true`            | not available                             |
| C API                                   | `enable_image_dimensions = 1`              | not available                             |

The web console has a switch for each. Before you switch on image dimensions,
check your stylesheet: a rule that sets only a width needs `height: auto` (one
`img { height: auto; }` covers those), and a rule that sets only a height needs
`width: auto`. With script deferral on, test your pages. It defers nothing on a
page with an `async` script or an inline event handler.

**Existing settings keep loading.** `disable_image_dimensions` and
`disable_script_deferral` still work: `true` is off, and `false` in a
`pagespeed.json` you wrote yourself is on. If you ever changed a setting in the
web console or through the API, an earlier release wrote *all* settings to that
file, with `false` for these two whether you chose it or not. The optimizer
recognizes such a file, also when you removed a line or two from it. It ignores
the `false` and logs a warning. To keep the features on, set the new names. The
same holds if you go back to an earlier release that uses the same directory and
change a setting there: after the next upgrade the features are off until you
switch them on again.

**If you switch one off later**, purge the cache: stored pages keep the added
attributes until they are optimized again. The upgrade itself needs no purge,
because the cache starts empty.

## Upgrading to 2.13.0

Full list: [release notes 2.13](https://modpagespeed.com/docs/release-notes-2-13/).

- **Envoy: if your filter configuration has a `circuit_breaker` block, it now
  takes effect.** The breaker is off when the block is absent; a block without
  `enabled` turns it on. One breaker covers all origins: after
  `failure_threshold` consecutive failed fetches of resources to optimize
  (default 5), from any origin, PageSpeed stops those fetches on every site this
  Envoy serves, until test fetches succeed `success_threshold` times (default 2)
  after `timeout_ms` (default 30000). Server errors and failed fetches count as
  failures; 4xx responses do not. While it is open, resources that need a new
  fetch are left unoptimized; optimized resource URLs that were already handed
  out are still served, and HTML and proxied requests are not affected.
  PageSpeed's admin and health replies carry an `X-PageSpeed-Degraded` header
  meanwhile, and the breaker logs each change of its state, not each fetch.
  Remove the block, or set `enabled: false`, to keep the previous behaviour.
- **Flush the cache after upgrading.** Purge the HTML cache and the optimizer's
  cache once the new version is running. Cached entries from earlier releases
  are not guaranteed to match the new behaviour (for example, a Markdown copy
  cut off at the token limit stays in use until its page changes or the cache is
  purged).
- **Upgrade the nginx module and the worker together.** A worker from 2.6
  through 2.12 paired with a newer nginx module logs a warning each time nginx
  drops a cached entry, and may leave a re-fetched page not optimized until the
  worker is restarted or upgraded; responses stay correct.
- **HTTPS origins need a certificate with a Subject Alternative Name (Linux).**
  The bundled curl 8.24.0 no longer falls back to the subject Common Name when
  it checks the host name. This affects origin and proxy-origin HTTPS fetches by
  the curl fetcher on Linux for Apache, Envoy and nginx; Windows uses Schannel
  and is unaffected. The host name is still checked with `allow_self_signed`, so
  a self-signed or internal certificate without a Subject Alternative Name now
  fails. Reissue such certificates with a Subject Alternative Name that lists
  the host name.
- **IIS: `FetchHttps` now reads like on Apache and nginx.** HTTPS resources are
  fetched only when the value includes `enable` (the default). A value with only
  certificate keywords, such as `FetchHttps allow_self_signed`, now turns HTTPS
  fetching off; write `FetchHttps enable,allow_self_signed`. With
  `allow_self_signed` or `allow_unknown_certificate_authority`, the origin's
  certificate must still name the host in the fetched URL. For a `localhost` URL
  the module connects to `127.0.0.1` (and, if that fails, to `::1`), so the
  certificate must list that address. `allow_certificate_not_yet_valid` is not
  supported on IIS; it is ignored with a warning in the log.
- **IIS behind a TLS-terminating proxy: set `RespectXForwardedProto on`.** IIS
  used to apply `X-Forwarded-Proto` whatever `RespectXForwardedProto` said. A
  site behind a proxy that terminates TLS and sends `X-Forwarded-Proto: https`
  now needs `pagespeed RespectXForwardedProto on` in its `pagespeed.config` (or
  the machine-wide one) for the module to keep treating its pages as https.
  Without it, the module uses the scheme of the connection from the proxy. If
  the proxy reaches IIS on a port other than the default for that connection (80
  for http, 443 for https), that port now stays in the URL the module works
  with. Either bind the site to the default port for that connection behind the
  proxy, or map the public address onto the back-end one and fetch the back-end
  address from the server itself, for example for a site on port 8080:
  `pagespeed MapRewriteDomain https://www.example.com
  https://www.example.com:8080` and `pagespeed MapOriginDomain
  http://localhost:8080 https://www.example.com:8080`. Rewritten resource URLs
  then name the public address.
- **IIS: a refused cache purge is now answered `403`.** When `PurgeMethod` is
  set and the access rules refuse a request with that method, the module now
  answers it with `403` instead of passing it on to the site. If the site's own
  application uses a request method with the same name, set `PurgeMethod` to a
  different name.
- **IIS installer after IISpeed:** a server that already installed an affected
  version keeps the seeded default `pagespeed.config` files; remove them to let
  the IISpeed files apply again.
- **Agent traffic counting is on by default on every install.** Turn it off with
  `ModPagespeedAgentClassCounters off` (Apache), `pagespeed AgentClassCounters
  off;` (nginx), `pagespeed AgentClassCounters off` (IIS configuration file) or
  `AgentClassCounters: "off"` in a virtual host's `custom_options` (Envoy).
  Where `DaemonHtmlCache` was already on, the existing counters now count HTML
  pages and Markdown answers only, so their totals drop.
- **HTML cache grace window.** With an optimizer library that publishes C API
  1.18, `DaemonHtmlCache serve-cached-html` with `DaemonHtmlCacheServeScope
  agents` answers agents a stored page past a shorter origin lifetime, up to
  `DaemonHtmlCacheMaxAge`. A stored page past its lifetime is also removed when
  its origin now answers with something the cache would not store, or with a
  redirect or a 4xx other than 429. Removal on these answers applies only while
  `DaemonHtmlCacheGrace` is not 0. On IIS the same applies to Markdown copies
  under `serve-variants` too. Other modes are unchanged. Set
  `DaemonHtmlCacheGrace 0` to keep the earlier behaviour. With an older library
  nothing changes.
- **Apache and IIS: the HTML cache now checks the circuit breaker the way nginx
  does.** A request is not answered from the HTML cache while the breaker record
  cannot be read without waiting; it goes to the origin instead. After a breaker
  re-arm, the first request in a server process that finds it waits at most 250
  ms for the background check to adopt the re-arm; requests that find it while
  that check runs do not wait. If the check cannot adopt it (for example, the
  purge-epoch file cannot be read), the first such request of the next breaker
  interval waits again, so the wait is at most 250 ms per breaker interval (5
  seconds at most) in each process. A request that is not adopted in time goes
  to the origin.
- **Latency histograms reset** on upgrade (as on every restart), and their
  bucket bounds change.
- **Optimizer service unit (Linux packages):** the packaged systemd unit now
  sets `MemoryMax=75%` as a memory backstop for the worker; raise it with a
  drop-in if needed (see the comment in the unit). It also sets
  `OOMPolicy=continue`: when the browser used for browser analysis is killed for
  running out of memory, only the browser restarts and the service keeps
  running. The unit status no longer shows such a kill; watch the new
  `pagespeed_browser_chrome_sigkills_total` metric (`chrome_sigkills` in the
  browser status) instead.
- **Optimizer images over the decode budget** get no converted formats; a PNG or
  animated GIF beyond it is served unchanged (see
  [Changed](https://modpagespeed.com/docs/release-notes-2-13/#changed-1) in the release notes).
- **Image quality-check scores may differ very slightly** from earlier releases,
  because large images are now compared in tiles.
- **Quick-start (combined) Docker image:** 16 `PAGESPEED_*` variables that were
  ignored before now take effect (among them `PAGESPEED_AGENT_OPTIMIZE`,
  `PAGESPEED_WEB_BOT_AUTH`, `PAGESPEED_RSL_CAP_*`, `PAGESPEED_SVG_MODE`). Check
  their values first, because the optimizer does not start with an invalid
  value.
- **Docker images and Helm `worker.extraArgs`:** container arguments now reach
  the worker and come after the environment variables, so for single-value
  options the argument wins; repeatable options add up, and a switch turned on
  by an environment variable cannot be turned off by an argument.
- **Helm chart:** `cache.sizeLimit` now defaults to `1536Mi`. If you set
  `cache.sizeLimit` yourself, nothing changes; if you raise `worker.cacheSize`,
  keep `cache.sizeLimit` at 1.5 times it or more.
- **rpm-based systems:** `dnf remove pagespeed-optimizer` now keeps
  `/etc/pagespeed-optimizer/daemon.env` and `/var/cache/pagespeed-optimizer`. To
  delete them run `sudo rm -rf /etc/pagespeed-optimizer
  /var/cache/pagespeed-optimizer` after removing the package.
- **Critical CSS:** pages are re-validated once after upgrading, because the
  fingerprint of their combined CSS changes.
- **Screenshot and waterfall captures** answer 504 for every page in this
  release, because the optimizer's browser is isolated from the network (see the
  [Fixed entry](https://modpagespeed.com/docs/release-notes-2-13/#fixed-1) in the release notes and the API
  reference).

## Upgrading to 2.12.0

Full list: [release notes 2.12](https://modpagespeed.com/docs/release-notes-2-12/).

- **Behind a CDN or other shared cache, purge cached optimized resources**
  after upgrading; the security fixes in this release affect 2.11.0 and
  earlier, and the release notes recommend the purge.
- **Both caches start empty.** The new URL parser spells some URLs differently,
  so entries written by earlier versions are no longer read. Every resource is
  fetched and optimized again once. Nothing needs to be done.
- **Check the log for domain configuration warnings.** A `Domain` entry in
  Unicode that cannot be converted to punycode is ignored with a warning. An
  `Allow` or `Disallow` pattern with a Unicode host and no punycode form
  matches only the Unicode spelling; write it as `scheme://host` to match both.
- **`MapProxyDomain` with a rewrite domain is all or nothing.** Within one
  configuration scope, a mapping whose origin already has a proxy path or a
  `MapRewriteDomain` rewrite domain is refused with "conflicting proxies", and
  the refused proxy path is no longer proxied. A proxy path in a virtual host
  for an origin whose proxy path is configured server-wide is not affected. A
  `Domain http://` entry with no host is refused. To serve one origin under two
  paths, keep one `MapProxyDomain` and send the second path to the first with
  the web server's own rewrite or alias, or give each proxy path its own origin
  path. Search the log for "Cannot map" and "conflicting" after
  upgrading.
- **Web Bot Auth with more than one key source:** qualify each
  `WebBotAuthVerifiedBots` entry as `keyid@file=name` or
  `keyid@<WebBotAuthDirectoryHost>=name`, or use the key's JWK thumbprint as
  the key id. On the worker, with more than one `--web-bot-auth-key-directory`,
  write each `--web-bot-auth-verified-bots` entry as `keyid@host=name`, where
  `host` is the host of the key directory the key comes from; if two
  directories share a host, use the key's thumbprint as the key id. Any other
  entry is labelled `signed-agent`, and a warning is logged at load.
- **RSL-CAP with both `RslCapKeyDirectoryFile` and `RslCapKeyDirectoryUrl`:**
  qualify `RslCapIssuer` as `issuer@file` or `issuer@<RslCapDirectoryHost>`. On
  the worker, with more than one `--rsl-cap-key-directory`, write
  `--rsl-cap-issuer` as `issuer@host`. An unqualified pin accepts no token
  (`401`).
- **Optimizer nginx module (reverse-proxy nginx): `pagespeed_vouch_hosts` for
  regular-expression and wildcard server names.** A server block whose `server_name` entries are regular expressions
  or trailing wildcards needs its host names listed with `pagespeed_vouch_hosts`
  to keep agent optimization and stylesheet inlining and flattening. nginx logs
  a warning at startup for a block whose names are all of that kind. See
  [Agent optimization](https://modpagespeed.com/docs/agent-optimize/).
- **The HTML cache can start storing and serving by itself.** With this module
  and `pagespeed-optimizer` 2.12.0 both installed, a site set to
  `serve-variants` or `serve-cached-html` that stayed in `report-only` only
  because the worker ran with `--agent-optimize` in `--html-mode full` now
  starts storing and serving. If you relied on that, set
  `DaemonHtmlCache report-only` explicitly before upgrading.
- **`DaemonHtmlCacheAgentDefaultMaxAge` covers more pages.** A site that sets it
  also stores pages that send only an `ETag` or `Last-Modified`. To preview
  which pages this adds, run `report-only` (or the setting at 0) and read
  `daemon_html_would_store_validators_only`.
- **JavaScript savings statistics may need a new baseline.** Inline scripts now
  count in `javascript_inline_total_bytes_saved` and
  `javascript_inline_total_original_bytes`, so `javascript_total_bytes_saved`
  and `javascript_total_original_bytes` read lower on sites with inline scripts.

## Upgrading to 2.11.0

Full list: [release notes 2.11](https://modpagespeed.com/docs/release-notes-2-11/). Five more 2.11.0
actions are described in the
[upgrade guide](https://modpagespeed.com/docs/upgrade/): request options
(`RequestOptionOverride`, `AllowAllRequestOptions`), standby instead of `off`,
nginx internal redirects and Apache `ErrorDocument` (all under "Settings to
check after upgrading"), and the `WebpTimeoutMs` default, now 5000 ms (under
"Changed defaults").

- **Restart fully.** Stop the web server and the optimizer service, then start
  the optimizer and then the web server; a graceful reload is not enough. For
  the lower disk write load to take full effect, clear the operating system's
  page cache or reboot after the restart.
- **Caches are rebuilt.** No cache action is needed; expect more origin fetches
  for a while. Before rolling `pagespeed-optimizer` back, purge its cache
  fully; before rolling the module back on a server that ran with
  `FetchWithGzip on`, clear the PageSpeed cache.
- **Some domain mappings are refused.** `ShardDomain`, `MapProxyDomain` and an
  `ExperimentSpec` alternate origin refuse a wildcard (`*` or `?`) source
  domain, and a mapping whose source or target is not a valid URL (for example
  a non-ASCII host not written in its `xn--` form). Check the log for
  "Cannot map".
- **Pages that use `defer_javascript`:** refresh them in any CDN or proxy
  cache after the upgrade; until then their element `onload` handlers do not
  run.
- **Same-host front proxy:** use a standard client-address header such as
  `X-Forwarded-For` or `X-Real-IP` for `RemoteIPHeader` (Apache) or
  `real_ip_header` (nginx).
- **In-place optimization is stricter.** Static assets reachable only through
  a rewrite are no longer optimized in place; serve them under their own URL.
  With Apache `UseCanonicalName On` it applies to the `ServerName` only. On
  Envoy, set `normalize_path: true` on the HTTP connection manager.
- **IIS: the installer adds a second module entry, `PageSpeedFinalView`.** It
  loads the same `pagespeed_iis.dll` and is listed first in
  `system.webServer/modules`. If you register the module by hand, add it the
  same way (the commands are in the release notes). With Shared Configuration,
  upgrade every server that shares it together, or take the servers not yet
  upgraded out of rotation.
- **Docker: generated tokens are no longer logged.** When you do not set
  `PAGESPEED_API_TOKEN` or `PAGESPEED_PURGE_TOKEN`, the container images write
  the generated values to `/data/generated-tokens` (mode 0600; the path follows
  `DATA_DIR`) instead of printing them to the log. Read them with
  `docker exec <container> cat /data/generated-tokens`.
- **HTML cache: cookies named `sid`, `auth`, `token` or `jwt`** now always
  bypass the shared HTML cache. An ignore-list entry that names such a cookie
  (`DaemonHtmlCacheIgnoreCookies`) is accepted with a warning and has no
  effect. Pages stored before the upgrade are fetched once and stored again.
- **HTML cache users: upgrade the optimizer first.** The serving modes need an
  optimizer library with C API 1.15 or later; with an older library they run as
  `report-only`. Behind a TLS-terminating proxy, set `RespectXForwardedProto on`
  only where every request comes through that proxy. If you roll the module
  back past this release, purge each site's HTML cache.

## Upgrading to 2.10.0

Full list: [release notes 2.10](https://modpagespeed.com/docs/release-notes-2-10/).

- **Check that your optimized pages still inline, combine and size the assets
  they did.** The optimizer uses a stylesheet, script or image in an optimized
  page only when your server marks it shareable: not `Cache-Control: private`
  or `no-store`, no `Vary` beyond `Accept-Encoding`, and no `Set-Cookie`
  (load-balancer affinity cookies count). Other assets are no longer inlined,
  combined or sized, so pages can be larger or make more requests. `/v1/stats`
  counts the refusals under `subresource_refusals`, and the worker log names
  each origin once with the reason.
- **Agent optimization fetches only public origins by default.** If a site you
  optimize is served from an internal address, list it with the worker flag
  `--agent-render-private-origins` (container:
  `PAGESPEED_AGENT_RENDER_PRIVATE_ORIGINS`). The worker logs a warning naming
  the flag the first time it skips such a site.

## Upgrading to 2.9.0

Full list: [release notes 2.9](https://modpagespeed.com/docs/release-notes-2-9/). 2.9.2 needs no action
beyond a matched upgrade; if you build nginx yourself for a portable module
tarball, use nginx 1.30.7.

- **One recompute.** Each stylesheet, script and image is optimized again the
  first time it is requested, so expect extra CPU use and some responses served
  as the original until that completes.
- **`MapProxyDomain` and `LoadFromFile`.** A resource under a proxied path is
  fetched from the proxied origin, or through a `LoadFromFile` rule written for
  that origin, even when a `LoadFromFile` rule also covers the proxy path. If
  you mirrored proxied files under the document root to avoid origin fetches,
  those files are no longer read; add a `LoadFromFile` rule for the origin.
- **Negative rewrite deadlines.** If `RewriteDeadlinePerFlushMs` or
  `InPlaceRewriteDeadlineMs` is below zero, requests for rewritten resources
  now wait up to `NegativeDeadlineFetchWaitMs` (1000 ms by default) and then
  serve the original. Raise it to wait longer.
- The cookie, `.htaccess`, `ExperimentSpec` and `RequestOptionOverride` items
  of 2.9.0 are under "Settings to check after upgrading" in the
  [upgrade guide](https://modpagespeed.com/docs/upgrade/).

## Upgrading from 2.8.x

- **The cache starts empty.** Entries stored by earlier versions are never
  used: they stay in the volume until they are evicted, and the cache refills
  as traffic arrives. The cache directory and file do not change. During a
  rolling restart, old and new processes do not share entries, so the hit rate
  stays low until every process runs the new version.
- **Fewer cache hits for traffic with cookies.** A page fetched for a request
  that carries a `Cookie` header is cached and shared only when the origin
  sends `Cache-Control: public` or an `s-maxage` above zero, and a cached page
  is served to such a request only with the same mark. Sites that set a cookie
  on every request (analytics, consent) will see fewer cache hits and more
  requests reaching the origin unless they mark the pages that are the same
  for every visitor, for example `Cache-Control: public, max-age=600`. Do not
  mark pages that differ per visitor. "Page" here means every response that is
  not a stylesheet, script or image.
- **Static assets without Cache-Control.** On those same sites, stylesheets,
  scripts and images that the origin serves without `Cache-Control` (or
  `Expires`) are no longer cached from a request that carries a cookie, so
  they are cached less until the origin sends an explicit `max-age`. Most real
  assets already have one.
- **Server blocks keep their own entries (nginx module).** Server blocks
  that share a cache path no longer share cached entries or optimized
  variants, also when they list the same host names; each block stores its
  own copy of a URL. A block's entries belong to its `server_name` list and
  its `listen` addresses, so changing either starts that block with an empty
  cache.
- **Authorization** handling is unchanged.

## Upgrading from 2.4.0

The cache storage library moved to a new on-disk format (major 9: the document
checksum covers the fixed document header, so a damaged header field reads as
a miss instead of being served). The optimizer's versioned cache directory
moves with it: the default is now `/var/cache/pagespeed-optimizer/v3` (2.4.0
used `.../v2`), and the `cache_dir_generation` the optimizer publishes in
`pagespeed-shared.conf` is now `3`. This applies to the optimizer worker, the
nginx module and the `WeAmp.PageSpeed.NativeAssets.*` NuGet packages.

- **The cache starts empty.** The new optimizer opens a new volume in `v3/`
  and never reads `v2/`. The first requests after the upgrade are misses and
  the cache refills as traffic arrives -- pick a quiet hour if your origin is
  sensitive to that.
- **The old cache is left on disk.** Nothing deletes `v2/` for you. A
  rollback to 2.4.0 reopens it still warm; once you will not roll back,
  delete it (`rm -rf /var/cache/pagespeed-optimizer/v2`). The disk needs
  room for both volumes until you do. The package prints a notice whenever
  a loaded web-server configuration still names `v2`.
- **Rolling restarts use separate files.** Old and new versions never share
  a cache file, so disk use temporarily doubles and the hit rate stays low
  until every process runs the new version.
- **Repoint web-server configuration that names `v2`.** A default package
  install needs nothing. If your configuration names the cache path
  explicitly (`pagespeed_cache_path` in nginx, `ModPagespeedDaemonVolumePath`
  in Apache), change `.../v2/cache` to `.../v3/cache` and restart the web
  server. The nginx module compares the generation published beside the
  configured path with its own and, on a mismatch, keeps serving with its
  cache turned off; see the section below for the log line and variables.

## Upgrading from 2.1.0

The cache storage library moved to a new on-disk format (major 8: CRC-32C
document checksums). A cache directory holds one format, so the optimizer's
versioned cache directory moves with it: the default is now
`/var/cache/pagespeed-optimizer/v2` (2.1.0 used `.../v1`), and the
`cache_dir_generation` the optimizer publishes in `pagespeed-shared.conf`
is now `2`.

- **The cache starts empty.** The new optimizer opens a new volume in `v2/`
  and never reads `v1/`. The first requests after the upgrade are misses and
  the cache refills as traffic arrives -- pick a quiet hour if your origin is
  sensitive to that.
- **The old cache is left on disk.** Nothing deletes `v1/` for you. A
  rollback to 2.1.0 reopens it still warm; once you will not roll back,
  delete it (`rm -rf /var/cache/pagespeed-optimizer/v1`). The disk needs
  room for both volumes until you do. The package prints a notice
  whenever it finds `v1/` during an install or upgrade.
- **Repoint web-server configuration that names `v1`.** A default package
  install needs nothing. If your web-server configuration names the cache
  path explicitly (`pagespeed_cache_path` in nginx,
  `ModPagespeedDaemonVolumePath` in Apache), change `.../v1/cache` to
  `.../v2/cache` and restart the web server. A serving module that checks
  the generation refuses to attach when the generation published beside the
  configured path differs from its own, and says so in the error log; it
  does not go looking for another directory.
- **The nginx module checks the generation for you.** At start, on every
  reload, and whenever the optimizer rewrites `pagespeed-shared.conf`, it
  compares the optimizer's `cache_dir_generation` with its own. On a
  mismatch it keeps serving, with its cache turned off (requests go straight
  to the origin; nothing is read, stored or sent to the optimizer), and logs
  one error:

  ```
  [error] ... pagespeed: cache-directory generation mismatch: this module is
  generation 2, the optimizer (/var/cache/pagespeed-optimizer/v1/pagespeed-shared.conf)
  is generation 1 -- the optimizer is older than this module. ...
  ```

  Upgrade both packages to the same release, or run both containers from the
  same image tag. The cache comes back on by itself, without a reload, once
  the optimizer publishes the matching generation (the error log then says
  "now matches"). The variable `$pagespeed_cache_generation` reads `match`,
  `mismatch` or `unknown` (an optimizer that publishes no generation; the
  module then warns once and uses the cache as before), and
  `$pagespeed_cache_generation_module` / `$pagespeed_cache_generation_optimizer`
  hold the two numbers. Put them in a `log_format`, or in a status location
  restricted to your monitoring hosts. A module older than this release does
  not check, so "upgrade together" (the last point in this list) still
  applies.
- **Containers: the old cache file stays in the volume.** The container
  images do not use a `v<N>` directory: the worker always opens
  `--cache-path /data/cache.vol`, and the cache library names the real file
  after its format, so the new build creates `/data/cache-8-<hex>.vol` next
  to 2.1.0's `/data/cache-7-<hex>.vol` in the same volume. Nothing removes
  the old one (it is `CACHE_SIZE` bytes, 1 GiB by default), and on a named
  volume (the compose files) it stays until you delete it. Once the new
  build is serving and no 2.1.0 container still mounts the volume, delete it:
  `docker compose exec worker sh -c 'rm -f /data/cache-7-*.vol /data/cache.vol-7-*.small'`.
  Do not delete it while an old build still runs, and never delete a
  `cache-8-*` file. The Helm chart's cache is a per-pod `emptyDir`, which an
  upgrade replaces, so nothing is left behind there.
- **Compose: the worker and nginx now share one PID namespace.** This
  release's cache library is safe across PID namespaces, but older builds
  recover the cross-process write lock from a holder whose PID looks gone,
  and a live holder in another container does. While an old and a new build
  share a named volume during the upgrade, two writes could then overlap,
  so the compose files put every container that mounts the volume in the PID
  namespace of a `pidns` service. It runs the digest-pinned Kubernetes pause
  image, so an image upgrade never recreates it. Restarting the worker or
  nginx leaves the other running; stopping or recreating `pidns` stops both
  (`docker compose up -d` starts all three again). If you run your own
  compose file, do the same, with an anchor image that does not change with
  the release: `pid: "service:<anchor>"` on every container that mounts the
  volume. The Helm chart (0.3.5) sets `shareProcessNamespace: true`; there
  the cache is per pod, so builds never mix, and the setting keeps the same
  layout and makes the pause container PID 1. Keep the cache on a local
  filesystem (NFS and SMB are untested).
- **The optimizer's systemd unit admits one more system call, `mincore`.**
  The cache library now checks whether data is already in memory before it
  asks the kernel to read ahead, and `mincore` is outside
  `@system-service`. The unit's allow-list is now
  `SystemCallFilter=@system-service mincore`, and `SystemCallLog=` no longer
  logs it. If you replaced the unit's filter with your own, add `mincore`, or
  the optimizer is killed with `SIGSYS` when it reopens its cache.
- **Upgrade the optimizer and the serving module together.** They must link
  the same cache library. An older module next to a newer optimizer (or the
  reverse) opens a different volume file instead of sharing one. The
  packages depend on each other at the exact same version, which prevents
  this for package installs; container deployments get it from the single
  image tag the Helm chart and the compose files use for both images.

## Upgrading from 1.x (1.15)

Upgrading a mod_pagespeed 1.x (1.15) install to 2.1.0 is an in-place package
upgrade, boring by design and proven by in-place upgrade rehearsals:

- **Upgrade the package.** `apt upgrade mod-pagespeed` (or the yum/dnf
  equivalent). The `mod-pagespeed` package depends on the
  `pagespeed-optimizer` package at the exact same version, so the daemon is
  pulled in automatically. 2.1.0 runs the 1.x module lineage on top of a
  separate optimization daemon; your existing module configuration carries
  over.
- **Start order is handled.** At boot, the packaged systemd unit orders the
  daemon ahead of the web server and counts it as started only once its
  notify socket exists. During the upgrade itself, when you start things by
  hand rather than booting, start (or restart) `pagespeed-optimizer` first,
  then the web server.
- **The cache is not purged — it is side-stepped.** 1.15 already stores its
  cache in a Cyclone volume (`cyclone.dat` under the file-cache path), and
  the 2.1.0 daemon opens its own new volume — format major 8, with the format
  carried in the filename, under its own cache directory
  (`/var/cache/pagespeed-optimizer/v2`) — and never touches the old file.
  There is no purge storm: the old file stays where it is, and a rollback to
  1.x reopens it still warm unless you deliberately deleted it. Nothing
  removes the old file for you — delete it yourself once you are confident
  you will not roll back.
- **First requests are cold.** The new volume starts empty: the first
  requests after the upgrade are cache misses and the cache refills as
  traffic arrives. Nothing is lost that cannot be rebuilt, but hit rate dips
  and origin fetches rise until the cache is warm — pick a quiet hour if your
  origin is sensitive to that.

The free-space check and the manual start order written for 2.0 installs in
the next section apply to the 1.x upgrade exactly the same way, with one
difference: the 2.0→2.1.0 files share one cache directory, while the 1.15
volume and the 2.1.0 volume live in different directories (the 1.x file-cache
path versus `/var/cache/pagespeed-optimizer/v2`). Both files exist during
the upgrade either way, so the disk needs room for the second volume.

## Upgrading from 2.0

mod_pagespeed is licensed under the Apache License 2.0. Coming from a 2.0 install:

- **The cache starts empty.** 2.1.0 uses a new on-disk cache format. The 2.1.0
  binary opens a new cache file instead of converting the 2.0 one, so the
  first requests after the upgrade are misses and the cache refills as
  traffic arrives. Nothing needs configuring and nothing is lost that cannot
  be rebuilt, but hit rate dips and origin fetches and optimization work rise
  until it is warm -- pick a quiet hour if your origin is sensitive to that.

  **Check free space first.** Both files exist during the upgrade, so the
  cache directory needs free space at least equal to your configured cache
  size on top of what the 2.0 volume already occupies. With that room, leave
  the 2.0 file in place -- it is what makes a rollback warm -- and delete it
  once you are confident you will not roll back. Without it, **stop the
  daemon, delete the 2.0 cache file, then start 2.1.0**: the new volume is
  extended to its full configured size during startup, ahead of any cleanup,
  so starting first on a directory sized for one volume can exhaust the disk.
  Allocation is sparse, so this would not fail at the upgrade -- it would fail
  hours later, mid-traffic, as the cache warms. A rollback to 2.0 reopens the
  2.0 file, still warm, unless you deleted it: 2.1.0 leaves format-stamped
  volumes of other formats alone, so neither a cache purge nor the module's
  automatic open-failure recovery takes the rollback away. Nothing removes the 2.0 file
  for you -- deleting it is your step, once you are confident you will not
  roll back.

- **Start the optimizer before the web server.** The volume filename carries
  the cache format, so the 2.1.0 daemon opens a new file. Until it has started
  and created that file, the only volume in the directory is the 2.0 one, and
  a web server that starts in that window creates the new file itself instead
  of attaching to the daemon's. The serving module will not paper that over:
  it **refuses to start**, so the web server does not come up at all rather
  than quietly serving unoptimized. The order is: upgrade and start the
  optimizer, let it create its volume, then start the web server. A file left
  behind by a refused start can be removed once the optimizer is up.

  **At boot the packaged unit handles this for you.** The optimizer is ordered
  ahead of `apache2.service`, `httpd.service` and `nginx.service`, and counts
  as started only once its notify socket exists, so the web server is not
  released until the volume is there. The nginx half of that ordering is new
  in 2.1.0, so it applies from a packaged 2.1.0 install onward. The manual order
  above is what applies during the upgrade itself, when you start things by
  hand rather than booting. If your web server runs under some other unit
  name, order it yourself with a `Before=` drop-in on
  `pagespeed-optimizer.service`.
- **Nothing you must do.** An unchanged 2.0 configuration starts. A retired
  2.0 setting is accepted and ignored, with a startup warning that names it
  so it can be removed.
- **`pagespeed-shared.conf`** keeps schema version 1. Keys that 2.1.0 no longer
  writes read as missing to a 2.0-era reader, which keeps its defaults, so a
  mixed-version window during a package upgrade is harmless.
  `agent_optimize_entitled` keeps its historical name and mirrors the
  `--agent-optimize` flag.
- **HTTP API.** `/v1/license/*` no longer exists (404), and `/v1/health` has
  no `license` object and no `checks.license` entry. Monitoring that keyed on
  `checks.license.pass` should key on `ready` / `status` instead. The
  `x-pagespeed-warn` response header is never emitted.
- **agent_optimize, `/llms.txt`, browser analysis** are enabled by their
  operator flags alone.
- **Outbound traffic.** The daemon makes no request of its own accord. The
  only egress is what you configure: origin fetches and, if enabled, the Web
  Bot Auth / RSL-CAP key directories.

## 2.1.0 host packages: the system-call filter is enforced by default

This section applies to the `pagespeed-optimizer` deb/rpm host packages only
(containers have no systemd; the container runtime's seccomp profile is the
filter there, unchanged). It covers an upgrade from a 2.0 host package, from
an earlier 2.1.0 release candidate, or from 1.x -- for which the filter is
simply new.

**What changes.** The daemon's systemd unit now carries an enforcing
system-call allow-list: `SystemCallFilter=@system-service` minus
`@privileged @resources`, plus `RestrictNamespaces=yes`. On the first call
outside that set the kernel terminates the daemon with `SIGSYS` (exit status
31). Earlier 2.1.0 release candidates shipped the same unit log-only and offered
enforcement as an opt-in drop-in (`10-syscall-filter-enforce.conf.example`);
that file is retired, and if you installed it into
`/etc/systemd/system/pagespeed-optimizer.service.d/` it is now redundant --
remove it (`systemctl daemon-reload && systemctl restart pagespeed-optimizer`)
so `systemctl cat` shows one copy of the profile. 2.0 host packages shipped
no syscall filter at all. The package restarts the service on install, so an
upgraded host enforces from that restart; the unit keeps
`SystemCallLog=~@system-service`, so every call outside the group is still
written to the audit log as before.

**Why it is safe to ship enforcing.** The allow-list was decided from a
syscall census of the daemon across Debian 12, Ubuntu 24.04 and AlmaLinux 9
(every measured posture -- cold start, cache create and peer open, the sockets,
the management API with real requests, purge, reload, shutdown, and the daemon
under its own unit as the unprivileged `pagespeed` user -- is inside the set),
and the package's own verification runs the real daemon and a real headless
Chrome under the enforcing profile on every build and asserts no kill.

**Browser analysis.** Headless Chrome's own sandbox makes a handful of calls
the daemon's list does not admit. The package ships that re-admission list
(`20-browser-analysis.conf`) **installed and active** as a vendor drop-in next
to the unit -- `/usr/lib/systemd/system/pagespeed-optimizer.service.d/`
(`/lib/systemd/system/...` on Debian-family hosts) -- so browser analysis
works under the enforcing unit with no extra step. If you had installed the
earlier example copy of that file under `/etc/systemd/system/`, it now
shadows the vendor copy with identical content; remove it so the packaged
version is the one in force on future upgrades. The file only adds to the
unit's allow-list, so the earlier warning never to install it without its
companion no longer applies.

A host that does not run browser analysis can take the narrower daemon-only
profile back by masking the vendor file with an empty file of the same name
under `/etc` (systemd lets a same-named drop-in in `/etc` replace the vendor
one, and an empty drop-in contributes nothing):

```bash
sudo install -D -m 0644 /dev/null \
  /etc/systemd/system/pagespeed-optimizer.service.d/20-browser-analysis.conf
sudo systemctl daemon-reload && sudo systemctl restart pagespeed-optimizer
```

With it masked the daemon starts and serves; browser analysis refuses to
initialize, reports `browser_sandbox: "unavailable"` and names the restriction
in the journal. It never falls back to an unsandboxed browser. Masking is a
tightening, not the opt-out.

**How to opt out.** The documented way back to the log-only posture is a
drop-in of your own, copied from the shipped example:

```bash
sudo install -D -m 0644 \
  /usr/share/doc/pagespeed-optimizer/90-syscall-filter-off.conf.example \
  /etc/systemd/system/pagespeed-optimizer.service.d/90-syscall-filter-off.conf
sudo systemctl daemon-reload && sudo systemctl restart pagespeed-optimizer
```

It resets `SystemCallFilter=` and `RestrictNamespaces=` (an empty assignment
clears the directive), and it survives `apt upgrade` and `dnf upgrade`: the
package writes its vendor files under `/usr/lib/systemd` (`/lib/systemd` on
Debian-family hosts) and never under `/etc/systemd`, so no upgrade can touch,
prompt on, or re-create anything there. The `90-` prefix must stay -- systemd
applies drop-ins in lexical order of their names regardless of directory, and
the reset has to sort after every vendor drop-in to win. Do not edit the unit
under `/usr/lib` or `/lib` instead; an upgrade overwrites it. Remove the file
and repeat the two commands to go back to enforcing.

**How to confirm which posture you are in.** Ask systemd, not the daemon:

```bash
systemctl show -p SystemCallFilter pagespeed-optimizer
# enforcing -> a long allow-list (no leading '~')
# opted out -> SystemCallFilter=~   (an empty deny-list: nothing is filtered)
systemd-analyze security pagespeed-optimizer
```

The `syscall_filter` field on `GET /v1/health` reports `"filtered"` in both
postures, because `SystemCallLog=` is itself a seccomp filter; it tells you a
filter is attached, not which one.

**How to diagnose a SIGSYS.** Three surfaces, and which one you see depends on
who was killed and whether `auditd` is running:

1. `systemctl status pagespeed-optimizer` -- `code=dumped, status=31/SYS` means
   the daemon itself was killed (no dump is written; `LimitCORE=0`).
2. `journalctl -u pagespeed-optimizer` -- `Chrome exited (status=0, signal=31)`
   means the browser was killed; the daemon keeps running and relaunches it
   after a back-off.
3. The kernel's audit record, type `1326`, names the call by **number**
   (`syscall=N`):

   ```bash
   systemctl is-active auditd
   # active   -> ausearch -m SECCOMP -ts recent -i     (-i prints the name)
   # inactive -> journalctl -k | grep 'type=1326'       (the kernel ring; audit records
   #             carry no unit field, so `journalctl -u` cannot select them)
   # a KILL reads sig=31 (code=0x8...); lines with sig=0 code=0x7ffc0000 are the
   # log filter's records, not kills
   ausyscall <N>          # number -> name, from the audit package
   ```

   When `auditd` runs (the default on RHEL/AlmaLinux/Rocky) it owns the audit
   socket and these records never reach the journal -- an empty journal there
   means nothing was read, not that nothing was killed.

Report the syscall name (with the Chrome version if the browser was the
victim). A name missing from the browser profile is a defect in the shipped
file and is fixed there; opting out is the bridge, not the destination.

## Appendix: the 1.x → 2.0 architecture change (nginx line)

mod_pagespeed 2.0 was the nginx-centric rewrite: it replaced the 1.x
in-process filter pipeline with the three-component architecture (serving
module + optimization daemon + shared cache) that mod_pagespeed 2 converges on. If
you upgrade a 1.x install to 2.1.0 through the packages, the change described
below is absorbed by the packages themselves -- you do not migrate anything
by hand. This appendix remains for readers who ran the 2.0 line, who run
ngx_pagespeed and are moving to the mod_pagespeed 2 nginx module, or who want the detail
of what changed under the hood.

### Architecture differences

mod_pagespeed 1.x processed responses synchronously inside the web server. A
RewriteDriver instance managed a pipeline of 60+ filters that ran during the request,
each modifying the HTML response in sequence. Filters had carefully managed
inter-dependencies, and the nginx port (`ngx_pagespeed`) adapted Apache's output
filter chain to nginx's event-driven model.

ModPageSpeed 2.0 replaces this with three cooperating components:

1. **Nginx interceptor** -- a thin C++ nginx module that classifies requests, serves
   cached variants via zero-copy mmap reads, and proxies cache misses to the origin.
2. **Factory worker** -- a standalone C++ process (libuv event loop) that receives
   notifications from nginx, reads original content from cache, optimizes it, and writes
   variant alternates back to cache.
3. **Cyclone cache** -- a memory-mapped disk cache shared between nginx and worker.
   Each URL can have multiple alternates keyed by a 32-bit capability bitmask encoding
   image format, viewport class, pixel density, Save-Data, and transfer encoding.

The key behavioral difference: in 1.x, every response was transformed in-flight, adding
latency to every request. In 2.0, the first request gets the original response
(`X-PageSpeed: MISS`). The worker optimizes it asynchronously, and subsequent requests
get the optimized variant (`X-PageSpeed: HIT`) with zero processing overhead.

### What was removed

**RewriteDriver and the filter pipeline.** The entire 2000+ LOC orchestration layer is
gone. There is no filter ordering, no filter dependencies, no `RewriteContext`. The
worker dispatches on content type (HTML, CSS, JS, Image) and each path runs
independently.

**HTTP/1.1 workaround filters.** These filters solved problems that HTTP/2 makes
irrelevant:

| Removed filter | Reason |
|----------------|--------|
| `combine_css` | HTTP/2 multiplexing eliminates round-trip cost of multiple files |
| `combine_javascript` | Same as above |
| `sprite_images` | HTTP/2 and modern image formats make spriting counterproductive |
| `inline_css` / `inline_javascript` | Replaced by targeted critical CSS injection |
| `lazyload_images` (JS-based) | Replaced by native `loading="lazy"` attribute injection |
| `defer_javascript` | Standard `defer` and `async` attributes are the correct solution |

**Apache httpd integration.** ModPageSpeed 2.0 does not run inside Apache. If you use
Apache as your application server, deploy the nginx interceptor + worker in front of it
as a reverse proxy. (This restriction was specific to the 2.0 line: since 2.1.0 the Apache
module is first-class again -- see "What about Apache?" in the FAQ below.)

**Per-filter configuration.** `ModPagespeedEnableFilters` and `ModPagespeedDisableFilters`
directives do not exist. Optimizations are enabled by default and controlled at the
content-type level.

### What is new

**Variant-aware caching.** A single URL can have multiple cached variants: WebP for
Chrome, AVIF for supporting browsers, optimized JPEG as fallback, each at mobile/tablet/
desktop viewport sizes, at 1x and 2x pixel densities, with and without Save-Data. The
cache stores all variants as alternates and selects the best match per request.

**Image format negotiation.** The nginx interceptor reads the `Accept` header and serves
the best available format. No URL rewriting, no `.webp` extensions, no JavaScript
detection. The original URL serves different bytes based on client capabilities.

**SVG auto-vectorization.** Simple images (illustrations, screenshots, icons) are
automatically converted to resolution-independent SVG using VTracer. A single SVG
variant replaces the entire viewport/density matrix for qualifying images.

**Learned quality prediction.** Machine learning models predict the optimal encoder
quality setting for each image to hit a target SSIMULACRA2 perceptual quality score.
This eliminates the guesswork of fixed quality settings.

**Browser analysis.** A headless Chrome instance renders pages to extract critical CSS
and identify the LCP element. This produces more accurate results than static HTML
analysis alone.

**Web console.** A built-in SvelteKit dashboard at `/console/` provides cache
inspection, real-time stats, image comparison, and configuration editing.

**ASP.NET Core middleware.** `WeAmp.PageSpeed.AspNetCore` brings HTML optimization to
.NET applications without nginx, using the same `libpagespeed` library via P/Invoke.

### Configuration migration

#### Worker flags (replace filter directives)

| 1.x Directive | 2.0 Worker Flag | Notes |
|---------------|-----------------|-------|
| `ModPagespeedEnableFilters` | (automatic) | All optimizations enabled by default |
| `ModPagespeedDisableFilters rewrite_images` | `--disable-image` | Disables all image optimization |
| `ModPagespeedDisableFilters rewrite_css` | `--disable-css` | Disables CSS minification |
| `ModPagespeedDisableFilters rewrite_javascript` | `--disable-js` | Disables JS minification |
| `ModPagespeedDisableFilters prioritize_critical_css` | `--disable-html` | Disables HTML processing |
| `ModPagespeedCacheSizeMb 200` | `--cache-size 209715200` | Size in bytes |
| `ModPagespeedFileCachePath /var/cache` | `--cache-path /shared/cache.vol` | Single file, not directory |

#### Nginx directives

| 1.x Directive | 2.0 Directive |
|---------------|---------------|
| `pagespeed on;` | `pagespeed on;` |
| `pagespeed FileCachePath ...;` | `pagespeed_cache_path /shared/cache.vol;` |
| `pagespeed Disallow /pattern;` | `pagespeed_disallow /pattern;` |

Settings like the worker socket path and HTML processing toggle are
now configured on the worker side (via CLI flags or `PATCH /v1/config`) and shared
with nginx automatically via `pagespeed-shared.conf`, which the worker writes next
to the cache file.

#### Image quality

| 1.x Directive | 2.0 Equivalent |
|---------------|----------------|
| `ModPagespeedJpegRecompressQuality 85` | Learned quality prediction (automatic) |
| `ModPagespeedWebpRecompressQuality 80` | Learned quality prediction (automatic) |
| `ModPagespeedImageMaxRewritesAtOnce 8` | Worker handles concurrency internally |
| `ModPagespeedImageInlineMaxBytes 3072` | Not applicable (no inline images) |

To disable learned quality and use fixed quality settings, pass `--no-learned-quality`
to the worker. Per-format overrides: `--no-learned-quality-jpeg`,
`--no-learned-quality-webp`, `--no-learned-quality-avif`.

### Cache format changes

ModPageSpeed 2.0 uses Cyclone, a purpose-built variant-aware disk cache. It is
incompatible with the 1.x file-based cache. There is no migration path -- the cache
starts cold and warms as traffic flows through. (This describes the classic 1.x
directory cache as the 2.0 line found it. Later 1.15 releases already store
the cache in a Cyclone volume -- `cyclone.dat` under the file-cache path. The
2.1.0 daemon opens its own new volume -- format major 8, with the format
carried in the filename -- and never touches the old file, which is what
makes the side-stepping 1.x → 2.1.0 cache upgrade at the top of this document
work.)

Key differences:

- **Single file vs. directory tree.** Cyclone stores everything in one memory-mapped
  volume file instead of a directory hierarchy.
- **Multiple alternates per URL.** Each URL can have many cached variants (different
  formats, viewports, encodings). In 1.x, each rewritten resource was a separate cache
  entry.
- **Cross-process sharing.** Both nginx and worker mmap the same cache file. Writes from
  either process are immediately visible to the other (with `enable_mmap_directory = true`).
- **Metadata per alternate.** Each variant carries its own metadata: capability mask,
  content type, origin cache-control fields, SSIMULACRA2 score, content class, ETag,
  and Last-Modified.

#### Cached HTML written before an upgrade

Optimized HTML is cached as-is and is re-served without being reprocessed, so an
upgrade does not retroactively change pages already in the cache. Cache entries
carry no build identity, and nothing re-enters the optimizer on a cache hit — a
page keeps whatever the worker decided when it was written, until it is evicted,
purged, or its origin content changes.

This matters when an upgrade tightens what a page is allowed to do. In
particular, HTML written by a worker that predates the confirmed-above-the-fold
condition on stylesheet deferral (see the CHANGELOG entry) continues to serve
the deferral it was written with. The new condition applies to pages optimized
after the upgrade, not to pages already stored.

If you want the new behaviour to apply immediately across a site rather than as
the cache turns over, purge the cached HTML (or reset the cache volume) after
upgrading. Otherwise no action is needed; entries converge as they expire.

### Deployment topology changes

#### mod_pagespeed 1.x

```
Client --> Apache/Nginx (with mod_pagespeed built-in)
               |
               v
           Origin app
```

Single process. The web server handled both proxying and optimization.

#### ModPageSpeed 2.0

```
Client --> Nginx (interceptor module)
               |
               +-- cache HIT --> zero-copy mmap response
               |
               +-- cache MISS --> proxy to origin
                       |
                       +-- notify worker (async)
                               |
                               v
                        Factory worker --> writes variant to cache
```

Three components, typically two containers in Docker:

1. **nginx** container: runs nginx with the interceptor module
2. **worker** container: runs `factory_worker` with optional Chromium for browser analysis
3. **Shared volume**: both containers mount the same volume for cache file and Unix socket

Docker Compose example:

```yaml
services:
  worker:
    image: ghcr.io/we-amp/pagespeed-worker:2.0.0-beta.1
    command: >
      /usr/bin/factory_worker
      --socket /shared/pagespeed.sock
      --cache-path /shared/cache.vol
      --cache-size 104857600
    volumes:
      - shared:/shared

  nginx:
    image: ghcr.io/we-amp/pagespeed-nginx:2.0.0-beta.1
    volumes:
      - shared:/shared
      - ./nginx.conf:/etc/nginx/nginx.conf:ro
    ports:
      - "80:80"

volumes:
  shared:
```

For Kubernetes deployments, install the official Helm chart from
`https://modpagespeed.com/charts` (`helm repo add weamp
https://modpagespeed.com/charts`). See the
[Helm deployment guide](https://modpagespeed.com/docs/helm-deployment/).

### Step-by-step migration

#### 1. Save your current configuration

```bash
# Apache
cp /etc/apache2/mods-enabled/pagespeed.conf ~/pagespeed-1x-backup.conf

# Nginx (ngx_pagespeed)
cp /etc/nginx/nginx.conf ~/nginx-1x-backup.conf
```

#### 2. Deploy ModPageSpeed 2.0

Start with Docker Compose for testing. Once validated, move to your production
deployment method (Docker, Kubernetes with Helm, or bare metal with systemd).

#### 3. Configure nginx

```nginx
load_module /usr/lib/nginx/modules/ngx_pagespeed_module.so;

server {
    listen 80;
    server_name example.com;

    pagespeed on;
    pagespeed_cache_path /shared/cache.vol;
    # Worker socket path and HTML toggle are read
    # automatically from pagespeed-shared.conf (written by the worker)

    # Migrate your Disallow patterns from 1.x
    pagespeed_disallow /api/;
    pagespeed_disallow /admin/;

    location / {
        proxy_pass http://your-backend:8080;
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
        proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
    }
}
```

#### 4. Validate

```bash
# First request: should return X-PageSpeed: MISS
curl -I http://localhost/

# Wait for worker to process, then:
curl -I http://localhost/
# Should return X-PageSpeed: HIT

# Verify image format negotiation
curl -H "Accept: image/avif,image/webp,*/*" -o /dev/null -w "%{content_type}" \
  http://localhost/image.jpg
# Expected: image/avif

# Check worker stats
curl http://localhost:9880/v1/stats
```

#### 5. Gradual rollout

Route a fraction of traffic through 2.0 first. Compare Core Web Vitals in your RUM
data against the 1.x baseline. The web console at `/console/` provides real-time
visibility into cache hit rates and optimization progress.

## Frequently asked questions

**Can I run 1.x and mod_pagespeed 2 side by side?**
Yes. They share no state -- mod_pagespeed 2 even keeps its cache in a separate,
format-fingerprinted volume file. Run them on different servers or, on nginx,
different server blocks.

**Will my 1.x cache carry over?**
No -- and it is not destroyed either. 1.15 stores its cache in a Cyclone
volume (`cyclone.dat` under the file-cache path); the 2.1.0 daemon opens its
own new volume -- format major 8, with the format carried in the filename --
under its own cache directory and never touches the old file, which stays
warm for a rollback unless you delete it. The new cache starts cold and
rewarms as traffic flows through.

**Do I need to change my application code?**
No. All optimization is transparent at the reverse-proxy level.

**What about Apache?**
First-class since 2.1.0: the `mod-pagespeed` package is the 1.x module lineage,
served by the same pagespeed-optimizer daemon that backs the nginx module.
(The 2.0 line was nginx-only; that restriction is gone.)

**What if I need a filter that was removed?**
The removed filters (combining, spriting, JS-based lazy loading) were dropped
by the 2.0 nginx line because they addressed HTTP/1.1 limitations. On Apache,
2.1.0 is the 1.x module lineage, so its configuration surface carries over. On
the nginx line, if you still need them, keep running 1.x alongside during the
transition. For most deployments on HTTP/2, the mod_pagespeed optimizations produce
better results.
