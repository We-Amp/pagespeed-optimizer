# Changelog

All notable changes to mod_pagespeed are documented in this file.

## Unreleased

## 2.14.0 - 2026-12-25

Security: with `--api-read-open` or `PAGESPEED_API_READ_OPEN=true`, a console opened for reading without a token no longer shows the query values of URLs. The cached-URL list, the cooldown table and the live event stream show `***` in their place, and the variants and content of a URL with a query need the token. The URL Inspector of the console has a button to enter it. With the token everything is shown as before. Affected: versions through 2.13.0, when one of these is set. Update recommended.

Security: certain GIF images could stop the optimizer process (denial of service). This concerns the optimizer worker, also in the Docker images, the Helm chart and the ASP.NET Core package `WeAmp.PageSpeed.AspNetCore`. Affected: 2.13.0 and earlier. Update recommended.

Security: a stored HTML page is now used for another visitor only within the lifetime the site stated for it, or after the origin confirmed it. In the nginx module, a visitor could receive a page that was generated for another visitor. In the ASP.NET Core middleware, stored pages, stylesheets, scripts and images were used after their lifetime and in spite of `no-cache`. Pages that are made for a single response are no longer stored at all. Affected: 2.13.0 and earlier. Update recommended.

Security: certain images could make the optimizer worker use much more memory than its limit (denial of service). Such an image is now served as it is. Affected: 2.1.0 to 2.13.0. Update recommended.

Security: a crafted PNG image could make the optimizer worker use too much memory (denial of service). Affected: 2.13.0 and earlier. Update recommended.

Security: on Linux and macOS, the optimizer no longer waits at start, and no longer reads another file, when something that is not a regular file is in the place of its statistics file. Only local accounts in the web server's group could cause this. Affected: 2.13.0 and earlier. Update recommended.

Added: **C API (1.20):** `ps_cache_attach` opens the cache volume another process owns, by its size, with a limit on how long it may wait for a process that is opening it. It never creates, enlarges, resets or removes a volume. It returns `PS_ERR_NOT_FOUND` when there is no volume of that size yet and `PS_ERR_BUSY` when the limit passes; a later call can succeed in both cases.

Added: `pagespeed-optimizer --reset-serve-counters` sets the serve counters back to zero and exits; the optimizer and the web server can keep running. The optimizer keeps a row for each of the first 64 host names it sees after a reset, so use it when hosts you no longer serve fill those rows.

Added: **Purge and reload controls.** The worker option `--block-purges` makes the management API refuse every purge (`api`) or only purges of the whole cache (`whole`), even with a valid token; the ASP.NET Core package sets it with `Worker.BlockPurges`. The management socket has a new command, `PURGE-ALL`, that empties the cache after `AUTH`. The nginx directive `pagespeed_ignore_client_directives` lists which of a client's reload requests are ignored, and the ASP.NET Core option `IgnoreClientDirectives` does the same there.

Added: **optimizer:** settings that take a size in bytes accept a number with a unit: `--cache-size 2G`, `CACHE_SIZE=512M`, or `"max_html_size": "6M"` in the settings file. K, M and G count in steps of 1024, and `KB`, `KiB` and `Ki` mean the same as `K`. Before, `--cache-size 2G` was read as 2 bytes and the optimizer ran without a cache. An error about a number now names the setting, and a number followed by other text, or a cache size no cache fits in, gives a warning that says which value is used.

Added: a proxy that serves a public, read-only console from the optimizer's API can mark its requests with the header `X-PageSpeed-Public-Reader: 1`. They are answered as `--api-read-open` answers a reader without the token, also over the unix socket.

Added: the nginx module can optimize HTML pages for which the site sends no lifetime, `ETag` or `Last-Modified`, with `pagespeed_html_compare on;` (off by default). Every request still goes to the site; the visitor gets the optimized copy when the site's answer is exactly the page the copy was made from, and the site's own answer otherwise. The first visits to a page, and pages that differ on every request, are not optimized. Measure your own pages before you leave it on: in our page load test with a WordPress shop the compressed HTML was 15 to 20% smaller, but the pages did not appear sooner, and on a slow connection the largest element of two pages appeared 20 to 30 ms later. The visitor gets the first byte only after the last one arrived from the site, so with a site at a distance the first byte can come up to 50 ms later, and it is better left off. The metrics `pagespeed_html_compare_*` show how often it applies.

Added: `PAGESPEED_HTML_MAX_AGE` for the nginx and combined Docker images and `nginx.htmlMaxAge` for the Helm chart set `pagespeed_html_max_age`, the lifetime in seconds for HTML pages that the site sends without one. Both are empty by default.

Changed: **`GET /v1/cache/alternates` without `site`** now also finds a URL stored for a site: when nothing is stored for it without a site, it is looked up in the site that holds the listed URLs of its host name, and the answer names that site. Other sites are never searched, and a host name with no such site still answers not found.

Changed: **cache:** the optimizer's cache uses a new on-disk format, and its default directory is now `/var/cache/pagespeed-optimizer/v4` (was `v3`). Old cache files no longer stay on disk: the optimizer removes the cache volumes that no process has open, both older ones in its own directory (another format, or an earlier `--cache-size`) and those in `v2` and `v3`, and the deb and rpm packages remove the old directories. Before, a volume as large as the whole cache stayed until you deleted it by hand. This works on a local file system; on Windows the optimizer cleans only its own directory. A directory that your web-server configuration still names stays, and so do one whose access rules (`rsl_cap_enforcement`) are on, without its volumes, and every file the optimizer did not write. An nginx module that is still configured for an old directory logs one error that names the new path, and `$pagespeed_cache_generation` then reads `retired`. Settings saved through the admin console or the API are copied to the new directory, and the original is kept.

Changed: **the optimizer's savings counters survive a restart.** The bytes and responses served, the savings per host, the serve classes and the Web Bot Auth, RSL-CAP, zero-copy and stale-serve counters used to start again from zero every time the optimizer started; now they keep counting. `GET /v1/stats` says since when in the new `counters_since_ms`, `/v1/metrics` in `pagespeed_serve_counters_since_timestamp_seconds`, and the web console shows that date with the savings. The Prometheus series keep their names and types and simply reset less often. Counters of the optimizer's own work (notifications, variants, errors) still start again with each start.

Changed: **Helm chart:** more room for large images. The default memory limit of the worker is now `2Gi` instead of `1Gi`; the request stays `256Mi`. If you set `worker.resources` yourself, allow 700Mi per worker thread plus 300Mi as a starting point. The worker starts one thread per CPU of its limit, and at least two; without a CPU limit it starts one per CPU of the node, up to 128, so set `--num-threads` there.

Changed: **nginx reload directives.** `pagespeed_force_refresh_html` and `pagespeed_force_refresh` are now older names for one word each of `pagespeed_ignore_client_directives`. They keep working and the defaults are the same; where both names are set at one level, the new one wins and nginx logs a warning.

Changed: **nginx module:** the log line about a cache that cannot be opened names the reason (another process is opening it, a damaged file, another cache format, permissions, or other settings) and what to do about it. A different reason is logged at once instead of up to a minute later. While nginx waits for a cache of the published size, the line says so when a cache of another size is there.

Changed: **the optimizer no longer adds `width` and `height` to images, or `defer` to scripts, unless you switch it on.** Both could break pages: added dimensions stretch an image that the stylesheet sizes in only one direction, and a deferred script can run too late for code that needs it. This concerns pages that the optimizer itself rewrites: with the Docker images and the Helm chart, and in the ASP.NET Core package (image dimensions only). Script deferral only ran with browser analysis on. Nothing changes for the Apache, nginx and IIS modules, where `insert_image_dimensions` and `defer_javascript` were already off by default. Switch them on with `--enable-image-dimensions` and `--enable-script-deferral`, with `PAGESPEED_ENABLE_IMAGE_DIMENSIONS=true` and `PAGESPEED_ENABLE_SCRIPT_DEFERRAL=true` in the containers, with `enable_image_dimensions` and `enable_script_deferral` in `pagespeed.json` or `PATCH /v1/config`, or in the web console. In the ASP.NET Core package `EnableImageDimensions` now defaults to `false`, and so does `enable_image_dimensions` in the C API. The former names `disable_image_dimensions` and `disable_script_deferral` are still accepted.

Changed: The console and the README of the ASP.NET Core package no longer refer to support plans. They link to the support page, which covers questions, bugs and paid support.

Changed: on Linux, the optimizer worker now clears the memory it requests before using it.

Changed: AVIF originals are served as they are, also when the server sends them with another image type or without one. Images in other formats are converted to AVIF as before.

Changed: the console and the worker's `/v1/cache/content` answer 403 for the content of an HTML page that the site did not release for sharing (no lifetime above zero, stated by the site or given by `pagespeed_html_max_age` or `HtmlMaxAgeSeconds`); the entry itself is still listed. The `/llms.txt` index uses the stored Markdown copy only of released pages and asks the site for the others. With the nginx module, a stylesheet, script or image that the site sends with a lifetime of zero is no longer sent from the cache when the site answers with an error.

Changed: with browser analysis enabled (it is off by default), only pages with a lifetime above zero, stated by the site or given by `pagespeed_html_max_age` or `HtmlMaxAgeSeconds`, are analysed, and a page whose stylesheets are not known yet gets no critical CSS block until they are.

Changed: with `--enable-speculation-rules` (off by default), the addresses that the worker offers for prefetching in a page are now only those of pages the site released for sharing, and never one with a query string.

Changed: libavif is updated to 1.4.2. AVIF files keep the size and quality they had.

Deprecated: `--allow-private-urls` and `PAGESPEED_ALLOW_PRIVATE_URLS`. Only the removed captures used them. The optimizer still accepts them, ignores them and prints one warning at the start.

Fixed: **Cached URL list:** `GET /v1/cache/urls` (and the URL list in the console) could keep showing URLs whose stored entries had been removed, with their old variant count; looking one up then answered not found. Such URLs now leave the list: at once when the front end reports a dropped entry, and otherwise after two "not found" answers in a row from lookups or from a slow background check that also corrects the variant counts. `/v1/stats` counts the URLs that check removed in `url_index.stale_rows_removed`.

Fixed: **nginx module:** when the cache file existed but could not be opened (for example a truncated file, or one the web-server user may not open), every request that needed the cache waited at least 100 ms, held up the other requests of that nginx worker process, and wrote several log lines. The module now tries again at most once a second, serves requests without the cache in between, and logs the failure with its reason when it starts and once a minute while it lasts. It leaves the cache file to the optimizer, which repairs a damaged one when it next starts.

Fixed: **nginx module:** after a change of the optimizer's `--cache-size`, a starting or reloaded nginx could keep using the old cache volume when that file was still there, so it did not share a cache with the optimizer. The module now uses the volume of exactly the size the optimizer publishes, and waits for it when it does not exist yet. As before, a running nginx needs a reload after a change of the cache size.

Fixed: **optimizer worker and nginx module:** opening a cache volume that another process is opening no longer waits without a useful limit. The nginx module waits at most 100 ms and serves the request without the cache; on Linux and macOS the worker waits at most 10 seconds, tries once more, and then starts without the cache and logs that a restart tries again. The cache library also checks a cache file more strictly before it uses it, and an open by the nginx module never creates, enlarges or resets one.

Fixed: **Deferred stylesheets under a Content-Security-Policy:** on a page whose policy allowed inline styles but blocked the optimizer's own stylesheet loader (`script-src` without `'self'` or the site's own host, or with `'strict-dynamic'`), a deferred stylesheet was downloaded and never applied in browsers with JavaScript on. Such a page now keeps its stylesheets as they are, and no above-the-fold CSS is inlined there.

Fixed: **Files that are stored compressed:** a stylesheet, script or SVG whose stored copy is compressed with brotli or zstd is now left as it is. Before, only gzip was recognized, and the worker could change the compressed bytes or compress them again, which made the file unreadable.

Fixed: the feature switches on the settings page of the optimizer's web console had no effect: flipping one did not count as a change, so it could not be applied. They work again.

Fixed: characters outside ASCII could show wrong when a stylesheet and the page that uses it are in different character encodings. Such a stylesheet now stays a normal link, and an imported one stays an `@import`, also when the stylesheet that imports it names no encoding of its own. The encoding is taken as a browser does: from the byte order mark, the `Content-Type` header, `@charset`, and, when a stylesheet names none, from the page.

Fixed: **ASP.NET Core:** while the settings file that the optimizer publishes is missing, cannot be read or is incomplete, the middleware keeps the last agent optimization setting it read, also over a full purge. Before, it took the setting as off, so HTML responses lost `Accept` in their `Vary` header for that time. A file that exists but was never usable makes the setting unknown: the header is sent, and no Markdown copy is served. A file that was never there still means off. The log says once why the file cannot be used, and once when it can be used again. The file is now read at most once a second.

Fixed: **Files with an `integrity` hash:** a file that a page names with an `integrity` hash now keeps its original bytes in two more cases: when the hash is in the `integrity` part of an import map, and after a restart of the optimizer, before the page is requested again. The optimizer keeps the list in `pagespeed-integrity-pins.conf` beside its cache. At the limit for a site, or with an import map that is too long to be read, it leaves all stylesheets and scripts of that site alone, names the site in its log and reports it in `integrity_pins` of `GET /v1/stats`.

Fixed: **nginx module:** when nginx cannot read the optimizer's published settings after a change, or finds an incomplete file, it keeps the settings it has, says why in the error log, once for each reason, and reads the file again every second. Before, it used the default settings until the next change or a reload. To make nginx forget the settings of an optimizer you removed, restart it; a reload keeps them. **optimizer:** a settings change through the API repairs a published settings file that is damaged or missing. Before, that change could write default values for settings it did not touch.

Fixed: **nginx:** the response to a request with `Cache-Control: no-store` is no longer stored, and all `Cache-Control` lines of a request are read, not only the first.

Fixed: **optimizer:** the default number of worker threads follows a CPU limit set on the systemd service (`CPUQuota=`) or on a slice or control group above it. Before, only the limit of a container was seen, so a limited service started a thread for every CPU of the host. The default is still at least two threads, and `--num-threads` still overrides it. **nginx module:** a change of the optimizer's published settings or signed-agent keys is no longer missed when it comes within the same second as the previous one. Before, nginx kept the earlier version until the next change or a reload. **Helm chart:** a `worker.cacheSize` written as a number without quotes in a values file reaches the optimizer in full. Before, a size such as `4294967296` arrived as `4.294967296e+09`, and the optimizer ran without a cache.

Fixed: image dimensions and script deferral are more careful when you switch them on. Images that already have a `width` or a `height`, that have a `style` attribute, that use `srcset`, `sizes` or `<picture>`, and the placeholders of lazy-loading scripts get no added dimensions. A script is deferred only when no later script in the page's HTML runs before it. A page with an `async` script, an inline event handler or a `javascript:` link gets no `defer`, and neither does a script whose file appears to use `document.write`. `--no-script-deferral` was documented, but the optimizer refused to start with it; it now works.

Fixed: **SVG color precision:** a fixed `--svg-color-precision` (or `svg_color_precision` in the configuration) was ignored for most images; the automatic choice replaced it. The value you set now applies to every image, so SVGs made with a fixed value can look different and change in size: low values merge similar colors, and `1` acts as `2`. The default, `0` (automatic), is unchanged.

Fixed: **animated GIFs that play for ever keep playing as WebP.** A GIF that plays for ever was served to browsers that support WebP as an animation that plays once and then stops. The WebP copy now plays as often as the GIF. The cache starts empty after this upgrade, so the optimizer does not serve earlier copies again; a browser or CDN can keep one until it expires.

Fixed: **Copy CLI Flags** on the settings page of the optimizer's web console wrote flags such as `--jpeg_quality=80`, and a worker started with them stopped with "Unknown option". It now writes the flags the worker accepts, such as `--jpeg-quality 80`, quoted for a shell, and lists every setting that differs from the worker's defaults. Before, it left out some of them, for example a desktop width of 1280. Settings that have no flag, such as `cache_mode`, are named next to the button.

Fixed: **PNG transparency:** some PNG images with transparency were damaged when they were made smaller: the file was broken, or black and grey pixels became transparent, or partly transparent grey pixels became fully transparent. They are now served correctly.

Fixed: in the ASP.NET Core middleware, a stylesheet, script or image that changed on the server is now picked up when its lifetime ends; before, visitors kept getting the old file until the cache was cleared.

Fixed: **JavaScript with an `async function` value:** when a script set a variable or a class field to an `async function` and ended that line without a semicolon, the minifier removed the line break. The next statement then followed on the same line, and the browser refused the whole script. The line break now stays.

Removed: the screenshot and waterfall captures. They answered 504 for every page, because the optimizer's browser has no network access. `POST /v1/capture/waterfall` and `POST /v1/capture/screenshot` now answer `410 Gone` with a short JSON reason. The console's Waterfall and Visual diff pages, the dashboard's "Compare Before/After" button and the matching VS Code commands are gone too, and the ASP.NET Core middleware no longer forwards `/v1/capture` to the optimizer. Browser analysis itself (critical CSS, page measurements, font and script coverage, rendered Markdown) is unchanged.

Upgrade: **cache directory:** the cache starts empty after this upgrade. **nginx with the optimizer:** our installation guide has you write `pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v3/cache;`, and the packages do not change it. After the upgrade, change it to `pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache;` and restart nginx; until then the module serves without the optimizer's cache. The same applies to any other web-server configuration that names the `v3` path. Nothing to change on Apache with the packaged `pagespeed_daemon.conf`, on IIS, or on nginx without that line. The old cache files are deleted, so a rollback starts with an empty cache too. Files that the running web server still has open stay at first: to free that space, restart the web server and then `pagespeed-optimizer`. The disk needs room for the old and the new volume at the first start. Stop the old optimizer before you start a new one on the same parent directory. Upgrade the optimizer and the nginx module to the same release. See "Upgrading from 2.13" in `UPGRADING.md`.

Upgrade: the optimizer's savings counters start from zero once with this release and are kept across restarts from then on. An earlier optimizer still resets its counters at every start. A web server module older than 2.14.0 still labels these savings "since the optimizer started" in its admin console, which is no longer right with this optimizer; upgrade both together. If you compute differences from `/v1/stats` and take a short `uptime_seconds` as a counter reset, use a change of `counters_since_ms` instead.

Upgrade: a cache size that was written with a unit, such as `CACHE_SIZE=2G`, was read as 2 bytes before, so the optimizer ran without a cache; it now creates a cache of that size. A cache size that is too small to hold a cache, such as `2T` (read as 2 bytes), is replaced by the default size: 512 MiB in the packages and the container images, 1 GiB when you start the optimizer yourself. If you have one of these, check that the disk, or the size limit of the container volume, has room for the cache. The Helm chart now refuses a `worker.cacheSize` that is not smaller than `cache.sizeLimit`; raise the limit to at least 1.5 times the cache size.

Upgrade: **screenshot and waterfall captures are removed.** Remove calls to `/v1/capture/waterfall` and `/v1/capture/screenshot` from your scripts: the optimizer's own API answers them with `410 Gone`, and behind the ASP.NET Core middleware they now reach your application, normally a `404`. Also remove `--allow-private-urls` or `PAGESPEED_ALLOW_PRIVATE_URLS` from your configuration. Nothing fails if you leave the option in: the optimizer ignores it and prints one warning.

Upgrade: **image dimensions and script deferral are off by default** in the Docker images and the Helm chart, and image dimensions also in the ASP.NET Core package. Nothing changes for the Apache, nginx and IIS modules. If your pages counted on the added `width` and `height`, layout shift can go up. To switch the feature on again, first check your stylesheet: a rule that sets only a width needs `height: auto`, and a rule that sets only a height needs `width: auto`. **ASP.NET Core:** the `BasicWebApp` sample up to 2.13.0 had `"EnableImageDimensions": true`. If your `appsettings.json` started as a copy of it, the feature stays on; remove the line unless you want it. A `disable_image_dimensions` or `disable_script_deferral` set to `false` switches the feature on only in a `pagespeed.json` you wrote yourself. In a file saved by the web console or the API it is ignored, because earlier releases saved it without anyone having chosen it. See "Upgrading from 2.13" in `UPGRADING.md`.

Upgrade: HTML pages without a stated lifetime (`Cache-Control: max-age` above zero, or `Expires`) are no longer used from the cache without asking your site. With the nginx module, the Docker images and the Helm chart, such a page is passed on without HTML optimization when it also has no `ETag` or `Last-Modified`; a standard WordPress site is such a site. Images, stylesheets and scripts stay optimized. With an `ETag` or `Last-Modified` the page is still stored and optimized, and your site is asked before every use. The ASP.NET Core middleware still optimizes such pages, but the application makes them again for every request. To check, request one page a few times: `X-PageSpeed: MISS` every time means that it is not stored. The new metric `pagespeed_html_without_lifetime_total` counts these pages in the nginx module. To get it back, let the site send a lifetime, or set one yourself: `PAGESPEED_HTML_MAX_AGE` (Docker), `nginx.htmlMaxAge` (Helm), `pagespeed_html_max_age` (nginx) or `HtmlMaxAgeSeconds` (ASP.NET Core). On nginx, Docker and Helm, the setting counts only for pages that the site sends without a `Cache-Control` header, and browsers and a CDN may keep those pages for this time too. Do not set it when pages differ per visitor and the site does not say so with its own `Cache-Control`.

## 2.13.0 - 2026-12-16

Security: **Image optimization now enforces its decode size budget on every format and code path; update recommended.** This bounds the memory and CPU a malformed or oversized image can make the optimizer use. See Changed and Upgrading for the behaviour changes.

Security: **A crafted JPEG image could make image optimization use excessive CPU; such images are now served unchanged. Update recommended.**

Security: **Image optimization now also bounds the memory a GIF's declared screen size can require; update recommended.**

Security: **Outbound fetches refuse more non-public destinations; update recommended.** This covers a cloud metadata address outside the link-local range, the documentation and other special-purpose ranges, IPv6 addresses outside the global unicast space, and malformed or non-ASCII host names.

Security: **The bundled JPEG codec is updated to a newer upstream revision and picks up upstream memory-safety fixes, including one in chroma upsampling; update recommended.**

Security: **Bundled libraries updated: zlib 1.4 and libpng 1.6.59.** zlib 1.4 includes the upstream fixes for CVE-2026-85091, CVE-2026-4738 and several other memory-safety issues; libpng 1.6.59 includes the upstream fix for CVE-2026-46675 and an additional memory-safety fix. These vulnerabilities are not known to affect the optimizer as shipped, so this is a hardening update that keeps the bundled versions current.

Upgrade: **Flush the cache after upgrading.** Purge the HTML cache and the optimizer's cache once the new version is running. Cached entries from earlier releases are not guaranteed to match the new behaviour (for example, a Markdown copy cut off at the token limit stays in use until its page changes or the cache is purged).

Upgrade: **Upgrade the nginx module and the worker together.** A worker from 2.6 through 2.12 paired with a newer nginx module logs a warning each time nginx drops a cached entry, and may leave a re-fetched page not optimized until the worker is restarted or upgraded; responses stay correct.

Upgrade: **HTML cache grace window.** With an optimizer library that publishes C API 1.18, `DaemonHtmlCache serve-cached-html` with `DaemonHtmlCacheServeScope agents` answers agents a stored page past a shorter origin lifetime, up to `DaemonHtmlCacheMaxAge`. A stored page past its lifetime is also removed when its origin now answers with something the cache would not store, or with a redirect or a 4xx other than 429. Removal on these answers applies only while `DaemonHtmlCacheGrace` is not 0. On IIS the same applies to Markdown copies under `serve-variants` too. Other modes are unchanged. Set `DaemonHtmlCacheGrace 0` to keep the earlier behaviour. With an older library nothing changes.

Upgrade: **Optimizer service unit (Linux packages):** the packaged systemd unit now sets `MemoryMax=75%` as a memory backstop for the daemon; raise it with a drop-in if needed (see the comment in the unit). It also sets `OOMPolicy=continue`: when the browser used for browser analysis is killed for running out of memory, only the browser restarts and the service keeps running. The unit status no longer shows such a kill; watch the new `pagespeed_browser_chrome_sigkills_total` metric (`chrome_sigkills` in the browser status) instead.

Upgrade: **Optimizer images over the decode budget** get no converted formats; a PNG or animated GIF beyond it is served unchanged (see Changed).

Upgrade: **Image quality-check scores may differ very slightly** from earlier releases, because large images are now compared in tiles.

Upgrade: **Quick-start (combined) Docker image:** 16 `PAGESPEED_*` variables that were ignored before now take effect (among them `PAGESPEED_AGENT_OPTIMIZE`, `PAGESPEED_WEB_BOT_AUTH`, `PAGESPEED_RSL_CAP_*`, `PAGESPEED_SVG_MODE`). Check their values first, because the optimizer does not start with an invalid value.

Upgrade: **Docker images and Helm `worker.extraArgs`:** container arguments now reach the worker and come after the environment variables, so for single-value options the argument wins; repeatable options add up, and a switch turned on by an environment variable cannot be turned off by an argument.

Upgrade: **Helm chart:** `cache.sizeLimit` now defaults to `1536Mi`. If you set `cache.sizeLimit` yourself, nothing changes; if you raise `worker.cacheSize`, keep `cache.sizeLimit` at 1.5 times it or more.

Upgrade: **rpm-based systems:** `dnf remove pagespeed-optimizer` now keeps `/etc/pagespeed-optimizer/daemon.env` and `/var/cache/pagespeed-optimizer`. To delete them run `sudo rm -rf /etc/pagespeed-optimizer /var/cache/pagespeed-optimizer` after removing the package.

Upgrade: **Critical CSS:** pages are re-validated once after upgrading, because the fingerprint of their combined CSS changes.

Upgrade: **Screenshot and waterfall captures** answer 504 for every page in this release, because the optimizer's browser is isolated from the network (see the Fixed entry and the API reference).

Upgrade: **Documentation:** the upgrade guide and UPGRADING.md now list the operator actions for each release from 2.9 to 2.12, including `pagespeed_vouch_hosts` for regular-expression server names, the HTML cache starting by itself, and qualifying `WebBotAuthVerifiedBots` and `RslCapIssuer` entries.

Added: A new experimental worker option, `enable_font_preload` (off by default), preloads up to two web fonts that visible text above the fold is set in, as measured by the browser analysis for each viewport.

Added: C API 1.18 lets a front end serve a stored HTML page, or its Markdown copy, for a short grace window after its lifetime ends while a later request refreshes it (see `DaemonHtmlCacheGrace` above). The window is the smallest of the operator's setting, the origin's `stale-while-revalidate` and one day, never runs past the operator's maximum age, and is off for a request with `max-age`, `min-fresh` or a blocking cookie and for a page marked `must-revalidate`, `proxy-revalidate`, or `s-maxage` without `stale-while-revalidate`. A served stale page is reported with the reason `stale_grace` and its staleness in seconds. Grace is off unless the front end asks for it. A front end or library built before 1.18 serves fresh pages only, as before. The 1.18 structures also carry stale-if-error fields, which are reserved and have no effect in this release.

Added: C API 1.19 lets an HTML cache decision line name the per-path rule that matched, with the `rule` key, and adds the reasons `rule_off` and `rule_noncanonical`. The key carries only the rule's position and a short identifier, never the rule's path pattern or settings; any other value is refused.

Added: New statistics: image optimization job duration and estimated decode memory in flight. `GET /v1/stats` has an `image_jobs` block and `/v1/metrics` has the `pagespeed_image_job_duration_seconds` and `pagespeed_image_job_decode_estimate_bytes` histograms and the `pagespeed_image_decode_*` series. Nothing about how images are processed changes.

Added: Each release package, the SBOM and the VEX file now ship with their own Sigstore bundle (`<file>.sigstore.json`), so one downloaded file can be verified offline with `cosign verify-blob`, without `SHA256SUMS`. RELEASING.md lists the command.

Changed: **Image decode budget (see Security).** An image beyond the budget gets no converted formats; a PNG or animated GIF beyond it is served unchanged, while large JPEG photographs still get an optimized original. This now also applies to large PNG images that were recompressed before, and to animated GIFs whose frame count times canvas size exceeds a new animation budget, which were converted to WebP before. The packaged systemd unit also sets `MemoryMax=75%` as a memory backstop for the daemon (see Upgrading).

Changed: **The optimizer service keeps running when its browser is killed for running out of memory;** only the browser restarts. The packaged systemd unit sets `OOMPolicy=continue`, and each such kill of the browser is counted in the new `pagespeed_browser_chrome_sigkills_total` metric (`chrome_sigkills` in the browser status), because the unit status no longer shows it.

Changed: **Quality checks on large images use much less memory;** their scores can differ very slightly from a whole-image comparison.

Changed: **Cached response headers are checked again when they are read back, by the nginx module and the worker alike.** A damaged stored header block is not used: nginx treats the request as a cache miss and stores the response again, and logs at most one such warning a minute per worker process, naming the URL; the worker optimizes the page without inline additions (inline critical CSS, deferred stylesheets, speculation rules, font preloads) until the headers are stored again. Entries written by the store read exactly as before.

Changed: On AlmaLinux, RHEL, Rocky and other rpm-based systems, `dnf remove pagespeed-optimizer` now keeps `/etc/pagespeed-optimizer/daemon.env` (the generated API and PURGE tokens) and the worker cache at `/var/cache/pagespeed-optimizer`, the way `apt-get remove` keeps them on Debian and Ubuntu. A later reinstall uses the same tokens. Earlier releases deleted both on removal; see Upgrading for how to delete them.

Changed: The bundled giflib is updated to 6.1.3. Scanners no longer report CVE-2026-23868, CVE-2026-26740 or CVE-2024-45993 against it; PageSpeed was not affected by them.

Changed: The published SBOM now also lists the nginx modules the container images build from source (ngx_brotli with its bundled brotli, and ngx_http_geoip2_module) and the Rust standard library linked into the daemon, so a vulnerability scan of the SBOM covers them. THIRD-PARTY-NOTICES adds the geoip2 module.

Fixed: **Cache-Control:** a header whose quoted parameter value contains a comma, such as `ext="a, max-age=0"`, is read as one directive. Text inside the quotes is no longer taken for directives such as `max-age`, so cached responses keep the lifetime the origin set.

Fixed: **Cache-Control `no-cache="Set-Cookie"`** (a common ASP.NET and IIS default): responses are now served from the cache while they are fresh, instead of being revalidated with the origin on every request; a cached copy never carries the cookie, and a response that sets a cookie is still never stored. A `no-cache` that names any other header, or that cannot be read unambiguously, is treated as plain `no-cache`: those responses are revalidated on every request as before, and the Cache-Control this cache sends downstream now carries plain `no-cache` for them. Integrations that call the C API see the same change through `ps_parse_cache_control`, `ps_evaluate_freshness` and the stored HTML facts, and the new flag `PS_CC_ORIGIN_NO_CACHE_VERIFIED`.

Fixed: **Stale-if-error on nginx:** when the nginx module served a stale cached copy because the origin answered with an error, the response still carried the error page's `ETag`, `Last-Modified` and `Expires`. It now carries the same `ETag` a cache hit of that copy carries, and no `Last-Modified` or `Expires` from the error page. A client that revalidates with a matching `If-None-Match` while the origin is erroring now gets a `304 Not Modified` instead of the full body.

Fixed: **Clients that do not accept compressed responses** get the optimized CSS and JavaScript again after a cached copy expires and is refetched; previously they could keep receiving the copy that was not optimized.

Fixed: **Critical CSS:** background images and web fonts that a stylesheet in another directory than the page references with relative URLs now load correctly from the inlined critical CSS, instead of being requested at the wrong address until the full stylesheet arrives. A stylesheet whose URLs cannot be rewritten for certain (`image-set()`, a `url()` spelled with a CSS escape, or a URL such as `https:img.png`) stays render-blocking and is not inlined. Pages are re-validated once after upgrading.

Fixed: **CSS minification** no longer rewrites the value of a custom property that directly follows a preserved comment (`/*! ... */`, or a comment containing `@license` or `@preserve`). In `a{/*! note */--x:0.5}`, the value became `.5`; it is now kept as written.

Fixed: **Large HTML pages:** a page with one oversized item (over 10 MB, for example a very large inline script, style block, comment or data: URI) is now optimized up to that item, and the item and the rest of the page are passed through as is; before, such a page was not optimized at all, and in earlier releases it could be stored and served cut off after the first 10 MB. This only affects sites that raised `max_html_size` above 10 MB, and integrations calling the HTML C API with pages that large. On such a page no font preload hints are added, and a resource that the rest of the page, left as is, references with an `integrity` attribute is left unchanged, so its integrity check still passes. Such a page also no longer gets a Markdown copy that stops at the oversized item: no copy is stored, and agents are served the page itself. A cut-off copy stored before upgrading stays in use until the page changes; purge the cache after upgrading to replace it sooner.

Fixed: **Save-Data:** with learned quality on, a Save-Data image could come out larger than the same image without Save-Data, so it was not stored and Save-Data clients were served the normal image. The Save-Data quality prediction is now held below the normal one, the reduction applied for Save-Data never takes a JPEG below quality 30, and `learned_quality.savedata_held` in `/v1/stats` and `pagespeed_learned_quality_savedata_held_total` count how often the hold lowers a prediction.

Fixed: Capture requests (screenshots and waterfalls) now answer 504 when the page cannot be loaded, instead of returning an image of the browser's error page. With the browser isolated from the network, that is currently every page (see Upgrading).

Fixed: **Browser analysis:** the optimizer worker could crash when the browser failed to start, or while shutting down. A browser that fails to start is now retried with the same back-off as one that exits right after starting, instead of staying off until the worker restarts.

Fixed: `GET /v1/stats` and the stats WebSocket now carry a `browser` block (Chrome status, profiles generated and used, queue depth, errors, crashes and the CSS inlining counters) when browser analysis is on, so the console's browser analysis section shows data. C API: `ps_scan_element` and `ps_scan_stylesheet` are now marked `PS_NODISCARD` like the other fallible functions, so a compiler warns when a caller ignores their result.

Fixed: **Worker API:** the status line says "502 Bad Gateway" instead of "502 Unknown", and an idle keep-alive connection is closed quietly after the request timeout instead of receiving an unsolicited "504 Request timeout". A "purge all" that fails to reset the cache no longer empties the cache API's URL list and known-sites list while the old entries keep being served.

Fixed: **Worker flags:** `--desktop-width`, `--mobile-width` and `--tablet-width` now accept `0` to turn resizing off for that viewport class, as the config file already did. The `--help` text now gives the correct defaults and descriptions for `--api-socket`, `--agent-optimize-paths`, `--agent-optimize-sitemap-url` and `--web-bot-auth-public-counter`.

Fixed: The optimizer now prints a startup warning when an agent-optimize option such as `--agent-optimize-llms-txt` is given without `--agent-optimize`, instead of silently serving no `/llms.txt`.

Fixed: **Console configuration panel** now matches the worker: the AVIF quality sliders cover 0-100 with higher meaning better quality, the SVG Mode select offers the values the worker accepts (detect, preview, auto), the SVG Preset select sends the number the worker expects, the viewport widths can be set to 0 (off), the size limits stop at what the worker accepts, the Brotli tooltip states the real default of 6, and the startup-only Browser Analysis settings are shown as read-only.

Fixed: **Docker images:** arguments given to the container (`docker run IMAGE --flag`, and the Helm chart's `worker.extraArgs`) now reach the worker; before, they were dropped. `PAGESPEED_HTML_MODE` and `PAGESPEED_WEB_BOT_AUTH_PUBLIC_COUNTER` are added to both images, and the bundled nginx configuration now passes `PAGESPEED_WEB_BOT_AUTH_COUNTER_TOKEN` to the module. See Upgrading for how arguments and variables combine.

Fixed: **Quick-start (combined) Docker image:** 16 `PAGESPEED_*` variables that the worker image honors were ignored, among them `PAGESPEED_AGENT_OPTIMIZE`, `PAGESPEED_AGENT_OPTIMIZE_LLMS_TXT`, `PAGESPEED_WEB_BOT_AUTH` with its key-directory and verified-bots variables, `PAGESPEED_RSL_CAP_*`, `PAGESPEED_NO_ASYNC_CSS`, `PAGESPEED_ASYNC_CSS_MIN_*`, `PAGESPEED_SVG_MODE` and `PAGESPEED_PROACTIVE_IMAGE_VARIANTS`. Both images now apply the same variables with the same meaning (see Upgrading).

Fixed: **Helm chart:** the cache volume limit (`cache.sizeLimit`) now defaults to `1536Mi`, 1.5 times the default `worker.cacheSize` of 1 GiB. The old default of `1Gi` matched the cache size exactly and left no room for the worker's socket and temporary files, and Kubernetes evicts a pod whose emptyDir volume grows past its limit.

Fixed: **Update the bundled Cyclone cache:** fixes a rare data race when copying cached entries into memory, and opening a cache volume that does not exist yet without a size no longer leaves an empty file in its place.

Fixed: The SBOM now records the primary download URL for the bundled giflib (and any other bundled library whose source list spans several lines) instead of the project homepage.

Fixed: The Windows zip (`pagespeed-optimizer-<version>-win-x64.zip`) now includes `THIRD-PARTY-NOTICES`, the licence notices of the third-party libraries built into `pagespeed.dll`, next to `LICENSE` and `NOTICE`.

## 2.12.0 - 2026-12-11

Security: the nginx bundled in the container images (`pagespeed-nginx` and the combined image) is updated to 1.30.9, which fixes seven security issues in nginx (CVE-2026-132779, CVE-2026-137663, CVE-2026-141128, CVE-2026-141132, CVE-2026-141133, CVE-2026-141135, CVE-2026-141138). Update recommended.

Security: fixed host-handling issues in the nginx module and the worker. Affected: 2.11.0 and earlier. Update recommended.

Security: Web Bot Auth verified-bot labelling and RSL-CAP issuer pinning are stricter when more than one key source is configured. Affected: 2.11.0 and earlier. An update is recommended for sites that act on the verified-bot label (for example rate-limit exemptions or allow rules) or that enforce RSL-CAP.

Security: the bundled Brotli library is updated to 1.2.1, which includes the upstream fix for CVE-2026-111497. Affected: 2.11.0 and earlier. Update recommended.

Changed: the worker parses URLs with a WHATWG URL Standard parser, matching the module. C API: `ps_css_flatten_imports` looks up imports by their absolute URL in browser form (lowercase host, no default port, percent-encoded); a lookup keyed by absolute URLs written another way should store them in that form.

Changed: with `--agent-optimize` on, the worker now derives the Markdown copy of pages a web-server module (Apache, nginx, IIS) stores in `--html-mode full` as well as in `markdown-static` and `markdown-rendered`; before, `full` refused those pages and enabling Markdown copies for module-stored pages meant switching the whole worker to a Markdown mode, which also stopped HTML optimization on the optimizer's own nginx front. Only `off` (or `--agent-optimize` off) refuses them now; `--html-mode` governs only the nginx front's own HTML work, and nothing but the Markdown copies and their records (no HTML variant, no browser, no request) are ever made for a module-stored page in any mode. The worker publishes this as `derives_module_markdown` in `pagespeed-shared.conf`, its Markdown codings follow the same condition, and the C API (now 1.17) adds `ps_read_shared_config_module_markdown` so a module checks the worker's capability instead of its `html_mode` (it returns -1 for an older worker, which keeps the earlier rule).

Changed: the nginx module applies agent optimization, and stylesheet inlining and flattening, only for host names the server configuration names exactly. List host names that only a regular-expression or trailing-wildcard `server_name` matches with the new `pagespeed_vouch_hosts` directive (server context; exact names, `*.example.com` and `.example.com`) to keep agent optimization and stylesheet inlining and flattening for those hosts.

Deprecated: ASP.NET Core: `HtmlProcessingOptions.EnableScriptDeferral` (`PageSpeed:Html:EnableScriptDeferral`) never had an effect, because the middleware does not defer scripts. It is now marked `[Obsolete]`, so code that sets it gets a compiler warning. Existing code still compiles and existing `appsettings.json` files still bind; the value is ignored.

Fixed: a host-handling issue in stylesheet flattening.

Fixed: host aliases are honoured for a page's stylesheets.

Fixed: host aliases are honoured for a page's scripts in the page analysis.

Fixed: on a web server that handles requests on several threads, a read or write of a site's purge record could wait several seconds, and longer with more threads, while another process held that record, for example when disk writes were slow. One busy site's record could also hold up calls for other sites. Each call now waits at most about 2 s in total for the record (the file access itself comes on top), and a busy site's record no longer holds up other sites, except when two sites share a lock slot, where the same bound applies. A read that gives up still counts the site's cached pages as purged.

Fixed: the page analysis inlines more of a page's own stylesheets.

Fixed: the Web Bot Auth verifier now finds a directory key by its RFC 7638 JWK thumbprint as well as by its `kid`, so requests signed with keys that a directory publishes without a `kid` verify instead of classifying as `unknown`. `--web-bot-auth-verified-bots` and `PAGESPEED_WEB_BOT_AUTH_VERIFIED_BOTS` accept thumbprints as key ids.

Upgrade: a site whose mod_pagespeed module is set to `DaemonHtmlCache serve-variants` or `serve-cached-html`, and that stayed in report-only only because this worker ran with `--agent-optimize` in `--html-mode full`, starts storing pages and serving from the HTML cache (the Markdown copies, and with `serve-cached-html` the stored pages too) once both this optimizer and a module that reads `ps_read_shared_config_module_markdown` (C API 1.17) are installed, with no configuration change. If you relied on that to keep the HTML cache from storing or serving, set `DaemonHtmlCache report-only` explicitly before upgrading; `--html-mode off` or turning `--agent-optimize` off also stops it, for the whole worker.

Upgrade: server blocks whose names are regular expressions or trailing wildcards need their host names listed with `pagespeed_vouch_hosts` to keep agent optimization and stylesheet inlining and flattening for those hosts; nginx logs a warning at startup for a block whose names are all of that kind.

Upgrade: update the worker and the nginx module together. With more than one `--web-bot-auth-key-directory` URL, write each `--web-bot-auth-verified-bots` entry as `keyid@host=name`, where `host` is the host of the key directory the key comes from, or use the key's RFC 7638 thumbprint as the keyid. Any other entry is labelled `signed-agent`, not a verified bot, and the worker and nginx log a warning when the configuration is loaded. If two key directories share a host, key the entry by the key's RFC 7638 thumbprint instead of `@host`. With more than one `--rsl-cap-key-directory` URL, write `--rsl-cap-issuer` as `issuer@host`; an unqualified issuer accepts no token (`401`) and a warning is logged at load.

## 2.11.0 - 2026-12-05

Security: fixed cross-site scripting issues in HTML rewriting in the worker. Affected: 2.10.0 and earlier. Update recommended.

Security: fixed an information disclosure issue in PNG optimization. Affected: 2.10.0 and earlier. Update recommended.

Security: fixed an access-control issue in the nginx module. Affected: 2.8.0 to 2.10.0. Update recommended.

Security: fixed shared-cache issues in the nginx module that could serve a response meant for one request or visitor to another. Affected: 2.10.0 and earlier. Update recommended.

Security: Discovered by Anthropic's OSS Scanner, as vulnerabilities ANT-2026-1XD4C6Z1, ANT-2026-4TRX91MO, ANT-2026-FBIMSEPS, ANT-2026-FJU4VV9W, ANT-2026-IU1TBCM8, ANT-2026-OGSG48WY, ANT-2026-OJ9CMNVH, and ANT-2026-W7M7VA8A. We thank the scanner team for the reports.

Added: the host-package and NuGet GitHub releases now include `multiple.intoto.jsonl`, an SLSA build provenance statement for their files that `slsa-verifier` checks; RELEASING.md has the command.

Added: C API 1.14, the HTML serve policy for front ends that store HTML pages themselves and serve their Markdown copy. `ps_html_serve_classify` decides from the request and the stored facts whether the stored page or its Markdown copy may answer; Markdown is chosen only by the request's own preference, never for a request with Range, If-Range or Origin, a method other than GET or HEAD, a parent stored with `no-transform` or a request carrying it, a copy the deriver withheld, or an entry dated in the future, and a 304 is answered only for a copy the same call would serve. `ps_html_store_write_params` computes the insert time in one place and refuses an inbound `Age` it cannot trust; `ps_html_stored_facts_from_reads`, `ps_html_markdown_etag`, `ps_if_none_match_matches_weak`, `ps_html_serve_reason_name` and `ps_read_shared_config_html_mode` complete the set. `ps_html_store_classify` accepts the serve modes, `PS_NOTIFY_FLAG_HTML_STORED` lets a module name a page it stored for a host it vouched for, and the decision line gains `vhost_added` and serve-side lines. Additive: callers built against 1.12 are unaffected. After upgrading, stop the web server and the pagespeed-optimizer service, then start the optimizer and then the web server. A graceful reload is not enough.

Added: C API 1.15 for serving cached HTML from a front end's own HTML store. The serve request gains a serve scope (known agents or everyone), an agent class, an operator cap on a served page's age (it only ever shortens the origin's lifetime), fresh-only serving with no validation step, an HTML fallback after a Markdown miss, a conditional-request bit and the stamp of the credentialed policy in force. New pure entry points sort a request's Cookie lines into none, ignorable-only or blocking against a built-in analytics ignore list (session cookies are never ignorable), check an operator's ignore-list addition at configuration load, compute the policy stamp, refuse requests carrying unkeyed forwarding, method-override or AJAX headers and cache-deception paths before any read, and say whether an unsafe method's response invalidates the stored page. Stored pages record whether they came from an anonymous request and under which policy, in a new header block format that also keeps the origin's Cache-Control and Expires lines verbatim.

Added: C API 1.13 can keep a front end's pages in one site's keyspace. `ps_cache_write_headers_sidecar_site` stores a headers sidecar paired with the stored original, `ps_headers_sidecar_read` reads it back with its pairing, `ps_cache_remove_site` removes a page's entries in one site, and `ps_cache_write_site_purge_epoch` and `ps_cache_read_site_purge_epoch` keep a per-site purge time that never moves backwards. `ps_write_params_t` gains `origin_html_hash`; callers built against older headers are unaffected.

Added: the optimizer stores a brotli and a gzip copy of each page's Markdown copy, compressed once when the copy is derived at the configured `brotli_level` and `gzip_level` (a level of 0 disables that coding, and a copy that would not be smaller is not stored), so a front end can send an agent the compressed bytes without compressing per request. A Markdown copy stored before the upgrade, or a compressed copy evicted on its own, is compressed on the next agent request for it, or when a front end asks for it. C API 1.16 adds the coding choice for an `Accept-Encoding` field (`ps_markdown_select_encoding`), a stored-facts call that checks a compressed copy belongs to the stored page and its plain copy, the coding in the serve request and verdict with its own entity tag per coding (the plain copy's tag is unchanged), the reason `no_acceptable_encoding`, a compress-demand notification flag and the worker's published codings. New worker counters report the copies written per coding, codings not smaller than the plain copy, and the compress queue.

Added: the worker setting `html_mode` (`--html-mode`, `html_mode` in `pagespeed.json` and `PATCH /v1/config`) chooses what the worker does with HTML: `off`, `markdown-static`, `markdown-rendered` or `full` (the default, today's behaviour). It replaces `disable_html`, which is still accepted everywhere (`true` is `off`, `false` is `full`) and still reported and written, so existing configurations and older readers of `pagespeed-shared.conf` keep working; when both are given, `html_mode` wins. The `markdown-*` modes write no optimized HTML for any page and keep only the Markdown copy for agents; HTML variants stored earlier under `full` are served until the page changes or is refreshed, so purge after switching to drop them at once. A configuration saved by an older console carries only `disable_html`, so restoring it sets `off` or `full`: a saved workbench configuration with `disable_html: false` moves a `markdown-*` worker to `full`, so set `html_mode` again after restoring one. On pages the nginx front stores, both `markdown-*` modes currently build the agent copy the same way. With a web-server module that stores HTML pages itself, the worker derives their Markdown copy only in a `markdown-*` mode with `agent_optimize` on. After upgrading, stop the web server and the pagespeed-optimizer service, then start the optimizer and then the web server. A graceful reload is not enough.

Added: the worker derives the Markdown copy of an HTML page that mod_pagespeed's HTML store wrote, from the stored bytes alone: no browser runs and no request leaves the worker. It does so only in a `markdown-*` `html_mode` (`markdown-rendered` derives these pages the same way) with `agent_optimize` on, and only for a page the module stored for a host it vouched for; a stored entry that is not an HTML page, was not written by the module's HTML store or carries `Cache-Control: no-transform` is refused and counted in `notifications.rejected_module_render`. A permanent refusal (a page over `max_html_size`, compressed bytes, bytes that do not match the stored content hash, a failed extraction, or a copy below the fidelity floor) is recorded once for that content, so the module stops asking for the copy until the page changes or is stored again; after raising `max_html_size`, a page refused for its size is derived on its next store. The copy carries its own content hash, so the module can answer Markdown requests with an entity tag and a 304. The fidelity floor also applies to copies rendered for the nginx front: a page whose Markdown body holds fewer than 200 non-whitespace bytes gets no copy, and agents get the page itself (`agent_markdown.below_floor`); the same content is not rendered again for ten minutes. New counters: `agent_markdown.module_derived`, `module_withheld` and `module_withheld_skips`.

Changed: much lower disk write load on recent Linux kernels. The shared cache volume was mapped with a huge-page hint, so on filesystems with large page-cache folios (xfs, and ext4 on recent kernels) every small cache update, such as a hit count, dirtied and wrote 2 MiB, and a low request rate could saturate a small disk. The hint is gone, and hit counts are no longer followed by an fsync of the whole volume every second. Cold reads now read only the pages they touch instead of the 2 MiB around them.

Changed: with a 1.15 library the HTML cache is stricter for cookie-bearing requests in every serve mode. A request with a cookie outside the ignore list is neither stored nor answered from the cache unless the operator chose the explicit-public policy and the response is explicitly shareable; before, an explicitly shareable response was stored for any cookie. These rules need the 1.15 library in every serve mode: with an older library a front end gets the earlier cookie rule. Every page stored before the upgrade is not answered from the cache, for HTML and Markdown alike, until it is recorded again; with an earlier module that keeps an unchanged page until its re-store is due, that can take up to half the page's lifetime. A library downgrade reads the new header blocks as missing; purge the site after a downgrade.

Changed: the ids 0xDC and 0xEC now hold the compressed Markdown copies; they were free for an embedder to use before. `ps_cache_write_sentinel` refuses both, and an exact-id read of either returns not-found for an entry the optimizer did not write, so data an embedder stored there with an earlier library is no longer readable and may be replaced. From C API 1.16 the public header needs a C11 (or C++) compiler.

Changed: the container images no longer print a generated `PAGESPEED_API_TOKEN` or `PAGESPEED_PURGE_TOKEN` to the container log. When you do not set them, the entrypoint writes the generated values to `/data/generated-tokens` (mode 0600, one `KEY=value` per line; the path follows `DATA_DIR`) and the log names that file and how to read it, for example `docker exec <container> cat /data/generated-tokens`. Tokens you set yourself are used as before, and no file is written for them.

Changed: the HTML cache store policy now reads `Surrogate-Control` and `CDN-Cache-Control` (RFC 9213). A response whose line in either carries `private` or `no-store` is refused as `private` or `no_store`, with the line name as the detail, so the cacheability report names the real reason instead of an uncarried header. Other values of these lines do not change the stored lifetime; a response carrying either line is still not stored.

Changed: the HTML cache request check accepts an `X-Original-URL` header whose every value equals the request target the page is keyed on, byte for byte, as IIS URL Rewrite sends on a rewritten request, so such requests are stored and answered from the HTML cache. Any other value (another path or query, a case or percent-encoding difference, a second value that differs, a value with an empty path segment, or the `X_Original_URL` spelling) is still refused.

Changed: for pages the nginx front stores, a request that carries a session cookie is no longer served a cached page, even one marked `public` or with an `s-maxage`. Besides WordPress (`wordpress_*`, `wp-postpass_*`, `comment_author_*`) and WooCommerce (`woocommerce_*`, `wp_woocommerce_session_*`), this covers PHP (`PHPSESSID`), Java (`JSESSIONID`), ASP.NET (`ASP.NET_SessionId`, `.ASPXAUTH`, `.AspNetCore.*`), Laravel (`laravel_session`), Django (`sessionid`, `csrftoken`), Express (`connect.sid`), `XSRF-TOKEN`, Drupal (`SESS*`, `SSESS*`), any other cookie whose name starts with `sess` or ends in `_session`, cookies named exactly `sid`, `auth`, `token` or `jwt` in any case (longer names such as `sidebar` or `tokenizer` are not affected), any of these names spelled with a dot where PHP expects an underscore (such as `wordpress.logged_in_…`, which PHP reads as `wordpress_logged_in_…`), a `Cookie` header that does not parse, and any `Cookie2` header. Sites that set such a cookie for every visitor, signed in or not (Laravel sets `XSRF-TOKEN` and `laravel_session`, Django sets `csrftoken` on pages with a form), will see those requests go to the origin instead of the cache. Analytics cookies such as `_ga` are not affected.

Changed: from this release on, the HTML cache policy that mod_pagespeed applies through the library also treats cookies named exactly `sid`, `auth`, `token` or `jwt` (in any case; longer names such as `sidebar` or `tokenizer` are not affected) as session cookies, and recognises a session cookie whose name uses a dot where PHP expects an underscore (such as `wordpress.logged_in_…`). Requests that carry one bypass the shared HTML cache. An ignore-list entry that names such a cookie (for example `sid` or `wordpress.logged_in*`) is still accepted, so existing configurations keep loading, but it is accepted with a warning and has no effect: those cookies always bypass the cache. Pages that mod_pagespeed's HTML cache stored before the upgrade are fetched from the origin once and stored again.

Changed: the cache starts cold once, in every component and for every kind of stored entry, at the update. This version stores everything under new cache keys, so every page, stylesheet, script and image is fetched from the origin once more and optimized again on its first request, and Markdown versions for agents, Early Hints, browser analysis results and llms.txt are built again; entries stored by earlier versions are not used and stay in the cache file until they are evicted. Update the optimizer and the web server modules together. The WeAmp.PageSpeed NuGet package with these fixes follows after the server packages. While earlier and current versions share one cache, neither uses the other's entries, so responses are served from the origin or without optimization until every server runs this version. No purge is needed when updating; before a rollback, see the Upgrade entry below. The configuration files beside the cache file are kept.

Fixed: the HTML parser now reads two more cases as browsers do, or leaves the rest of the page as it came in. Inside the HTML part of an SVG or MathML element, such as `<foreignObject>`, a start tag written as `<div/>` or `<span/>` now leaves the element open, as browsers ignore the slash there, and the slash is written back; `<plaintext/>` stays open everywhere. Where browsers may build a different structure from the markup that follows (an end tag inside SVG or MathML that closes nothing, or that closes the SVG or MathML element through an HTML element's end tag, or a formatting element such as `<b>` closed or reopened differently inside `<foreignObject>`), and where browsers end a `<noscript>`, `<noembed>` or `<noframes>` at an end tag the parser does not read as that element's end, the rest of the page is now served as received: nothing is injected or rewritten after that point, and a Markdown copy of the page ends there. An end tag that carries attributes, such as `</script class="x">`, now ends a `<script>`, `<style>`, `<textarea>` or `<title>` where browsers end it, after its attributes. Well-formed inline SVG and MathML, and pages whose `<noscript>` holds ordinary markup such as an image fallback, are optimized as before.

Fixed: the HTML parser now ends elements where browsers do in more cases, so filters see the rest of the page in the right context. A block-level start tag such as `<div>` closes an open paragraph and the inline elements inside it (`<p><span><div>`); a formatting element such as `<b>` or `<a>` in between, and `<table>` in quirks mode, keep the paragraph open as before. An end tag inside a `<template>` no longer closes elements outside it, and `</template>` and the table end tags (`</td>`, `</tr>`, `</table>` and the others) now close the template, cell or row from HTML content inside SVG or MathML. Inside `<noscript>`, `<noembed>`, `<noframes>` and `<plaintext>`, table end tags and `</template>` are kept as text. `<template/>`, `<title/>`, `<script/>`, `<style/>`, `<textarea/>`, `<xmp/>`, `<iframe/>`, `<noscript/>`, `<noembed/>` and `<noframes/>` stay open up to their end tag, as browsers ignore the slash there (in XHTML served as XML, SVG and MathML the slash still closes the element). End tags with attributes (`</p class="x">`) and tag names with characters such as `&` or `.` are read as tags, and outside SVG, MathML and XML documents `<![CDATA[` ends at the first `>`, as in browsers. When a page ends inside an open element such as `<template>`, `<textarea>`, `<title>` or `<noscript>` and content is added after it, the missing end tags are now written before that content. Otherwise the HTML written out is unchanged, except that a space before `/>` on the tags listed above is dropped, and one is added after a last attribute that has no value or no quotes.

Fixed: a `<base href>` that comes after a `<table>`, `<select>` or `<frameset>` start tag no longer sets the page's base URL for the worker, since browsers may move or drop it there; tables and selects inside a `<template>` do not count, and a `<base>` before all of them is still the page's. A `<frameset>` after the page's `<base>` also leaves the base URL not known. On such a page the worker leaves every subresource with an `integrity` attribute as served, resolved under the page URL and under each `<base>` that may apply, and adds no `<base>` of its own for the browser analysis.

Fixed: the optimizer refused to start when the web server had created a per-site record beside the cache volume: a purge-epoch file (`<volume>.purge-epoch.<site>`) or an HTML-cache breaker trip record (`<volume>.html-trip.<site>`). Those files are shared by every cache-group user and updated in place, so the startup ownership check (and the container entrypoint's cache-directory preparation) no longer requires the optimizer to own them; one that is not a regular file is still refused. Files the optimizer itself rewrites (the volume, the generation file, its sidecars) are still refused when another user owns them.

Fixed: with the nginx module, a response the server produces by rewriting a request internally to a static file is cached under that file's URL, as a direct request for it is; a response an application produces for a rewritten request (try_files, rewrite, an index, a changed `$args`) is cached under the URL the client requested together with the target, so different URLs, and clients a URL is rewritten differently for (by a request header, a cookie, a file on disk), never share an entry. Responses for requests whose target changes while being served (for example a `try_files` match that picks another file by `Accept`), served through an `error_page`, or after an `X-Accel-Redirect` are not cached. Purging a URL also clears the entries stored for its rewritten requests, and URL disallow patterns apply to the URL the client requested. A request whose path spells a character as a percent escape that browsers do not use (anything but an encoded space, `"`, `<`, `>`, `` ` ``, `{`, `}` or non-ASCII text, in uppercase hex), whose target contains a `#`, that nginx reads as another path (dot segments, repeated slashes), or whose request line names another host than its `Host` header is no longer served from or stored in the cache; it is answered by the origin with `X-PageSpeed: MISS`. With the ASP.NET Core middleware, the same holds for a decoded path containing `%`, `?` or `#`. Requests that are not rewritten are cached under the same keys as before.

Fixed: CSS minification no longer rewrites the value of a custom property whose name contains an escaped character. A `{...}` group in such a value was minified as if it were a nested rule block, which could drop empty declarations or merge longhands inside the value; the value is now kept as written, like any other custom-property value.

Fixed: the Markdown copy of an HTML page is more faithful to the page. It is now always valid UTF-8 (a literal no-break space no longer leaves half of its encoding behind, and bytes that are not UTF-8 become U+FFFD). It keeps a `<header>` inside `<main>`, `<article>`, `<section>` or `<aside>`, so a page whose H1 sits in such a header keeps its H1. Multi-line commands keep their line breaks: a multi-line `<code>` that starts its own block becomes a fenced code block, a `<br>` inside `<pre>` is a line break, and a `<pre>` that renders one `<div>` per line stays one fence; fences are always longer than any backtick run in the code. Every named character reference of the HTML Standard and every numeric reference is decoded, also in text that mixes them with literal UTF-8 and in the front-matter title and description, and an unknown reference no longer stops the rest of the text from being decoded. Text the page shows as markup, such as `&lt;img&gt;`, stays an escaped literal (`\<img>`) that no Markdown renderer turns into a tag; square brackets and backslashes in text are escaped too, so link or image syntax a page shows as text never becomes a live link. Bytes that are not UTF-8 at the end of a text node are replaced rather than dropped, and a date in the content wins over one in page chrome. Link labels and inline code are trimmed, a `<br>` inside a heading keeps the heading on one line, the date of a "Last updated" line in page chrome inside `<main>` still becomes the front-matter date, and card links (a link wrapping a heading and a description) are one link each, kept apart. The deriver version is raised, so a page whose copy was withheld under the previous deriver is derived again; a copy already stored is replaced when the page changes or is purged.

Fixed: a visitor with a session cookie from WordPress, WooCommerce or a common web framework could be served the cached anonymous version of a page the nginx front stores when your origin marked that page `public` or gave it an `s-maxage`. Such visitors now get the page from the origin, and their pages are not cached.

Fixed: when the bundled nginx module served a request before the optimizer had created its cache volume (a fresh install, or a new cache directory), the module left an empty file at the volume's name, owned by the web-server user, and the optimizer then refused to start. An open that takes its size from an existing volume now fails without creating anything when there is no volume yet, and attaches once the optimizer has created it. While it waits, the module checks for the volume at most once a second and logs one line instead of one per request. If the optimizer already refuses to start because of such a file, remove the empty volume file it names (owned by the web-server user) and start the optimizer again.

Fixed: browsers read everything after a `<plaintext>` start tag as text, so a `<base>` or injected markup there has no effect. The worker now treats it that way even where its parser closes the `<plaintext>` (its own end tag, an end tag such as `</head>`, or `<plaintext/>`): a later `<base href>` no longer sets the page's base URL, stylesheets, `<style>` and `<script>` elements after it are not read as the page's, a stylesheet `<link>` after it is left as written, and no preload, preconnect or speculation rules element is inserted after it.

Fixed: a `<base href>` inside a `<template>` (a declarative shadow root included), `<noscript>`, `<noembed>` or `<noframes>` no longer sets the page's base URL for the worker's stylesheet and preload handling. Browsers ignore such a `<base>`; the first `<base href>` outside those elements is the page's base, as before.

Fixed: a stylesheet or script whose path holds `//` (and no encoded `/`, `?`, `#`, `%` or NUL) is read again under its decoded path with the `//` kept, so behind ASP.NET Core `/assets//css/a.css` contributes to critical CSS as it did before; reads no longer try a path's still-encoded form, which behind nginx is another URL's key. Integrity-protected references are also left unchanged under the key nginx stores after resolving `.` and `..` segments that an encoded `/` makes (`/a%2F..%2Fb.js` is `/b.js`) and after merging a leading encoded `/` (`/%2Fx/y.js` is `/x/y.js`). A reference whose `.` and `..` segments leave a path starting with `//` (`/.//x/y.js`) is now pinned, read and hinted on the page's host, where the browser fetches it, rather than on host `x`. In the ASP.NET Core library, a stylesheet that can never be read (its URL names the page, is not known for certain, or holds an encoded `/`, `?`, `#`, `%` or NUL) no longer marks the page for reprocessing on every request.

Fixed: the worker now resolves `<base href>` and subresource URLs as browsers do in more cases, so integrity-protected scripts and stylesheets are left unchanged at the URL the browser fetches. In http and https URLs a `\` before the query is read as `/`; tabs and line breaks are removed and surrounding spaces stripped; `.` and `..` path segments (also written `%2e`) are removed from every http and https reference, so `/static/../js/app.js` is `/js/app.js`; a query-only (`?v=2`) or fragment-only reference resolves against the base URL's file; a `://` later in a relative URL (`a.js?cb=http://x`) no longer makes it absolute; and a valueless or empty `<base href>` is used as the page URL, so a later `<base>` no longer counts. Non-ASCII characters in a `<base href>` or an integrity-protected reference, whether written directly or as character references such as `&uuml;` or `&euro;`, are read in the percent-encoded UTF-8 form the browser requests, and such a `<base href>` is no longer skipped in favour of a later one; a stylesheet whose href has such characters is now read at that URL for critical CSS. A `<base href>` inside `<noscript>` is now treated as a possible base, since browsers with scripting off use it. Integrity pins and stylesheet reads now use the key the server module stores a resource under (its percent-decoded path), so references with non-ASCII characters or `%20` in their path are matched. A page whose parse is cut short with too many possible `<base>` tags still protects the integrity references after that point. A stylesheet link whose href names the page's own URL is no longer read as CSS (it keeps the stylesheets render-blocking), and an imported stylesheet's relative `url()` with `://` in its query is now rebased. Pages with a well-formed base are handled as before.

Fixed: the HTML parser handles more malformed markup the way browsers do.

Documentation: the "Serve Markdown to AI agents" page says, in blocks marked for the next release, that the module's HTML cache is off by default and that `report-only` is the first step, quiet without an optimizer library that publishes the HTML store policy.

Documentation: the "Serve Markdown to AI agents" page marks the module's HTML cache as experimental, in blocks marked for the next release.

Documentation: the "Serve Markdown to AI agents" page now describes how to opt in to the module's HTML cache on Apache and nginx (`DaemonHtmlCache serve-variants`): restart the optimizer first, start the worker with `--html-mode markdown-static` (or `markdown-rendered`) and `--agent-optimize`, and run `report-only` before `serve-variants`. The module alone does not produce the Markdown copy.

Documentation: the "Serve Markdown to AI agents" page has a new section, marked for the next release, on serving stored pages from the module on Apache and nginx (`DaemonHtmlCache serve-cached-html`): its requirements, its settings and their defaults, and which requests and pages it stores and answers. The TTFB and WordPress posts, the WordPress pages and the download page's WordPress card mention the opt-in HTML cache in blocks marked for the next release.

Upgrade: after upgrading, stop the web server and the pagespeed-optimizer service, then start the optimizer and then the web server. A graceful reload is not enough. No cache action is needed on upgrade. For the lower disk write load (see Changed) to take full effect, clear the operating system's page cache or reboot after the restart.

Upgrade: no cache purge is needed when updating the optimizer; the update starts its cache cold. Before downgrading the optimizer to an earlier release, purge its cache fully through the cache API (`POST /v1/cache/purge` with `{"scope": "all", "confirm": "purge-all"}`), or stop the worker and remove its cache volume, because an older optimizer would read entries stored before the update.

Known issue: nginx: with the realip module, set `set_real_ip_from` and `real_ip_header` at `http` or `server` level; the module takes the client address from the server-level realip configuration.

## 2.10.0 - 2026-11-23

Security: fixed an issue that could let content not meant to be shared reach optimized pages served to other visitors. Affected: 2.9.2 and earlier. Update recommended.

Changed: a stylesheet, script or image is inlined, combined or used for image dimensions in an optimized page only when your server marks it as shareable: not `Cache-Control: private` or `no-store`, no `Vary` on anything but `Accept-Encoding` (so `Vary: Origin` or `Vary: User-Agent` also stops these optimizations), and no `Set-Cookie`. This includes load-balancer affinity (sticky-session) cookies and session or consent cookies. Assets sent with `Cache-Control: private` are not rare (some frameworks, application servers and hosting defaults send it); such assets are no longer inlined, combined or sized, so affected pages can be larger or make more requests than before. `/v1/stats` counts the refusals under `subresource_refusals`, and the worker log names each origin once with the reason. Serve shared static assets with a shareable `Cache-Control`, without those cookies and without a `Vary` beyond `Accept-Encoding` to keep these optimizations.

Security: fixed an issue in the experimental agent optimization (off by default) that could let content not meant to be shared reach the stored Markdown copy and `/llms.txt`. Affected: 2.9.2 and earlier releases that include agent optimization. Update recommended.

Security: fixed an issue in browser analysis (off by default) that could let an analysed page reach network destinations it should not. Affected: 2.9.2 and earlier releases that include browser analysis. Update recommended.

Changed: agent optimization now fetches only public origins by default. If a site you optimize is served from an internal address, list it with the new worker flag `--agent-render-private-origins` (container: `PAGESPEED_AGENT_RENDER_PRIVATE_ORIGINS`). The worker logs a warning naming the flag the first time it skips such a site.

Changed: the container images no longer print a terms notice at startup, and `ACCEPT_EULA` is no longer needed. The software is licensed under the Apache License 2.0; see https://modpagespeed.com/terms/ for the terms of the website, the package repository and support.

Changed: a cache read that finds the entry briefly locked by a concurrent write now retries once, after about 1 ms, instead of counting as a miss, so the request is served from the cache. If the retry finds it locked again the read is a miss as before. Two new counters on `/v1/metrics` show how often this happens: `pagespeed_cache_busy_reads_total` (reads retried) and `pagespeed_cache_busy_retry_hits_total` (retries that found the entry).

Fixed: with agent optimization on, a request was served the page's Markdown copy whenever its `Accept` header mentioned `text/markdown`, even as `text/markdown;q=0` (which means "not acceptable") or at a lower q-value than `text/html`. The Markdown copy is now chosen only when `text/markdown` is named with a q-value above 0 and at least the q-value `text/html` gets (directly or through `text/*` or `*/*`). A tie selects Markdown, so agents such as those sending `Accept: text/markdown, text/html, */*` still get it; `q=0`, a lower q-value, wildcards alone and malformed `Accept` headers get HTML. The nginx module also reads every `Accept` header line of a request, not only the first. This applies to the nginx module and the ASP.NET Core middleware.

Documentation: the image filters page describes the new `PngLossyFallbackMaxSizePercent` option of the module, which is off by default: how to turn it on for nginx and Apache, when it applies, that a PNG classed as sensitive to compression noise can still be served as lossy WebP with it on, and how to opt a path out.

## 2.9.2 - 2026-11-18

Security: the nginx bundled in the container images (`pagespeed-nginx` and the combined image) is updated to 1.30.7, nginx's security release of 2026-11-18, which fixes nine security issues in nginx: memory-safety issues (among them in HTTP/2, HTTP/3, the resolver and the mail proxy), two TLS-verification and access-restriction bypasses in the stream module, and a denial-of-service loop (CVE-2026-125283, CVE-2026-123007, CVE-2026-123633, CVE-2026-121810, CVE-2026-123634, CVE-2026-113425, CVE-2026-120967, CVE-2026-123640, CVE-2026-118899). Update recommended.

Fixed: the container images (`pagespeed-worker` and the combined image) and the ASP.NET Core package (WeAmp.PageSpeed.AspNetCore) now carry the console and workbench fix listed under 2.9.1: for nginx sites, the URL Inspector again shows a URL's optimized variants.

Changed: the Helm chart 0.3.17 is published with this release; its default image version is 2.9.2.

## 2.9.1 - 2026-11-17

Fixed: in the pagespeed-optimizer console and workbench (including the VS Code view), for nginx sites, where each server block keeps its own cache entries, the URL Inspector again shows a URL's optimized variants, and selection preview and content preview work again. Before, clicking a URL showed "No alternates found". Reprocess from the console also addresses the URL's own server block. Purge from a URL row now clears that server block's copy only; a purge through the API without a site still reaches every block. URLs saved in a URL group before this release show their variants again after they are added to the group again. The container images get this fix with the next image release; the mod_pagespeed admin console was not affected.

## 2.9.0 - 2026-11-17

Security: fixed shared-cache issues that could serve a response meant for one visitor to other visitors. Affected: 2.8.1 and earlier. Update recommended.

Security: fixed issues that let one site's cached responses or restricted content be served on another site or to clients it was not meant for, in multi-site setups and in the ASP.NET Core package. Affected: 2.8.1 and earlier. Update recommended.

Security: fixed cross-site scripting issues in how HTML pages are rewritten. Affected: 2.8.1 and earlier. Update recommended.

Changed: the Helm chart 0.3.16 is published with this release; its default
image version is 2.9.0.

Changed: in the ASP.NET Core middleware (WeAmp.PageSpeed.AspNetCore), on a cache miss, a response that would be cached is fetched once more as an anonymous request (no signed-in user, cookies or credentials, from the client address `224.0.0.0`); only that response is stored, and the visitor still gets its own. The app therefore handles each response that gets cached twice. Put rules that admit clients by address or identity after `UsePageSpeed()`, or list their paths in `ExcludePaths`. Call `UseRouting()` after `UsePageSpeed()`: an endpoint selected ahead of it is cached only when nothing about its selection can depend on the client. For an app whose GET handlers have side effects, set the new `RecordResponses` option to `false`: pages are still optimized, and nothing new is cached.

Changed: a response whose `Vary` names a request header other than `Accept-Encoding`, such as `Accept`, `User-Agent`, `Save-Data` or `Origin`, is no longer cached or optimized. It is passed through from the origin on every request, so each client gets the origin's answer to its own request. The ASP.NET Core middleware (WeAmp.PageSpeed.AspNetCore) behaves the same way as the nginx module, and also counts a `Vary` set by middleware that runs before it. The native modules that store through the optimizer worker follow the same rule (`ps_vary_uncacheable` now refuses these values, and `ps_vary_varies_accept` returns 0). Entries cached by earlier versions are not used after the upgrade, so the cache starts empty.

Fixed: in the ASP.NET Core middleware (WeAmp.PageSpeed.AspNetCore), the cached Markdown copy of a page served to an agent (`Accept: text/markdown`) no longer carries `Content-Encoding: gzip`. The copy is sent uncompressed, and the header made clients that accept gzip fail to decode it. The nginx module was not affected.

Fixed: the Markdown copy served to agents no longer contains empty `[](#anchor)` links. A link with no visible text, such as a heading permalink or an icon-only link, is left out, so a heading reads `## Roll back` instead of `## Roll back[](#roll-back)`. Links that wrap an image with alt text are unchanged.

Changed: in the nginx module, with agent optimization on, every HTML response names `Accept` in its `Vary` header (for example `Vary: Accept-Encoding, User-Agent, Accept`), including pages that have no Markdown copy yet, so a cache in front of nginx keeps the HTML and the Markdown copy of a URL apart. An origin that already sends `Vary: Accept` does not get it twice. With agent optimization off, `Vary` is unchanged. A CDN that keys on `Vary` stores a copy per distinct `Accept` value for these pages.

Fixed: in the nginx module, a revalidated response whose 304 from the origin carries `Vary: Accept` no longer lists `Accept` twice in its `Vary` headers.

Fixed: a cache volume path that cannot be used is reported and not used, and an idle cache no longer wakes up about 20 times a second (the Cyclone cache library was updated).

Added: the Markdown copy for agents and `/llms.txt` carry an `x-markdown-tokens` header with an estimate of the number of tokens in the body (the body size in bytes divided by four, rounded down). The new nginx directive `pagespeed_agent_content_signal` sets a `content-signal` header for these responses, for example `pagespeed_agent_content_signal "search=yes, ai-input=yes, ai-train=no";`. Without it no `content-signal` header is sent.

Changed: in the ASP.NET Core middleware (WeAmp.PageSpeed.AspNetCore), a response fetched for a visitor whose request carries cookies is shared with other visitors only when the origin marks it shareable. A page (any response that is not a stylesheet, script or image) needs `Cache-Control: public` or a single `s-maxage` above zero; `s-maxage=0`, a malformed value, a repeated `s-maxage` or `must-revalidate` alone does not count. A cached page is served to a visitor with cookies only with the same mark; otherwise the request goes to the application. The same applies to the page's Markdown copy for agents and its Early Hints. A stylesheet, script or image fetched with cookies is cached only when the origin states its lifetime (`max-age`, `s-maxage`, or `Expires` without a `Cache-Control` header); the middleware's default lifetime does not apply. An empty `Cookie` header counts as a cookie. Sites whose pages are requested with cookies (for example analytics or consent cookies) and are not marked `public` see more requests reach the application; add `public` to pages that are the same for every visitor to keep them cached. Requests with an `Authorization` header are handled as before.

Changed: in the ASP.NET Core middleware (WeAmp.PageSpeed.AspNetCore), with agent optimization on (`EnableAgentOptimize` and the worker's `--agent-optimize`), every HTML response the middleware optimizes or serves from its cache names `Accept` in its `Vary` header (for example `Vary: Accept-Encoding, User-Agent, Accept`), including pages that have no Markdown copy yet, so a cache in front of the application keeps the HTML and the Markdown copy of a URL apart. An application that already sends `Vary: Accept` does not get it twice. With agent optimization off, `Vary` is unchanged. The added `Accept` is not stored with the cache entry. Which requests are served the Markdown copy is unchanged.

Added: in the ASP.NET Core middleware, the Markdown copy for agents carries an `x-markdown-tokens` header with an estimate of the number of tokens in the body (the body size in bytes divided by four, rounded down). The new option `PageSpeed:AgentContentSignal` sets a `content-signal` header for the Markdown copy, for example `"AgentContentSignal": "search=yes, ai-input=yes, ai-train=no"`. Without it no `content-signal` header is sent. A value that is not printable ASCII on one line, or is longer than 512 characters, fails options validation at startup.

Changed: the worker's `--help` output now lists the `--rsl-cap-*` options, which it already accepted.

Changed: in the nginx module, a response fetched for a visitor whose request carries cookies is shared with other visitors only when the origin marks it shareable. A page (any response that is not a stylesheet, script or image, including XHTML, JSON and plain text) needs `Cache-Control: public` or a single `s-maxage` above zero; `s-maxage=0`, a malformed value or a repeated `s-maxage` does not count. A cached page is served to a visitor with cookies only with the same mark; otherwise the request goes to the origin. The same applies to the page's Markdown copy, its Early Hints, and `/llms.txt`. A stylesheet, script or image fetched with cookies is cached only when the origin states its lifetime (`max-age`, `s-maxage` or `Expires`). Requests with an `Authorization` header are handled as before. The cache starts empty after the upgrade: entries stored by earlier versions are not used. See UPGRADING.md.

Changed: the JPEG quality of a desktop (full-size) image variant no longer depends on the smaller mobile and tablet variants built before it. Desktop and other full-size JPEG variants can come out larger or smaller than before. A normal-client WebP or AVIF variant is now always compared against the full-size JPEG, so it is no longer refused because of an earlier viewport.

Changed: in the nginx module, each server block keeps its own cache entries and optimized variants. Server blocks that share a cache path no longer share entries, also when they list the same host names, so each block fetches and optimizes its own copy of a URL. A block's entries belong to its server names and listen addresses: adding or removing either starts the block with an empty cache. The cache starts empty after the upgrade. See UPGRADING.md.

Changed: `GET /v1/cache/select` takes the `site` listed by `GET /v1/cache/urls`, as `GET /v1/cache/alternates` does, so it finds entries stored per site.

Documentation: the install guide now says to add the nginx directives to an existing server block, describes the worker and module as separately versioned, and the admin console Apache sample uses `Require local`.

Documentation: the docs no longer say "the same release" for the module and the optimizer, which are versioned separately and upgraded or rolled back together, and they now say that AVIF is opt-in only for the module's rewritten image URLs, while direct requests for the original image URL are negotiated by the optimizer worker from the Accept header and can return AVIF with no filter enabled.

Documentation: the image filter pages no longer say `convert_to_webp_lossless` converts "lossless instead of lossy". PNG and GIF images the image analysis classes as photographic take the lossy path; only those classed as graphics become lossless WebP, and a large, smooth photo can be classed as a graphic. The pages now say so and suggest serving photographs as JPEG or letting the optimizer worker negotiate the original URL.

## 2.8.1 - 2026-11-08

Changed: the Helm chart 0.3.15 is published with this release; its default
image version is 2.8.1.

Fixed: the cache detail view of the admin console and `GET /v1/cache/alternates` find entries stored per site. The endpoint takes the `site` listed by `GET /v1/cache/urls`. In 2.8.0 every such entry showed as not in the index. Affected: 2.8.0.

Fixed: pages built with Tailwind CSS v4 get inlined critical CSS and deferred stylesheets again. In 2.8.0 those pages kept render-blocking stylesheets and no inlined critical CSS. Affected: 2.8.0.

Known issue: `ps_css_validate` in the C API and `CssProcessor.Validate` in the ASP.NET Core package still reject Tailwind CSS v4 stylesheets, as in 2.8.0. The critical CSS fix above does not change them.

Fixed: pages whose stylesheet is larger than 64 KiB get critical CSS and deferred stylesheets again. In 2.8.0 those pages kept render-blocking stylesheets and no inlined critical CSS. Pages were still served correctly. Affected: 2.8.0.

## 2.8.0 - 2026-11-05

Changed: the Helm chart 0.3.14 is published with this release; its default
image version is 2.8.0.

Security: an optimized page could carry content from a stylesheet, image or other page that the server serves only to some clients. Page variants are now built only from content the site serves to any client. Affected: 2.7.0 and earlier. Update recommended.

Changed: before the optimizer first uses a cached stylesheet, image or page to build another page's optimized version or `/llms.txt`, it makes one request for it to confirm that the site serves it to any client, and confirms it again every few minutes. Content it cannot confirm is left out, and a stylesheet left out stays render-blocking. Pages served under a host name the web server has not confirmed for the site can lose more. In the nginx module, that includes every page of a catch-all block such as `server_name _;`: until the name is confirmed, those pages are optimized without other cached files, so they get no critical CSS from external stylesheets and no image dimensions, and their stylesheets keep their `@import` rules. To confirm a name, list it in the server block's `server_name` or in the optimizer's host alias file (`pagespeed-hosts.conf`). With the ASP.NET Core package, an app whose `AllowedHosts` is `*` (the project template default) or not set confirms no host name, but its pages still use a stylesheet or image the package cached for a visitor who was not signed in, so they keep these optimizations as long as those files are served to visitors who are not signed in; a stylesheet or image cached only for signed-in requests is still not used. Setting `AllowedHosts` to the site's host names confirms them. Stylesheets that mod_pagespeed passes to the optimizer keep their `@import` rules.

Security: with agent optimization on, pages that the server's address rules restrict to local clients could appear in the outputs for agents, in the nginx module and the ASP.NET Core package. Affected: 2.7.0 and earlier. Update recommended for sites with agent optimization on.

Changed: the optimizer's own agent fetches (for the markdown variant and `/llms.txt`) now appear as the client address `224.0.0.0` to access rules when they arrive from the server's own host: in the nginx module to `allow` and `deny`, `$remote_addr` and the access log, and with the ASP.NET Core package in `HttpContext.Connection.RemoteIpAddress` for middleware after `UsePageSpeed()` (or after `UsePageSpeedAgentFetchLabel()`, for middleware that must run earlier). Pages under a rule that admits only local clients are no longer included in the agent outputs. Behind a proxy, the ASP.NET Core package needs `UseForwardedHeaders()` before `UsePageSpeed()`.

Changed: image variants are now checked against the original image. Large noisy photos are no longer smoothed before encoding; their variants keep the original's detail and are larger than before, in some cases much larger, though still always smaller than the source. Some noisy photos no longer get an AVIF variant and are served the JPEG variant instead, and when no smaller variant meets the quality bar the original is served. The `--denoise-*` options and their config keys are deprecated and ignored, and the statistics field `content_analysis.denoised` and the metric `pagespeed_images_denoised_total` are deprecated and always 0.

Security: in the nginx module, a client that the server's access rules refuse could still receive responses served from the optimizer's cache. Affected: 2.7.0 and earlier. Update recommended.

Changed: in the nginx module, a response from the optimizer's cache is now served only after nginx's access checks (`allow` and `deny`, `auth_basic`, `auth_request` and other access modules) have admitted the request, whatever caching the origin allowed. The async-CSS loader script and the Web Bot Auth public counter now follow the same access rules; in a location that requires credentials, exempt their paths for clients that should reach them. As before, `limit_req` and `limit_conn` count cache hits.

Changed: when a page's stylesheet stays render-blocking, because the page has
not been confirmed for deferral, the browser sandbox is off, or async CSS is
turned off with `--no-async-css`, the worker no longer also inlines a copy of
the above-the-fold CSS next to it. Those pages are served smaller, and the
stylesheet link is unchanged; first paint still waits for the full
stylesheet, as before. A page whose stylesheet is applied by script, or
sits after the page content, keeps the inlined block. Pages confirmed for
deferral are unchanged, and a page that becomes confirmed gets the inlined
block and the deferred stylesheet together. If you set `--no-async-css`,
pages no longer get an inline above-the-fold CSS block while stylesheets stay
render-blocking, so check your pages look right; inlining without deferral is
no longer available.

Security: in the nginx module, some responses the origin marks as not storable could enter the shared cache and be served to other visitors. Affected: 2.7.0 and earlier. Update recommended.

Security: in the nginx module with agent optimization on, a client could make the optimizer fetch pages from hosts the site does not serve, including internal ones, and read parts of them back. Affected: 2.7.0 and earlier. Update recommended for sites with agent optimization on.

Changed: in the nginx module, agent optimization (the synthesized `/llms.txt` and the markdown variant for agents) now applies only to host names that the server block lists in `server_name` (exact, wildcard or regular-expression names) or that the optimizer's host alias file names. A listed name with a port other than the one nginx itself listens on counts as unlisted, unless the host alias file names that host and port; behind a port mapping or a proxy the port visitors use is not nginx's listen port, so list that host and port in the alias file to keep agent optimization. Under any other name, for example on a catch-all `server_name _;` block or when a site is reached by its address, `/llms.txt` comes from the origin, agents get the normal page, and while agent optimization is on HTML is cached but not optimized. List every name a site is reached by in its `server_name` to keep agent optimization for it.

Security: with the ASP.NET Core package and agent optimization on, a client could make the optimizer fetch from hosts the site does not serve, including internal ones. Affected: 2.7.0 and earlier. Update recommended for ASP.NET Core sites with agent optimization on.

Changed: with the ASP.NET Core package, agent optimization now applies only to host names listed in the application's `AllowedHosts`. When `AllowedHosts` is `*` or not set, agents get the normal page, and while agent optimization is on HTML is cached but not optimized; list the site's host names in `AllowedHosts` to keep both.

Security: the ASP.NET Core package no longer stores responses to signed-in requests in its cache, so they cannot be served to other clients. Affected: 2.7.0 and earlier. Update recommended.

Changed: with the ASP.NET Core package, a response is cached only when the request was anonymous: no `Authorization` or `Proxy-Authorization` header, no signed-in user, and no authorization requirement on the endpoint (endpoints that allow anonymous access are still cached). Pages and assets requested only by signed-in clients are no longer cached across clients; a page served to a signed-in client is still optimized for that response. Existing cache entries are rebuilt with the cache cold start of this version.

Security: reduced differences between the HTML parser and browsers in where some elements end. Affected: 2.7.0 and earlier. Update recommended.

Security: hardened HTML parsing so that inline SVG and MathML are read as browsers read them, and optimizations no longer treat their content as page styles or scripts. Affected: 2.7.0 and earlier. Update recommended.

Security: critical CSS is no longer written into a page when it contains text that a browser could read as markup. Affected: 2.7.0 and earlier. Update recommended.

Changed: the cache starts cold once, in every component and for every kind of stored entry, at the update. This version stores everything under new cache keys, so every page, stylesheet, script and image is fetched from the origin once more and optimized again on its first request, and Markdown versions for agents, Early Hints, browser analysis results and llms.txt are built again; entries stored by earlier versions are not used and stay in the cache file until they are evicted. Update the worker, the nginx module and the ASP.NET Core package together: while earlier and current versions share one cache, neither uses the other's entries, so responses are served from the origin or without optimization until every server runs this version. No purge is needed when updating; before a rollback, see the Upgrade entry below. The configuration files beside the cache file are kept.

Upgrade: no cache purge is needed when updating the optimizer; the update starts its cache cold. Before downgrading the optimizer to an earlier release, purge its cache fully through the cache API (`POST /v1/cache/purge` with `{"scope": "all", "confirm": "purge-all"}`), or stop the worker and remove its cache volume, because an older optimizer would read entries stored before the update.

Changed: a page whose critical CSS contains text that a browser could read as markup is served without the inline critical CSS, and its stylesheets stay render-blocking. Range media queries are not affected when a space follows each `<`.

Changed: the optimizer now keeps the work of each site that records into it apart. A notification can name the site it belongs to, and everything the optimizer stores, reads, deduplicates or purges for it stays within that site. Notifications without a site behave as before. `POST /v1/cache/purge`, `/v1/cache/reprocess`, `/v1/cache/content` and `/v1/cache/urls` take an optional `site`; a purge without one covers every site the optimizer has stored work for, and its response lists the count per site. The optimizer remembers those sites in `pagespeed-sites.conf` beside `pagespeed-hosts.conf`.

Changed: agent optimization (the markdown variant for agents and the synthesized `/llms.txt`) now runs only for notifications whose sender has checked the host name against the names the site serves: the nginx module checks `server_name` and the host alias file, and the ASP.NET Core package checks `AllowedHosts`, as described above. For a notification without that check, for example a reprocess requested through the API, the optimizer builds no markdown variant and no `/llms.txt`, and still optimizes the page itself.

Upgrade: the worker notification protocol is now version 6. Reload nginx, Apache or IIS after upgrading the optimizer. Until the web server reloads, its notifications are refused and counted, and nothing new is optimized; serving is not affected.

Added: the C API (PS_API 1.12) gains site identity: `PS_SITE_ID_CHARS`, the `PS_NOTIFY_FLAG_HOST_VOUCHED` and `PS_NOTIFY_FLAG_FROM_MODULE` flags, the `site` and `notify_flags` fields of `ps_notify_params_t`, and `ps_cache_read_best_site`, `ps_cache_read_alternate_site` and `ps_cache_write_original_site`. A caller of `ps_notify_worker_ex` built against an earlier header is still served, without a site, and the library logs that once per process.

Changed: CSS minification keeps `/*! … */` comments and comments containing `@license` or `@preserve`.

Fixed: plain http ASP.NET Core sites now get critical CSS from their external stylesheets. For C API embedders, `ps_html_config_t` gains a `scheme` field (PS_API 1.12): initialize with `ps_html_config_init_auto` and set it to the page's scheme; a config from `ps_html_config_init` keeps reading under `https`.

Fixed: print stylesheets no longer change how the page looks on screen when critical CSS is on. Rules from a stylesheet or `<style>` element with `media="print"` could be inlined as screen rules, so a print layout that hides the header and footer also hid them on screen. The inlined CSS now keeps each stylesheet's media. Affects the ASP.NET Core package and, for pages that get inlined critical CSS, the worker.

Fixed: ASP.NET Core: a separately run optimizer worker configured with `Worker.SocketPath` and `AutoStart` off now receives notifications from the middleware. Before, the middleware dropped every notification in this setup, so the worker built no optimized variants (images, critical CSS) for the site.

Fixed: a visitor whose browser did not ask for reduced data no longer receives the reduced-quality Save-Data image when the normal image for that screen is not ready yet; it gets a normal image instead. This is a fix to how existing variants are chosen. It adds no new variant.

Changed: lazy-loaded images now also get `decoding="async"`, unless the page already sets a decoding attribute; the LCP candidate image and the first iframe are left as they are.

Changed: fetches for agent-ready copies ask the origin for a compressed response, using less origin bandwidth; requires a curl build with compression support, as standard builds have.

Added: the admin console now shows how much of the saving on responses served from the optimizer's cache came from compression applied by mod_pagespeed and how much from its optimization; your web server's own compression on other responses is not counted. The two parts, plus a share not yet attributed, add up to the total saving. The total now counts HTML that the optimizer makes larger, for example by inlining above-the-fold CSS or adding preload hints; earlier versions counted that as zero, so the total can read lower than before without anything optimizing less. After the update the caches start cold, so the split fills in as pages are re-optimized; until then the console shows the total only.

Fixed: the JavaScript minifier now leaves some scripts in legacy multibyte encodings unminified, keeping the original code.

Changed: XHTML pages (served as application/xhtml+xml) are served without the inline critical CSS block, and their stylesheets stay render-blocking.

## 2.7.0 - 2026-10-31

Changed: the Helm chart 0.3.13 is published with this release; its default
image version is 2.7.0.

Fixed: in the nginx module, HTTP/1.1 requests over TLS were cached under the `http` scheme, so they shared entries with plain-HTTP requests for the same host and URL and did not share them with HTTP/2 and HTTP/3 requests. The scheme now comes from the connection's TLS state for every protocol, so requests over TLS use `https` and plain HTTP uses `http`. Entries cached by an earlier version for HTTP/1.1 over TLS are fetched again from the origin. `pagespeed_trust_x_forwarded_proto` behaves as before.

Changed: the worker now logs a warning when the deprecated `quality_cap_margin` setting is set in the configuration file or through a configuration update; the setting has no effect. Use `no_quality_cap` to turn the quality cap off.

Fixed: on Windows, a cache reset no longer fails when the web server module or the ASP.NET Core package is reading the cache's generation file at that moment.

Fixed: with the ASP.NET Core package, the `/console/` admin UI can now reach the optimizer worker from host-network containers on some container runtimes, where it previously failed with a bad gateway error.

Fixed: on Windows the cache now works when the cache directory path contains non-ASCII characters (the Cyclone cache library was updated).

Fixed: Early Hints (`103`) are now sent over HTTP/2 and HTTP/3, not only HTTP/1.1, when the module is built against nginx 1.29.0 or newer, so browsers on typical TLS deployments can start preloading stylesheets while the page is still being prepared. Early Hints are also sent for clean URLs without a file extension (such as `/about`) when the client asks for HTML; previously only URLs ending in `.html` or `/` got them.

Fixed: over HTTP/3 the nginx module looked up cached pages under an empty host name, so HTTP/3 requests never found the entries stored for their site. They now use the request's host, as HTTP/1.1 and HTTP/2 do.

Fixed: critical CSS now keeps the above-the-fold rules of minified `@supports(...)` blocks written with no space before the parenthesis; previously those blocks were left out.

Fixed: JavaScript minification now keeps licence comments (`/*! ... */`, `@license` and `@preserve`) in the output instead of dropping them, so the licence notices of bundled libraries survive.

Fixed: JavaScript minification now handles ES modules that use `let` destructuring in `for` loops (such as `for (let {a, b} of items)`); previously such scripts were left unminified.

Fixed: the EXIF orientation reader for JPEG images tightens its bounds handling of malformed metadata.

Fixed: with the ASP.NET Core package, the ETag on a response served from the cache is now derived from the response body. Previously it was built from the insertion time and the length, so two different bodies of the same length cached in the same second shared an ETag and a client could keep stale content. Identical content keeps the same ETag, so conditional requests still get `304 Not Modified`. Clients revalidate once after upgrading.

Security: with the ASP.NET Core package, headers the application sets (such as
`Content-Security-Policy`, `Access-Control-Allow-Origin` and
`X-Content-Type-Options`) could be missing from responses served from the
cache. Cached responses now carry them, and a response with a header that
cannot be replayed from the cache is no longer cached. Update recommended.
Entries cached by an earlier version are fetched again from the origin.

Changed: the ASP.NET Core package and the optimizer worker must be upgraded
together. A worker older than 2.6.0 does not carry the new cache entry
information across the variants it writes, so the package fetches those
variants again from the origin instead of serving them from the cache.

Fixed: when the C library could not open the cache (`ps_cache_open`), `ps_last_error_message()` said only "Failed to create cache". It now includes the cache's own reason, for example a refused volume file or a path that cannot be created, so applications and the web server modules can log why the cache did not open. The C interface is unchanged.

Fixed: images from an origin that sends neither `ETag` nor `Last-Modified` were served without an `ETag` when the optimizer left them as they were, because they were already optimal (common for PNG and JPEG), or because their type is not optimized and its compressed copies were already stored, so clients could not revalidate them and always downloaded the full image. These images now carry an `ETag` and answer a matching `If-None-Match` with `304 Not Modified`.

Fixed: the script-coverage analysis now takes coverage only for scripts the analysis browser actually received. A script that could not be loaded is reported as having no coverage data, so it no longer gets a coverage figure and a deferral recommendation it did not earn.

Fixed: with the nginx module, when the cache volume failed to open because another process (such as the optimizer worker) was holding it, the module deleted the volume and created a new one. The other process kept writing to the deleted file, so the two sides stopped sharing cached entries until that process restarted. The module now deletes and recreates the volume only when it is damaged. In any other case it leaves the volume in place, logs the reason and serves without the cache until the next successful open.

Fixed: the ASP.NET Core package's worker host now logs when the optimizer worker it started exits on its own. A non-zero exit is logged as an error with the exit code, how long the worker ran, and the last lines of its error output; a clean exit is logged as a warning. A normal shutdown, including a worker that exits just ahead of the host, logs one information line. Before this, a worker that failed at startup (for example because its API port was already in use) left nothing in the application log.

Fixed: WebP and PNG images that carry an EXIF orientation (a photo taken with the camera turned) were optimized sideways, because only JPEG orientation was honoured. The orientation in the WebP `EXIF` chunk and the PNG `eXIf` chunk is now applied, so converted and resized variants display upright, and the width and height the optimizer adds to images match the upright image. A PNG with an orientation tag that would be optimized in its own format is served as the origin sent it, so its tag is kept.

Changed: the ASP.NET Core NuGet packages now carry the repository URL and commit and embed Source Link information, so a debugger can step into the middleware source and nuget.org links to the repository.

## 2.6.0 - 2026-10-28

Fixed: pages from an origin that sends neither `ETag` nor `Last-Modified` were served without an `ETag` when the optimizer left the page, stylesheet or script unchanged, so clients could not revalidate them and always downloaded the full page. These resources carry an `ETag` again and answer a matching `If-None-Match` with `304 Not Modified`.

Fixed: the optimizer worker's `--help` text said `--agent-optimize-llms-txt` implies `--agent-optimize`. It does not: `/llms.txt` is published only when both flags are set, so the help now says the flag requires `--agent-optimize`.

Fixed: on Windows, a full cache purge (`POST /v1/cache/purge` with
`"scope": "all"`) could report success without removing anything while IIS or
an ASP.NET Core application had the cache open. A full purge now replaces the
volume, as it does on Linux, by moving the held file aside, so the empty cache
is in place at once and the web server picks it up within about a second. If an
older web server module or ASP.NET Core package still holds the volume without
allowing the move, the purge reports that instead of reporting success; the
cache keeps serving and its generation is not advanced. Update or recycle that
application, then purge again. A failed full purge also no longer risks
stopping the optimizer.

Fixed: when the browser's renderer crashed during a screenshot or waterfall
capture, the capture endpoints answered 504 Gateway Timeout straight away, as if
the page had timed out. A crashed renderer is now reported as 502 Bad Gateway
(`BAD_GATEWAY`) with a message naming the crashed target; 504 is kept for
captures that really time out.

Fixed: with the nginx module, a compressed (gzip or Brotli) optimized response
served right after the origin confirmed it unchanged (a 304 cache revalidation,
visible as `X-PageSpeed: REVALIDATED`) was sent without its `Content-Encoding`
header, so browsers and other clients received compressed bytes labelled as
plain content. The response now carries the same `Content-Encoding` as a normal
cache hit.

Fixed: the default worker thread count now follows the container's CPU limit.
Before, a container limited with `docker run --cpus=12` (or a Kubernetes CPU
limit) on a large host still started a thread pool sized for the whole host.
The default is now the smallest of the CPUs the worker may run on and the
container's CPU limit, between 2 and 128; an explicit `--num-threads` still
wins.

Fixed: the optimizer worker's recovery for a cache volume that failed to open
deleted the configured cache path, which is not where the volume file lives:
the real file has the cache format and geometry in its name, so the deletion
removed nothing and the retry reopened the same damaged volume. The site then
ran unoptimized until the file was removed by hand, on every restart. The
recovery now removes the real volume files for a damaged volume. For a
permission, symlink or I/O error, or a volume another running process still
holds, nothing is deleted: the reason is logged and the worker starts in
degraded mode. For a held volume, restart the web server so the cache can be
reset.

Fixed: request headers the nginx module adds for conditional revalidation now
carry a lowercase key and hash like every other request header, so later
request processing handles them correctly.
Fixed: on Windows, the client library's notification sender could not reach an
optimizer worker running under a different account than the caller, for example
an IIS application pool identity with the worker under a service account. It
asked for more access to the worker's pipe than the worker grants other
accounts, and the connection failed with access denied. It now asks only for
read and write access. The ASP.NET Core middleware's notification client
had the same problem under an IIS application pool identity and is fixed the
same way.

Added: releases of the host packages now include a software bill of materials (`pagespeed-optimizer-<version>.spdx.json`, SPDX 2.3) and a VEX file (`pagespeed-optimizer-<version>.vex.json`, OpenVEX) that lists known vulnerabilities in bundled components that do not affect these packages, with the reason for each. Both files are listed in `SHA256SUMS`. Each package also has a build provenance attestation and an SBOM attestation, recorded in the public Sigstore transparency log, and `SHA256SUMS` now has a Sigstore signature, `SHA256SUMS.sigstore.json`, next to the existing PGP signature. To check a package, use the `gh attestation verify` and `cosign verify-blob` commands in RELEASING.md. The existing check with `gpg` and `sha256sum` works as before. See RELEASING.md for all verification commands.

Fixed: with the nginx module and proactive image variants turned on
(`PAGESPEED_PROACTIVE_IMAGE_VARIANTS=true` in the container, or the worker flag
`--proactive-image-variants`), browsers could be served the original upload,
unoptimized and in its original format: desktop browsers for images up to 768
pixels wide, whether they accepted WebP, AVIF or only JPEG, and tablet browsers
that accept only JPEG (or the image's own format) for images up to 480 pixels
wide. This started in 2.5.1. The optimizer skipped the desktop and tablet
copies of such an image because they were identical to the copies for a
smaller screen, and since 2.5.1 a browser is served an image for its own
screen size rather than another one. Those copies are now stored too. After the upgrade an affected image is rebuilt the next time a
desktop browser requests it; no purge is needed. Sites without proactive image
variants, the default, were not affected.

Fixed: an optimized script, stylesheet, image or page whose origin sends
neither `ETag` nor `Last-Modified` could be answered `304 Not Modified` after
it changed, when the new optimized version had the same size. Browsers then
kept the old version. Optimized responses now carry a validator derived from
the source content. When no content identity is available, no `ETag` is sent,
so a stale copy can never be confirmed. After the upgrade, clients may
download some optimized resources once more, because their validators change;
resources without any validator are revalidated with a full response until
the optimizer has processed them again.

Fixed: with gzip compression turned off, the optimizer no longer recompresses
and rewrites the stored copy of an image type it cannot optimize (such as an
icon) after the optimizer restarts; the same holds with brotli turned off.

Changed: when a WebP or AVIF image comes out larger than the optimized JPEG (or
other original-format image) of the same size, the optimizer now tries up to
two smaller encodes for WebP, one for AVIF, at the same visual quality target
before falling back to the original format. More browsers that accept WebP or
AVIF get the newer format, and never more bytes than the original-format image
they would otherwise get. The extra work happens only for those images. The
recovery applies when an image is optimized afresh, not to an image whose
original-format copy is already cached, until the cached copy expires or is
purged. `/v1/stats`
(and the Prometheus metrics) now report how many WebP and AVIF images were not
smaller than the original-format image (`image_size_refused`) and how many of
those a smaller encode recovered (`image_budget_rescued`).

Fixed: with the nginx module, a response revalidated with the origin carried
the origin's `ETag`, while a cache hit for the same bytes carried the module's
own, so a browser holding the cached copy got a full response each time the
entry was revalidated. Both now carry the same `ETag`, and the browser gets a
`304 Not Modified`.

Fixed: configuration updates through the API (`PATCH /v1/config`) no longer
pause the worker while the new settings are saved to disk. On a slow or busy
disk, health checks and other requests are now answered without waiting for the
save, and the update still returns only once the change is saved. If saving
fails, for example because the disk is full, the response now carries a
warning: the change stays in force until the next restart. Several rapid
updates are saved together.

Changed: the optimizer worker's log lines and `--version` output, and the nginx
module's load notice, now name the product mod_pagespeed. The version number and
build commit are unchanged.

Fixed: when an origin that was already cached and optimized starts sending
`Vary: Accept` for a URL, the optimized copies stored before the change were
kept and kept being served until a purge. They are now dropped at the next
origin refresh, and the URL is served as the origin sends it.
Fixed: C API: `ps_notify_worker` now reports an invalid-argument error for a
notification that cannot be serialized instead of success. This includes a
scheme other than "http" or "https", which `ps_notify_worker` now rejects up
front exactly like `ps_notify_worker_ex` always did; previously such a call
opened a connection, sent nothing, and returned success. Embedders of the
public C API are affected; the nginx module does not use this entry point and
is not affected.

Changed: the Helm chart 0.3.12 is published with this release; its default
image version is 2.6.0.

## 2.5.2 - 2026-10-21

Security: the bundled libpng is updated to 1.6.58, which fixes memory-safety
issues in PNG decoding, one of them reachable on arm64 when an origin PNG with
a palette is optimized (CVE-2026-33636, CVE-2026-33416, CVE-2026-34757).
**Update recommended.**

Changed: the Helm chart 0.3.11, whose changes are listed under 2.5.1, is
published with this release; its default image version is 2.5.2.

## 2.5.1 - 2026-10-21

Security: the nginx bundled in the container images (`pagespeed-nginx` and
the combined image) is updated to 1.30.6, which fixes two memory-safety issues
in nginx (CVE-2026-15176, CVE-2026-93479). This also carries the earlier
1.30.5 security update (CVE-2026-90439), which the images had not yet picked
up. Update recommended.

Changed: the Helm chart (0.3.11) defaults `podSecurityContext.fsGroup: 918`,
the worker's `pagespeed` uid/gid, so the shared cache volume arrives
group-owned before any container starts, which is what the worker needs
when it runs without its root phase. Where the worker entrypoint still runs its root phase it
re-establishes the same 918:918 ownership, so behaviour there is unchanged.
The chart also stops shipping an nginx ConfigMap nothing read: the nginx
image renders its configuration from a template baked into the image plus
environment variables, and the ConfigMap carried a directive the module no
longer accepts, so it never applied and wiring it in would fail nginx's
config check. Installing 0.3.11 renders one fewer object and adds the fsGroup
field; nothing else changes. 2.5.1 shipped no chart: chart 0.3.11 is
published with 2.5.2, with default image version 2.5.2. Chart repository index updates are now
append-only, so publishing a chart version no longer rewrites the `created`
dates, digests or metadata of the versions already published.

Fixed: installing the nginx or Apache module package before
`pagespeed-optimizer`, or both in one transaction, left the web server's user
out of group `pagespeed`, so the web server could not reach the worker. The
`pagespeed-optimizer` package now adds each existing web-server user
(`www-data`, `nginx`, `apache`) to the group when it installs or upgrades, in
any install order. When it adds a user it says so: restart the web server
once to pick up the new group. Upgrading from 2.5.0 repairs an install that
was affected.

Fixed: in the ASP.NET Core middleware (`WeAmp.PageSpeed.AspNetCore`) on Linux
and macOS, a full cache purge (`POST /v1/cache/purge` with `"scope": "all"`,
the console's purge everything) now takes effect within about a second. The
middleware kept using the cache volume the purge had deleted and went on
answering `X-PageSpeed: HIT` with pre-purge content until the application
restarted. It now notices the worker's volume reset and reopens the cache, as
the nginx module does; responses already being sent from the old volume
complete normally. If the cache cannot be reopened, the middleware logs a
warning and keeps serving the previous volume, pre-purge entries included,
retrying every second until the reopen succeeds (the nginx module serves
uncached instead). On Windows a full purge may still not take effect while the
application is running.

Fixed: a phone whose browser accepts WebP but not AVIF could be served the
full-size desktop image instead of the phone-size one, several times larger.
Image selection now prefers an image at the client's size over one in its
preferred format at another size, so phones get a phone-size image and
desktops a desktop-size one. After the upgrade the change applies to cached
images as soon as they are served again.

Fixed: with `Save-Data: on`, a full-size JPEG could be larger than the one sent
without it, so turning Save-Data on cost more data. The Save-Data JPEG is now
encoded at the Save-Data quality, and the optimizer no longer stores any
Save-Data image that is not smaller than the normal one for the same client.

Fixed: WebP and AVIF images were stored and served even when they were larger
than the optimized JPEG (or other original-format image) of the same size, so
a browser that accepts the newer formats could download several times more
than one that does not. Such a WebP or AVIF image is now discarded and those
browsers get the smaller image.

Fixed: with the nginx module, desktop browsers that accept only JPEG (or
another original format) were served the original upload unoptimized, because
the optimizer never replaced the copy the module stores for them. The optimizer
now builds the optimized image for those browsers too, and keeps the upload as
the reference it rebuilds variants from.

Upgrading: image variants stored by 2.5.0 and earlier, including Save-Data
JPEGs larger than the normal ones and WebP or AVIF images larger than the
JPEG, keep being served until their cache entry is refreshed or purged. Purge
the cache once after upgrading: in the console use purge everything, or send
`POST /v1/cache/purge` with `{"scope": "all"}` to the management API. Variants
are rebuilt as images are requested again.

Added: the GitHub releases of the host packages (`optimizer-v*`) and of the
NuGet packages (`v*`) carry `SHA256SUMS.asc`, a detached signature of
`SHA256SUMS` made with the We-Amp release signing key (fingerprint
`411D EFDB 5713 51D2 B25A EFCC 9C02 B5BD CCE7 5313`), the key that already signs
the module releases. Its public half is `RELEASE-SIGNING-KEY.asc` in this
repository. Releases up to and including 2.5.0 have no signature.

## 2.5.0 - 2026-10-19

Changed: one version number. The host packages move from 1.19.0 to 2.5.0
and the product from 2.4.0 to 2.5.0; from this release on `pagespeed-optimizer`,
the serving-module packages, the container images, the NuGet packages
(`WeAmp.PageSpeed`, `WeAmp.PageSpeed.AspNetCore` and the
`WeAmp.PageSpeed.NativeAssets.*` packages), the Helm chart's application
version and the version header all carry 2.5.0. A package pin, image tag,
NuGet version range or header match on `1.` needs updating before the
upgrade. The C API, the configuration and the module-to-worker handshake are
unchanged; your configuration carries over as it is.

Security: disk cache: damaged or stale cache contents could be served, and a
damaged cache file could terminate the process. Affected: the optimizer worker,
the nginx module and the `WeAmp.PageSpeed.NativeAssets.*` NuGet packages, up to
and including 2.4.0. Update recommended.

Security: specially crafted GIF, PNG, WebP or JPEG images could make the
optimizer worker exit or consume unbounded memory. Oversized and malformed
images are now rejected up front and a failed conversion keeps the original
image. Affected: the optimizer worker and the `WeAmp.PageSpeed.NativeAssets.*`
NuGet packages up to and including 2.4.0. Update recommended.

Security: crafted JavaScript or HTML handled by the optimizer worker could end a
script block early or produce malformed attribute output. The JavaScript and
HTML parsing kernels are now synced from the module repository and carry its
fixes. Affected: the optimizer worker and the `WeAmp.PageSpeed.NativeAssets.*`
NuGet packages up to and including 2.4.0. Update recommended.

Changed: the disk cache moves to on-disk format v9 of the Cyclone cache library
in the optimizer worker, the nginx module and the `WeAmp.PageSpeed.NativeAssets.*`
NuGet packages. The cache starts cold on the first start after the upgrade: it
opens a new file and the previous file stays on disk until you delete it. The
optimizer's cache directory generation moves from 2 to 3: the default cache
directory is now `/var/cache/pagespeed-optimizer/v3` (2.4.0 used `.../v2`), and
a web-server configuration that names `.../v2/cache` explicitly must be changed
to `.../v3/cache`; a module and worker on different generations refuse to
attach and say so in the log. During a rolling restart the old and new versions
use separate files, so disk use temporarily doubles and the hit rate stays low
until every process runs the new version. Prefer an off-peak window for the
upgrade.

Security, known issue: the ASP.NET Core middleware (`WeAmp.PageSpeed.AspNetCore`)
serves its web console at `/console/` and proxies the worker API (`/v1/health`,
`/v1/ws`, `/v1/cache`, `/v1/stats`, `/v1/capture`, `/v1/config`) from your
site's root, in every environment, with no authentication, so anyone who can
reach the site can read and change the live optimizer configuration and purge
the cache. Affected: 2.0.13 and later, including this release; 2.0.4 through
2.0.12 served the console and a smaller set of proxied paths, also without
authentication. Set `PageSpeed:Console:Enabled` to `false` in production
(recommended), or put your own authentication in front of the console path and
those six `/v1/*` paths, immediately before `UsePageSpeed()`. A configuration
changed through the open console is saved to `pagespeed.json` in the directory
of `Cache.VolumePath` and stays in force after either fix, as do the variants
built under it: stop the app, delete `pagespeed.json` and the cache volume
files (`volume*` for the default `volume.dat`) in that directory, and start it
again. `Worker.ApiPort` `0` does not disable the worker API: it picks a free
loopback port, and the console proxy reaches it either way. The production
guidance in the documentation shows how to check your own site from outside.

Changed: the nginx module now also caches responses that carry static policy
and resource headers, and replays them on cache hits: HTTP Strict Transport
Security, the frame and XSS protection headers, the reporting policy headers,
`Link`, static CORS headers, `Content-Language`, `Content-Disposition`,
`Alt-Svc`, `Allow`, `X-Powered-By` and `X-Robots-Tag`. A `Link` header that
carries a nonce is never cached. A header whose value changes per request, such
as a request id or `Set-Cookie`, still passes the response through uncached,
and the error-log notice still names the header. A `Link` preload the origin
sent is emitted once on a cache hit, even when the module adds its own preload
hints.

## 2.4.0 — 2026-10-14

This release is a security and reliability update for the nginx module in
the container images and Helm chart: cache hits now carry the origin's
security and CORS headers, including `Content-Security-Policy`. That module
also stops stale serves of responses the origin marked `must-revalidate`,
`proxy-revalidate` or `s-maxage`, and serves the full stored response, not a
bare `304`, to a client that sent no conditional request after the origin
confirms a stale copy. Update recommended; see Changed below before
upgrading.

Fixed: when the origin confirms a stale cached response with a 304 that makes
it no longer cacheable (for example a `Vary: *` line), nginx now answers a
client that sent no conditional request with a normal `200` and the full body,
once, and then drops the cached copy. Previously such a client could receive a
bodyless `304 Not Modified` it had not asked for. A client whose own
`If-None-Match` matches still receives a `304`.

Fixed: nginx now serves a stale cached response that the origin confirms is
still current (a 304 to the module's own revalidation request) to a client
that sent no conditional request as a normal `200` with the full body, as RFC
9111 section 4.3.4 requires. Previously such a client could receive a bodyless
`304 Not Modified` it had not asked for. A client whose own `If-None-Match`
matches the response's ETag still receives a `304`. Separately, a stale
response served because the origin returned a 5xx error now carries the
status line `HTTP/1.1 200 OK`; it used to carry the origin's error status line
together with the cached body.

Fixed: responses served from the nginx cache now carry the
`Content-Security-Policy`, `Access-Control-Allow-Origin`,
`X-Content-Type-Options`, `Referrer-Policy`, `Cross-Origin-*`,
`Permissions-Policy` and `Vary` headers the origin sent with them. This holds
for fresh cache hits, for stale copies served while a refresh is in flight
or while the origin returns an error, and for copies revalidated with the
origin. Previously these headers were missing on cache hits. Responses
cached by an earlier release regain the headers as each cached URL next
expires: at that point the module fetches the URL from the origin in full
once instead of revalidating it, so expect one full origin fetch per cached
URL in the first cache lifetime after upgrading. A re-recorded URL gets a
new validator, so clients miss one conditional request for it (they receive
the full response once instead of a 304). Responses the origin marks
`no-cache` keep being revalidated and regain the headers when their content
changes. To restore the headers on every cached URL at once, purge the cache
after upgrading. If you added any of these headers on the nginx server with
`add_header` to work around them missing on cache hits, remove that
workaround, or clients will receive them twice. When the stored header lines
of a cached URL cannot be read, the request is fetched from the origin and
the lines are stored again.

Fixed: nginx no longer serves a stale cached response whose origin sent
`must-revalidate`, `proxy-revalidate` or `s-maxage` while a refresh is in
flight or when the origin returns an error; those requests go to the origin
instead (RFC 9111 section 5.2.2). Sites that relied on stale serves of such
responses will see a few more origin fetches around expiry.

Changed: the nginx module no longer caches a response whose headers a cache
hit could not reproduce. A response that carries a header outside the set a
cached copy can carry (for example `X-Powered-By`, `X-Frame-Options` or a
custom `X-` header) is now passed through from the origin on every request
instead of being cached without that header. Responses whose
`Content-Security-Policy` contains a per-response nonce are never cached.
Responses that carry only `Content-Security-Policy`,
`Access-Control-Allow-Origin`, `X-Content-Type-Options`, `Referrer-Policy`,
`Cross-Origin-*`, `Permissions-Policy` and `Vary` beside the usual caching
headers are cached as before, and the module now stores those header lines
with the cached copy (see the next entry). To keep caching a
response that carries another header, remove it with `proxy_hide_header`,
or set it on the nginx server with `add_header`, which nginx applies to
cache hits as well. Six new counters on `/v1/metrics` show the effect:
`pagespeed_headers_sidecar_fall_through_total` (responses not cached because
of such a header), `pagespeed_headers_sidecar_never_optimized_total`
(nonce-bearing policies), `pagespeed_headers_sidecar_stored_total` (header
blocks stored with a cached copy), `pagespeed_headers_sidecar_write_failed_total`,
`pagespeed_headers_sidecar_replayed_total` (cache hits that sent stored
header lines) and `pagespeed_headers_sidecar_missing_total` (requests
fetched from the origin because the stored lines could not be read). The
serve statistics file changes format and is recreated once on upgrade, so
these and the other serve counters start from zero. Upgrade the nginx
module and the optimizer together: an upgraded module does not open the
statistics file of an optimizer that has not been upgraded yet, and records
no serve statistics (caching and serving are unaffected) until the optimizer
is upgraded too; an older module keeps writing to the replaced file until
nginx is reloaded.

Fixed: when the optimizer worker improves HTML served through the nginx
module in the container images and Helm chart, it now also honours a
`Content-Security-Policy` the origin sent as a response header, not only one
in a `<meta>` tag. An inline element is added only when every policy present
allows it. Pages recorded without stored header lines behave as before.

Fixed: the optimizer worker's deb and rpm packages no longer repeat the
cache notices on every configure once they no longer apply. The notice about
the old `v1` cache path now appears only while a loaded web-server
configuration file still names that path, and the notice about a
cold-started cache only while the worker has not yet written a `v2` cache or
the configuration still names a path from before 2.1. Each notice is one
line, so apt and dnf no longer cut it off, and it names the directive to
check: `pagespeed DaemonVolumePath` on nginx, `ModPagespeedDaemonVolumePath`
on Apache.

## 2.3.0 — 2026-10-12

This release fixes stale copies of CSS, JavaScript and image files after
they changed on the origin; updating is recommended for every installation.
Also new: a free edge-SEO rule pack template for the `rule_packs` filter of
mod_pagespeed 1.18.0. With module 1.18.0 on Apache, nginx and IIS the
optimizer no longer serves HTML; see Changed below.

Fixed: after a file changed on the origin, mod_pagespeed could keep sending
the previous version of a CSS, JavaScript or image file until the old copy's
cache lifetime ran out. For CSS and JavaScript every client was affected. For
images, the converted WebP and AVIF copies could stay stale for every client
that accepts them, and with `DaemonServeStoredEncodings on` so could the gzip
and brotli copies, while other clients already got the new version. The
optimizer now replaces its stored copies as soon as the web server has
recorded the new version. If you have been resetting the optimizer's cache
after each deploy to work around this, that is no longer needed.

Fixed: with `gzip_level` or `brotli_level` set to 0, the optimizer never
learned whether a CSS, JavaScript or unsupported-image file had really
changed. After the origin changed, each re-record of the file made it purge
and rebuild its stored copies, at most once per URL every 10 seconds, and
clients received unoptimized bytes until the rebuild finished. The optimizer
now tracks the file whenever the encodings that are turned on have been
stored, so a file whose bytes did not change is simply refreshed instead of
rebuilt.

Fixed: the JavaScript minifier now handles a comment between the `*` of an
object or class generator method and its name. Such scripts were previously
left unminified when the method was named `await` or `yield`; they are now
minified like the same code without the comment, and the output no longer
differs between passes.

Fixed: the Debian package no longer aborts configuration when
`systemctl daemon-reload` fails during install or upgrade; the RPM scriptlet
is guarded the same way for consistency.

Added: a free edge-SEO rule pack template, `packs/edge-seo/pack.example.json`,
with a README, for the `rule_packs` filter of mod_pagespeed 1.18.0 and later.
It lists one placeholder host in report mode and one rule per kind
(canonical, title, description, hreflang, JSON-LD); replace the example
values with your own. It is not signed.

Added: the worker's `--help` output now lists `--agent-render-allow-hosts`
with its default and meaning. The flag itself is unchanged.

Changed: with mod_pagespeed 1.18.0 on Apache, nginx and IIS the optimizer no
longer serves HTML. Those modules rewrite every HTML response themselves, so
the optimizer's own HTML improvements (such as critical CSS and LCP hints)
are not applied there. CSS, JavaScript and images are served by the
optimizer as before.

Changed: the bundled crossbeam-epoch library is updated to 0.9.20
(RUSTSEC-2026-0204), so dependency scanners no longer report it.

Changed: the packaged systemd unit describes the service as the "PageSpeed
Optimizer Worker" (what `systemctl status` shows) and the README calls the
optimizer process the worker throughout. Names that keep the word daemon for
compatibility (the `pagespeed_daemon.conf` file, CLI flags, API paths and
metric names) are unchanged.

## 2.2.0 — 2026-10-06

Update recommended: three security fixes, a fix for optimized copies lost
from a shared cache, a new on-disk cache format (the cache starts empty
once), and more accurate critical CSS. The security fixes cover the
management API and, on Windows, a local privilege escalation; each entry
below names the affected versions. Also new: `GET /v1/logs`, serve
statistics per host and per encoding, a Windows service mode for the
optimizer, and an nginx check that the module and the optimizer use the same
cache format.

Fixed: the container health checks in the Docker Compose file and the Helm
chart now wait up to 4 seconds for the optimizer's answer, inside their 5
second timeout. Until now they gave up after half a second whatever the
timeout said, so an optimizer that was busy for longer than that was reported
unhealthy: under Kubernetes the pod left the Service after three such checks
and was restarted after six. The Helm chart's startup, readiness and liveness
probes (chart 0.3.6) and the Compose healthcheck all changed the same way
(`socat -u -T 4 UNIX-CONNECT:<health socket> -`). If you copied the old probe
into your own manifests, replace it: a probe of the form
`echo '' | socat - UNIX-CONNECT:...` has the half-second limit.

Fixed: the optimizer no longer exits when a client closes its connection
before the reply has been written; only that one connection is closed. On
Linux the optimizer stopped, so the container restarted and the work in
progress was lost; in the combined image the web server in the same
container stopped with it, so the site was briefly unavailable. Affected:
every 2.0 and 2.1 release on Linux whenever the optimizer is not the first
process of its container — the combined image (2.0.22 and later), a
container started with `--init`, a pod or Compose project that shares the
process namespace, or a wrapper script that does not `exec` it — or, outside
a container, whenever it is not run by the packaged systemd service (for
example started by hand or by another supervisor). The packaged systemd
service and the worker image started as the container's own first process
were not affected.

Fixed: when a web server recorded a URL's original at the same moment the
optimizer wrote the optimized copy of that URL, the optimized copy could be
dropped from the cache without any error, and the URL was then served
unoptimized. The bundled cache library now notices that another process
changed the entry between a write's two steps and redoes the write. This
fix does not itself change the cache's on-disk format (the format change in
this release is described below), and nothing needs to be configured. Every
process
that shares the cache needs the same library version to be protected: a
process still on the older library can drop a copy the same way, so update
the optimizer and the web server module together.

Changed: the bundled cache library no longer starts a background monitor
thread and an idle worker thread for every open cache; they never had work
to do. It also closes a moment, right after an entry was recorded again,
in which the in-memory tier could briefly serve the entry's previous
version, and a process that exits while a cache is still open no longer
risks an abnormal termination on exit.

Fixed: a full purge of the optimizer's cache (`purge-all`) that ran while
other requests were still reading from or writing to the cache could crash
the optimizer. Usually nothing visible happened; rarely the optimizer
stopped and was restarted by its service manager or container runtime,
losing the work in progress. The bundled cache library now lets a purge
finish safely around reads and writes that are still in flight: a write
that comes too late is dropped and the content is optimized again on a
later request. A purge can now take a little longer while a write is being
completed, normally not noticeably. No damage to cache files is known; an
entry damaged this way would be rejected when it is read. Affects every 2.0
and 2.1 release.

Changed: the bundled cache library is updated for mod_pagespeed 1.1, which
shares the cache with this optimizer. Its web server workers could hang
right after a restart and keep their slot; this product was not affected,
because no process here forks while it keeps a cache open for the new
process to use. The update also fixes a crash at exit for programs that hash
cache keys with OpenSSL; neither product's builds do. One effect here: when
the optimizer starts a helper process (the browser, or a short check at
start-up) it may wait for a cache background task that is running at that
moment, normally for microseconds and at most for one flush of the cache
file to disk. The library update does not change the cache's on-disk format,
the optimizer and web server modules on the previous and the new library
version can share a cache, and nothing needs to be configured.

Fixed: a stylesheet or script whose optimized copy went missing from the
cache while its compressed copies stayed was served unoptimized until it
was purged. The optimizer now notices on the next notification for the URL
and processes it again, which writes the copy back, at most once per URL
and client class (viewport, pixel density, Save-Data) per 10 seconds. The
re-processing is counted when it starts: as
`notifications.missing_copy_healed` in GET /v1/stats, as
`pagespeed_notifications_missing_copy_healed_total` in GET /v1/metrics, and
as `missing_copy_healed` in the management `STATS` line. Content that is
served unoptimized on purpose (already minimal, not parseable, pinned by an
integrity attribute) is not affected. The rule covers a copy the running
optimizer wrote itself since it last judged the URL; a copy it found
already in place (after a restart, or when the URL is requested by another
client class) and that goes missing later is still restored only when the
URL's stored original expires and is recorded again.

Changed: the help text of
`pagespeed_notifications_dedup_heal_rate_limited_total` in GET /v1/metrics
now says that the series counts notifications dropped after either kind of
heal, and when the table tracking recent heals is full; the series also
moves for the new missing-copy heal.

Changed: the help text of the per-host serve-savings series in GET
/v1/metrics now states the host-name rule their `host` label values
follow; the values and the series are unchanged.

Added: the C API gains `ps_serve_stats_record_hit_host`, which records a
cache serve exactly like `ps_serve_stats_record_hit` and attributes it to
the host the front end served the response for. Serves recorded without a
host are attributed to "other". The shared serve-statistics file moves to a
new layout version, for this and for the split by encoding described below:
its counters — including the serve savings the admin console shows — restart
at zero once, when an updated worker first starts, and a front end or worker
built against the previous layout stops recording into it until it is
updated too.

Added: GET /v1/stats reports serve savings per host
(`serve_savings_by_host`): optimized HITs, original and served bytes for up
to 32 hosts, drawn from the first 64 distinct hosts seen since the optimizer
started and ordered by HITs, and everything else — the remaining hosts and
HITs a front end recorded without a host — under `other`. GET /v1/metrics
carries the same numbers with a `host` label.

Added: GET /v1/stats now reports how many entries of each type the
optimizer judged already optimal — no smaller variant could be produced —
with their original sizes, so a resource that serves at its original size
because it was already minimal shows up as exactly that instead of as zero
savings. The document also states when the worker process started and how
long it has been up, so one read answers "since when" for every counter in
it.

Added: GET /v1/stats now reports each content type's cache serves split by
the transfer encoding actually served (identity, gzip or brotli), next to
the totals it already reported. A serving front end that never serves the
stored compressed variants becomes visible as an all-identity row instead
of an unexplained saving. The shared counter file this comes from changes
layout with it; the one-time counter restart is described in the C API entry
above.

Fixed: the post-install scripts of the Linux packages no longer warn
about outdated optimizer paths in backup or leftover web-server
configuration files the web server does not load, such as a `.bak` copy
under Apache's `conf-available/`. The update notice now fires only when
a file the server actually loads still references the old paths.

Changed: repeated authentication timeouts on the management API are now
logged at most once a minute. The bundled console stops reconnecting to a
stream the server refused for a missing token, until a token is set.

Security: a request to the management API could stop the optimizer.
Affected: versions 2.0.0 through 2.1.0, and the optimizer packages through
1.16.0, when the management API is enabled. Update recommended.

Fixed: the live log stream (`/v1/ws/logs`) no longer loses lines without
saying so. When more than 64 lines arrived within one batch interval (100 ms),
a connected client received the first 64 and the rest never reached it, and
nothing on the stream showed that; long lines ran into a second limit of 64
KiB per interval. The stream now sends every line the optimizer still holds
(its most recent 2000), in order, as fast as the client reads them. A client
only misses lines that left that buffer before they could be sent: it reads
too slowly, or more than 2000 lines arrived at once. It then receives an
`overflow` message in their place with the number of lines missed
(`dropped_count`) and their sequence numbers (`first_seq`, `last_seq`). The
`log` and `snapshot` messages are unchanged. `GET /v1/logs` was not affected.
Log lines also cost the optimizer less while stream clients are connected:
each line is prepared once for all of them, when it is sent, instead of twice
per client.

Added: `GET /v1/logs?since=<seq>&limit=<n>` reads the optimizer's recent log
over plain HTTP, for clients that cannot hold a WebSocket open. Each page
holds at most 500 entries and 512 KiB, oldest first after `since` or the
newest without it; `next_since` is the cursor for the next read, `more` says
another page is waiting, `gap` says entries were dropped between reads,
`shed_total` counts entries the optimizer could not keep, and `stream_id`
changes when the optimizer restarts. Entries are numbered from 1, so
`since=0` reads from the beginning of the log.

Changed: an optimizer log message carries at most 4 KiB of text; a longer
message is cut on a character boundary and ends in "…[truncated N bytes]".
Log entries on the live log stream carry a `seq` number that starts at 1
and increases by one per entry while the process runs.

Security: with `--api-read-open`, more data could be read without the API
token than intended. Read-open now opens exactly the documented read
endpoints and the `stats`/`events` streams, and nothing else. Connection
limits for clients that have not authenticated are tightened. A read-only
console or script without a token no longer reads the optimizer log; give
such clients the token. The unix socket and `--api-no-auth` are unchanged.
Affected: versions 2.0.0 through 2.1.0, and the optimizer packages through
1.16.0, when `--api-read-open` is set. Update recommended.

Changed: browser analysis now reports a phone's or a tablet's User-Agent on
those viewports. Until now every analysis render, and the capture endpoint,
reported the headless desktop browser's User-Agent on every viewport, so a
site that adapts to the User-Agent (server-side, or in a page script reading
`navigator.userAgent` or client hints) was analysed in its desktop variant
for phone and tablet visitors too. The phone viewport (375 px) now sends
Chrome on an Android phone (`... Android 10; K ... Mobile Safari/537.36`,
client hints `mobile: true`, platform `Android`) and the tablet viewport (768
px) Chrome on an Android tablet (the same without `Mobile`, client hint
`mobile: false`), with `navigator.platform` `Linux armv81`: the strings the
front end classifies as the phone and the tablet class, so the variant a
render analyses is the one that class is served. The tablet is an Android
tablet rather than an iPad because iPadOS Safari sends a desktop User-Agent,
which the front end serves the desktop variant. The desktop viewport (1440 px)
is unchanged and keeps the browser's own User-Agent. The page analysis,
script coverage and font scan renders, and the CSS coverage and deferral
validation renders, now also write the page into a fresh blank window
created after the device emulation: `'ontouchstart' in window` is now true on
the phone and tablet viewports there, as `matchMedia` and
`navigator.maxTouchPoints` already were. In Chromium's `--headless=new` mode
(how the worker image runs its Chromium) the page analysis's
largest-contentful-paint and layout-shift observers now run as well; they
never ran in that mode before, so, now that page analysis reads the page
(the next entry), it reports the page's LCP element there too, its
first-paint time changes, and on the desktop viewport it reports the page's
layout shifts (on the phone and tablet viewports Chromium's mobile emulation
marks every shift as following user input, so their layout-shift score stays
0). The LCP
element is stored in the profile but decides nothing; the other two are not
stored. The fresh window also roughly halves the desktop renders (from about 2.05 s to
1.06 s in page analysis, the font scan and the validation render, measured
on Chromium 145); it costs about 13 ms per render with `--headless=new` and
under 1 ms with chrome-headless-shell. `navigator.userAgentData` exists only
in a secure context, so page scripts in those renders see the User-Agent
string and platform but no client hints; the capture endpoint, which loads
the page from its URL, sends them.
The async-CSS probe sends the same User-Agents from the same setting. Every
phone and tablet validation record made before this change stops matching
once and the page is validated again, through the same rate-limited path as
other revalidations; desktop records are not affected.

Fixed: browser analysis now reads the page it renders. Two bugs made several
analysis passes read nothing, or wait out their timeout, on every page. First,
page analysis collected its results as soon as Chromium reported the analysis
tab idle, and Chromium reports the blank tab the page is written into as idle
before the page is written, so it read an empty blank document: it returned
no images, no above-the-fold elements and no largest-contentful-paint element,
so the stored profile's measured fold and image dimensions were always empty
and the critical CSS was derived from the extractor's own estimate of the
fold. It now collects once the written page has settled: at the page's
network idle, or 2 seconds after the page's load event when the network never
goes idle (a page that polls or sends beacons at least every half second),
whichever comes first. That takes about 0.6 s on the phone and tablet
viewports and 2 s on the desktop one (measured on Chromium 145) instead of
returning at once. The font glyph scan had the same defect and the same fix;
the worker does not run it today. Second, every analysis render blocks the
requests it does not serve itself, but asked Chromium to do so with a
parameter name Chromium rejects, so a blocked request was never answered: the
page never finished loading, and a script blocked that way stopped the page
from being parsed any further. The deferral-validation render, which waits
for the page to finish loading, ran into its 60 second timeout on any page
with an image or another subresource at an absolute URL, so such pages were
never validated and their stylesheets stayed render-blocking. Script
coverage stopped at the first blocked synchronous script, so the scripts
after it got no verdict; they now get one, and a script found safe to defer
is now deferred on the served page like any other. Blocked requests now fail
at once, as intended, and a refusal from Chromium is logged as a warning
instead of being dropped. Existing profiles and validation records stay in
use until they are analysed again: each was derived, and validated, against
the fold of its own analysis.

Changed: browser analysis now sees phones and tablets as touch devices. The
analysis renders for the phone (375 px) and tablet (768 px) viewports already
laid pages out as mobile devices, but emulated no touch screen, so in those
renders `@media (hover: hover)` and `(pointer: fine)` rules applied and
`(hover: none)` and `(pointer: coarse)` rules did not, the reverse of a phone
or tablet visitor's browser: a rule that shows a control only on a touch
screen was never in the phone's critical CSS, and the deferral check could
confirm a phone's fold in a state no phone shows. The CSS coverage render,
page analysis, the deferral-validation render, script coverage, the font glyph
scan and the capture endpoint now emulate a touch screen with five touch
points on both viewports, from the one setting the async-CSS probe reads as
well, so `(hover: none)`, `(pointer: coarse)`, `(any-hover: none)` and
`(any-pointer: coarse)` match in every render and `navigator.maxTouchPoints`
is 5 (and, since the User-Agent change above, `'ontouchstart' in window` is
true in every render). The desktop viewport (1440 px) keeps `hover: hover`,
`pointer: fine` and no touch points. The critical CSS for
phones and tablets follows: it now keeps `(hover: none)` / `(pointer: coarse)`
blocks (and their `any-` forms) that match an element near the top of the
page and leaves out `(hover: hover)` / `(pointer: fine)` blocks, which those
visitors never match, so on pages built with Tailwind CSS v4 the phone and
tablet blocks no longer carry the `hover:` variant blocks; a bar fixed to the
screen only under `(hover: none)` now counts as on a phone's fold. The desktop
critical CSS keeps both kinds, as before: a desktop User-Agent can be an
iPad's (iPadOS Safari sends a desktop User-Agent) or a touch laptop's, and a
rule it does not match costs nothing in the desktop render. A block placed
after the page's stylesheets (a page using cascade layers whose order cannot
be proven) keeps both kinds for every device, as it keeps every `@media`
block any window could match. Every phone and tablet validation record made
before this change stops matching once, so a validated page keeps its phone
and tablet stylesheet render-blocking until the page it was validated on is
analysed again, which the worker queues right away and rate-limits as for
other revalidations. Desktop records are not affected.

Fixed: on a page with a `<base href>`, the stylesheet bytes the critical-CSS
work reads were fetched from the wrong place. The combined stylesheet the
critical block is derived from and confirmed against, and the copy of the
page the analysis browser renders, resolved each `<link rel="stylesheet">`
against the page's own directory instead of the `<base>`: under `<base
href="/sub/">` a link to `a.css` read `/a.css` instead of `/sub/a.css`, and
under a `<base>` on another host (for example a CDN) a link to
`/css/site.css` was read from the page's host, where it is not, so the sheet
counted as missing, the page was marked for revalidation on every request and
its stylesheet never deferred. Both now resolve the link exactly as the
browser does, the same way the scanner already matched sheets, and the
preload hints and SRI pins for those links follow the same rule. A
same-host `<base>` with an explicit default port (`:443` on https) is still
the page's own host. One shape without a `<base href>` changes as well: a
stylesheet link with a protocol-relative `href` such as
`//cdn.example.com/c.css` was looked up under a key the cache never holds, so
it always counted as missing and the page was marked for revalidation on
every request; it is now read as that host's `/c.css` (and
`//example.com/d.css` as the page's own `/d.css`), which ends that loop. No
stored validation record is affected by either change: such pages could not
be validated while their sheet counted as missing. Pages without a `<base
href>` and without protocol-relative stylesheet links, or with a `<base>` on
the page's own host and directory, are unaffected.

Fixed: the CSS minifier deleted an empty statement inside a parenthesized or
bracketed group in a declaration value: `a{--x:(a;;b)}` was served as
`a{--x:(a;b)}`, and `[a;;b]` or `f(a;;b)` lost a `;` the same way. A custom
property stores its value as written, and `var()` and `getPropertyValue()`
read it back verbatim, so the page saw a different value than the author
wrote. The minifier's declaration splitter ended a declaration at every `;`,
while CSS Syntax 3 ends one only at a `;` outside parentheses and brackets;
the splitter now tracks that depth, as the trailing-semicolon trim already
did. The same scan also opened a rule block on a `{` inside an unclosed
parenthesis or bracket (the shape the CSS fuzz lane found; browsers apply
nothing after such a parenthesis, so that face changed no page) and now
passes such text through unchanged; the block matcher likewise no longer
closes a rule at a `}` inside an unclosed bracket. Ordinary empty statements between declarations
(`a{b:c;;d:e}`) are still removed.

Changed: a page whose hero image is loaded by script gets no image hint. The
common lazy-loading shape puts an `<img data-src="hero.jpg" class="lazy">`
without a `src` in the hero container, followed by a `<noscript>` copy of it.
Now that the `<noscript>` copy is no longer the candidate (see the
`<noscript>` image entry below), the next image on the page, which is often
below the fold, would otherwise take the preload link, the Early Hint and the
`fetchpriority="high"`. The optimizer recognises this shape and emits no
image hint for such a page: nothing in the markup says which bytes the
loader will fetch, and a wrong high-priority hint costs more than none. In plain words, what changes:
a hero container (a `<header>`, `<main>`, `<section>` or `<article>`, or an
element with a hero-like class) whose only image is such a placeholder with
its `<noscript>` copy gets no image hint, and neither does any image in a
container that was already open at that point, for example everything else
inside the `<main>` that wraps the hero. A later sibling section with an
ordinary hero image does get hinted, as before, so a lazy-loaded logo in the
`<header>` does not silence the real hero below it; this includes a content
`<section>` or `<article>` further down the page, whose image is hinted as it
was before. A lazy placeholder outside
a hero container, or one without the `<noscript>` copy, or a page whose first
image is simply later in the document, is handled as before. The
`fetchpriority="high"` given to the first image when no candidate is found no
longer goes to a placeholder without a source (an image with a `srcset`, or
inside a `<picture>` with a `<source srcset>`, has one), and such a
placeholder among the first three body images is left as the author wrote it.
What counts as the placeholder: an `<img>` with a lazy data attribute or a
lazy-loader class and no usable `src` (absent, empty or `data:`); one with a
lazy data attribute whose `src` is a stand-in file
(`<img src="/blank.gif" data-src="/hero.jpg">`, with a name such as blank,
placeholder, pixel, spacer, 1x1, transparent, loading or lazy); and, inside a
hero container, one with a lazy data attribute and any other real `src` (a
low-quality preview) when its `<noscript>` copy names a different image (the
same image spelled as an absolute URL does not count as different). Without
such a copy, or with a lazy class alone, an image with a real `src` is
handled as before. In every case the copy has to be a visible image: a
tracking pixel's `<noscript>` fallback or a hidden image in the same
container is not the copy of the hero, so such a page keeps its hero hint.
A small icon inside the hero container (declared width x height under
10,000 px², for example a 48x48 call-to-action icon) does not become the
hint for a hero loaded by script either: such a page gets no image hint, as
a hero without the icon does.

Fixed: the inlined critical CSS block no longer carries a fragment of an
at-rule whose prelude has a `;` inside parentheses (`@supports (a;b) { … }`,
or an anonymous layer written `@l\61yer (a;b) { … }` inside an `@media`
block copied whole). The optimizer read the `;` as the end of a statement and
emitted the rest (`b) { … }`) as a rule of its own; browsers discard that
fragment, so this only removes bytes from the block.

Fixed: critical CSS no longer drops rules whose selectors contain a space or
a `>`, `+` or `~` inside square brackets or parentheses, such as
`li:nth-child(2n+1)`, `input[type=text i]`, `.note:not(.a > .b)` or
`[class~=active]`. The optimizer split such selectors in the middle and could
then not match them to the page, so the elements at the top of the page lost
those styles until the stylesheet loaded. Rules that style the children of an
element, such as Tailwind CSS v4's `space-y-*` and `divide-y` spacing
utilities, are now kept when that element is near the top of the page. Rules
scoped to a class or id that appears nowhere on the page, such as Tailwind
Typography's `.prose` rules on a page without an article, or Bootstrap's
`.input-group` and `.dropup` rules on a page without those components, are
left out, which makes the critical CSS smaller on most pages. Classes that
scripts commonly add to the page's root element before it is shown (`dark`,
`light`, `js`, and any class on `html`, `body` or `:root`) do not count as
missing.

Changed: browser analysis now renders the tablet viewport (768 px wide) as a
mobile device, as tablets in portrait lay out pages, instead of as a desktop
window. The CSS coverage render, page analysis, the deferral-validation render
and the other analysis renders all take this from one setting, which the
async-CSS probe reads as well. On a page whose content is wider than 768 px at
that size, tablets keep the page at device width but let the overflowing
content widen the layout viewport, which fixed-position elements follow; the
analysis now sees that layout. Every
tablet validation record made before this change stops matching once, so a
validated page keeps its tablet stylesheet render-blocking until the page it
was validated on is analysed again, which the worker queues right away and
rate-limits as for other revalidations. Phone and desktop records are not
affected.

Fixed: a backslash-escaped quote in a selector no longer hides the rest of
the stylesheet from the critical CSS. Tailwind CSS v4 writes a `'` in a class
name as `\'`; shadcn/ui's Button uses such a class
(`[&_svg:not([class*='size-'])]:size-4`). The optimizer read that quote as the
start of a text string that never ended, so every rule after it was skipped:
the critical CSS of such a page could lose most of the rules for the top of
the page, and the page would flash unstyled while its stylesheet loaded. The
optimizer now reads backslash escapes as CSS defines them, also for escaped
braces, commas and combinators in class names, and ends a string that is
missing its closing quote at the end of the line, as browsers do. The same fix
applies where browser analysis reads the CSS a page used and where unused CSS
is removed. An unquoted `url(...)` containing a quote no longer starts a text
string either. Pages whose stylesheets escape a quote, a brace or a comma
outside a string are validated again once, instead of keeping their
stylesheet render-blocking until their browser profile expires (24 hours by
default): the earlier validation of such a page was made against critical CSS
that missed most of its rules. Other pages keep their validation.

Fixed: on phones and tablets, the page no longer shifts sideways while its
deferred stylesheet loads because of an image, video or icon far below the
fold. An image without a width, a YouTube embed with `width="560"`, or an
inline `<svg>` without a width (300 px by default) can be wider than a phone
screen until the stylesheet shrinks it. The inlined critical CSS only carried
rules for elements near the top of the page, so before the full stylesheet
arrived such an element further down could make the page wider than the
screen. A phone browser then widens the page's layout to fit it, which moves
the whole visible area, including floating buttons, partly off-screen. For
phones and tablets, the rules that apply to these elements (`<img>`,
`<iframe>`, `<video>`, `<canvas>`, `<embed>`, `<object>`, `<audio controls>`
and `<svg>`, unless the markup gives them a width of at most 320 px) are now
part of the critical CSS wherever the elements are on the page. They add at
most 8 KiB, and never enough to push the critical CSS past the size limits
above which it is not inlined at all. The desktop critical CSS is unchanged.
Existing validations of deferred stylesheets are kept rather than redone: the
added rules only size elements as the full stylesheet already does once it
loads, and redoing them would validate nearly every page with an image
again.

Fixed: browser analysis now measures the page the way a browser with
JavaScript sees it, so content inside `<noscript>` no longer counts as part of
the fold. The CSS coverage render and the render that validates stylesheet
deferral keep running with JavaScript turned off (part of the defense against
server-side request forgery, and it keeps renders repeatable), and a browser
with JavaScript off displays `<noscript>` content and applies its CSS. A
"please enable JavaScript" banner at the top of the page therefore took the
top of the fold in those two renders, and pushed the content that browsers with
JavaScript show there out of view. The optimizer now removes the `<noscript>`
elements, with everything inside them, from the documents those two renders
load, reading the page the way a browser with JavaScript reads it (including
inline SVG and MathML, comments and scripts). The renders that run JavaScript
get the page unchanged. If the optimizer cannot be sure where a `<noscript>`
ends (for example one that is never closed), it does not render the result: it
skips the coverage render and does not validate the page, so the stylesheet
stays render-blocking. A check guards the removal against the optimizer's own
HTML scanner, an independent reading of the same page: `<body>` and the 200
elements after it must be the same elements in the same order, and across the
whole page the removal is refused when two elements in a row, or more than
three in all, are missing or read as other elements. The removal follows the
browser's rules for misnested markup (end tags across open elements, a
paragraph closed by a block element, an `<a>`, `<nobr>`, `<button>` or
`<form>` inside an open one, inline SVG and MathML, and the `<svg>` holding a
`<template>` that streaming React and Next.js pages emit). Deferral
validation is also refused when a `<noscript>` and an HTML comment overlap in
a way that the optimizer's serving path and a browser read differently, since
the critical CSS block could then be placed somewhere else in the validated
page than in the served one; the placement that validation replays reads HTML
comments exactly as the serving path does. The validation render is also
refused when the full
page renders as a single colour, since a blank page compares equal to any
other blank page. The critical CSS extractor no longer matches the page's CSS
against elements inside `<noscript>`, `<template>`, `<noembed>` or
`<noframes>`. The page served to visitors is unchanged: it keeps its
`<noscript>` elements, including the `<noscript>` stylesheet copy the optimizer
adds for deferred stylesheets. The page-structure hash that keys browser
profiles is unchanged, so no page is analyzed again early because of this. A
page whose `<noscript>` holds something a browser without JavaScript shows (a
`<style>`, a stylesheet that does not load for JavaScript browsers anyway,
visible elements or text) or acts on (a `<meta http-equiv=refresh>`, which
the validation render used to follow) was validated against the wrong fold.
Its validation
record no longer matches, so the page keeps its stylesheet render-blocking until
it is validated again, which the worker queues right away for the page the
record was made on. Pages whose `<noscript>` only holds hidden tracking
elements, such as the Google Tag Manager iframe or a 1x1 tracking pixel, keep
their records. A new `noscript_strip_refusals` counter in BROWSER-STATUS
counts the analyses whose coverage render was skipped.

Fixed: CSS inside `<noscript>` no longer reaches the inlined critical CSS
block. The optimizer read `<style>` elements and `<link rel="stylesheet">`
inside `<noscript>` as part of the page's CSS, so rules meant only for
browsers without JavaScript could be copied into the block that every browser
gets. The same now applies to `<template>`, `<noembed>`, `<noframes>` and
`<math>`, and to a `<link>` inside inline `<svg>`; a `<style>` inside inline
`<svg>` still counts, because it styles the whole page. The same goes for a
`<style>` or stylesheet `<link>` whose `type` browsers do not treat as CSS,
such as `type="text/tailwindcss"`, `text/plain` or `text/x-less`: browsers
ignore these elements, and so does the optimizer now. One case still counts:
the loadCSS pattern, where a `<link rel="preload" as="style">` with an
`onload` handler turns itself into the stylesheet and a `<noscript>` link
declares the same stylesheet for browsers without JavaScript. That stylesheet
is read once, at the position of the preload, which is where browsers apply
it; the two links are matched by the address they resolve to, so `/css/a.css`,
`css/a.css` and `http://example.com/css/a.css` on the same page are one
stylesheet, and under a `<base href>` on another host `/css/a.css` is that
host's stylesheet, as browsers resolve it. A preload without an `onload`
handler does not make a `<noscript>` link count. The other `<noscript>` stylesheets are no longer sent as Early
Hints, no longer rank as render-blocking when choosing preconnect origins, and
a `<link rel="stylesheet">` inside `<noscript>` is no longer deferred. On
pages with other CSS in `<noscript>`, the CSS that deferral was validated
against changes, so a validated page stops deferring its stylesheet until it
is validated again. It no longer waits for the browser profile to expire (24
hours by default) for that: when the page a profile was validated on is served
with a stylesheet that no longer matches the record, for this reason or
because the stylesheet was changed, the worker now queues a new browser
analysis for the page's template straight away, at most twice per template per
profile lifetime and at least 30 seconds apart. Other pages that share the
template do not trigger it, since their own inline styles always differ from
the validated page's. Until that analysis finishes, the page keeps its
stylesheet render-blocking, and a critical CSS block over 64 KiB is not
inlined. Pages with a stylesheet link inside `<noscript>`, or whose only
`<style>` is inside `<noscript>`, get a new browser profile on their next
request, because the profile is keyed on a page-structure hash that counts
stylesheets.

Changed: the critical CSS extractor now reads media-query range syntax such as
`@media (width >= 48rem)`, which Tailwind CSS v4 emits for its
breakpoints, as well as `not`, `or` and nested conditions. It leaves out a
width-conditioned `@media` block only when no window of the visitor's device
class can match it. The device class comes from the User-Agent, and the
windows a class can have overlap: a phone is 0 to 980 px wide (landscape, and
pages without a `<meta name="viewport">`), a tablet 0 to 1480 px, and a
desktop browser any width. The desktop block used to leave out `max-width`
blocks for phone widths, and a desktop browser in a narrow window showed the
desktop layout until the stylesheet loaded; it now keeps them. On a page whose
CSS uses a cascade layer and whose layer order the optimizer cannot prove (see
the cascade-layer entries below), the block goes after the stylesheets, so the
extractor keeps every `@media` block that can match any window, for every
device class; so does a page whose CSS has an anonymous layer (`@layer { }`
or `@import … layer`), even when its order is proven. A phone zoomed out
past 980 px can no longer lose a responsive override for as long as the page
is open.

Changed: `@media` blocks in the inlined critical CSS are now filtered rule by
rule, like the rest of the stylesheet. A block whose rules match nothing above
the fold is left out, unless one of them cannot be matched against elements
at all (a `:root:not([data-theme=light])` dark palette, `[data-theme]`,
`::selection`), and a large block keeps only the rules the fold needs and
those that cannot be matched;
before, every block that could apply was copied whole unless it sat inside a
large cascade layer block. On a stock Bootstrap 5.3.3 page the desktop block
shrinks from 105 KB, which was over the 64 KB inline limit, to 53 KB.

Fixed: `@media not print { ... }` and `@media screen, print { ... }` apply on
screen, but the critical CSS extractor left them out of the inlined block
because the query contained the word `print`. Only blocks that no screen can
match, such as `@media print` and `@media only print`, are left out now.

Fixed: pages whose stylesheets use CSS cascade layers, which includes every
Tailwind CSS v4 page, now also get the inlined critical CSS block before their
stylesheets, so the full stylesheet wins every tie once it loads and a
responsive rule the block left out is no longer overridden. The order of
layers is set by where each layer is first mentioned, so the block now starts
with an `@layer a, b, c;` statement that lists every layer of the page in the
order the browser meets them in the original page: across all `<link>` and
`<style>` stylesheets in document order, including layers declared by
`@import … layer(x)` and nested layers such as `a.b`. That statement fixes
the page's own layer order before anything else can. A block that uses only
anonymous `@layer { }` rules gets the statement too, so its `!important`
declarations cannot outrank the page's named layers. The stylesheets counted
are the ones the optimizer reads for the inlined block (see the `<noscript>`
entry above), in the order browsers apply them: a `<style>` or `<link>` whose
`type` browsers do not treat as CSS (such as `text/tailwindcss`), stylesheets
inside `<noscript>`, `<template>`, `<noembed>` or `<noframes>`, a `<link>`
inside `<svg>` or `<math>`, a `<style>` inside `<math>`, and a
`rel="preload" as="style"` link without an `onload` handler are not counted.
A loadCSS preload (`rel="preload" as="style"` with an `onload` handler) counts
at its own position, which is where browsers apply it.

The optimizer only does this when it can prove the order; otherwise the block
stays at the end of `<head>`, as before. It keeps the old place when a
stylesheet on the page is not available to it (a stylesheet from another
domain, one not cached yet, an `@import` it cannot read, a loadCSS preload
without a `<noscript>` copy of its stylesheet, or an alternate, disabled or
titled stylesheet, since browsers apply only the preferred set of titled
stylesheets); when a layer is first declared inside `@media`,
`@supports` or another conditional rule, or in a stylesheet with a `media`
attribute other than `all` (browsers do not register a layer whose condition
does not match, so its place depends on the visitor's window); when an
anonymous `@layer { }` comes before a named layer; when a layer name or an
at-rule keyword is written with an escape; when a stray `}` or `;` sits where
a rule may start (browsers then drop the rule after it); and when a script
that may insert a stylesheet comes before a stylesheet that declares a new
layer. Such a script is a parser-blocking external script (no `async`,
`defer` or `type="module"`), which can `document.write` one, or an inline
script that mentions `document.write`, `insertRule`, `adoptedStyleSheets`,
`CSSStyleSheet`, `@layer`, or creates a `style` or `link` element. Remaining
risk: a stylesheet that an `async`, `defer` or module script inserts, or an
inline script inserts without any of those signs, is not detected, and the
statement overrides the layer order such a stylesheet would have set. A layer
only that stylesheet declares ends up after the ones the statement lists, and
a stylesheet inserted before the page's first stylesheet that declares the
page's layers in a different order (for example `@layer b, a;` ahead of a
stylesheet that declares `a` then `b`) no longer changes their order. A
stylesheet inserted at the very start of `<head>`, before the inlined block,
is not affected. A script the optimizer itself defers counts as the
parser-blocking script it was.

The empirical critical-CSS check places the block the same way and renders
the full stylesheet with the same statement in front, and on pages whose
stylesheet uses layers its record is now bound to the page's layer order as
well as to the stylesheet bytes. Records of such pages therefore stop matching
once; the page the profile was made on then queues a new browser analysis
straight away, as for a changed stylesheet, and until it finishes the page's
stylesheets stay render-blocking. Records of pages without layers are not
affected. `@import` rules inside inline
`<style>` elements now resolve against the page's `<base href>`, as browsers
do, for the combined stylesheet and for the layer order. Re-processing a page
replaces the block and its statement; nothing accumulates. Scripts that read
`document.styleSheets[0]` or `querySelector('style')` on such pages now get the
inlined block.

Fixed: on pages whose cascade layer order the optimizer cannot prove, the
inlined critical CSS block now leaves out every rule inside an anonymous
cascade layer (`@layer { … }`). There the block goes after the stylesheets, so
its anonymous layer is registered after the stylesheet's, and for normal
declarations a later layer wins whatever the selectors: the block's
`.x{display:none}` beat the stylesheet's `.x.open{display:block}` for as long
as the page was open. Anonymous layers nested in rules the block copies whole
are left out too, and so is every at-rule whose keyword is written with an
escape (`@l\61yer { … }`, which a browser reads as `@layer { … }`), whatever
the keyword decodes to. Rules in named layers and outside layers stay, and
pages whose block goes before the stylesheets keep their anonymous-layer rules
(without their `!important` declarations, see the placement entry below). The
empirical critical-CSS check derives the block the same way. On pages whose
stylesheet has an anonymous layer and
whose block goes after the stylesheets, validation records are bound to that
(the layer-order binding gains a `u2` marker), so they stop matching once and
the page the profile was made on queues a new browser analysis straight away.

Fixed: on pages that load a stylesheet with the loadCSS pattern (a
`<link rel="preload" as="style">` whose `onload` handler turns it into a
stylesheet), the inlined critical CSS block now goes before that link instead
of after it. Browsers apply the stylesheet at the link's position, so a block
placed after it won every tie against that stylesheet for as long as the page
stayed open. The empirical critical-CSS check places the block the same way.

Fixed: the inlined critical CSS block now comes before the stylesheet it was
taken from, instead of at the end of `<head>`. The block carries a copy of
some of the stylesheet's rules, trimmed to the above-the-fold content and to
the visitor's device class (mobile, tablet or desktop). When the block came
after the stylesheet, its copies won every tie against the real stylesheet
once that loaded, so a responsive rule the block had left out lost to the
general rule it kept, for as long as the page stayed open: a phone in
landscape, or a narrow desktop window, could keep desktop spacing on elements
the stylesheet restyles for that width. With the block first, the full
stylesheet decides as soon as it applies, and the block only shapes the first
paint. The block goes before the page's first `<link rel="stylesheet">` or
`<style>` in `<head>`; it stays after `<meta charset>`, a `<meta>`
Content-Security-Policy and `<base>`, and is never placed inside `<noscript>`.
A page with no stylesheet in `<head>` gets the block at the end of `<head>`, as
before. One exception: on a page whose CSS uses cascade layers (every
Tailwind CSS v4 page does) the block goes first only when the optimizer can
prove the page's layer order, as the cascade-layer entry above describes;
otherwise it stays at the end of `<head>`, after the page's stylesheets. The
order of layers is set by where each layer is first mentioned, and a block
placed first without that proof would list its layers in the order the
optimizer read the page's CSS, which can differ from the page's own order. A
block that goes first leaves out `!important` declarations that sit inside an
anonymous cascade layer (`@layer { … }`), in every spelling a browser reads
as `!important`, and anonymous `@import … layer` rules: each anonymous layer
is a separate layer, the block's is registered first, and for `!important`
declarations the earlier layer wins, so the block's copy would beat the
stylesheet's own `!important` override for as long as the page stayed open.
Scripts that read `document.styleSheets[0]` or `querySelector('style')` now
get the inlined block, not the page's first stylesheet, when the block goes
first.

Fixed: the critical CSS the optimizer inlines without a browser profile now
covers the above-the-fold content on pages with a large `<head>`. The
heuristic extractor counted its above-the-fold element budget from the start
of the document, so on a page whose `<head>` holds more elements than the
budget (dozens of `<meta>`, `<link>` and `<script>` elements is normal today)
the budget was spent before the first visible element and the inlined block
carried none of the fold's layout rules. The budget now starts at `<body>`,
its default grows from 25 to 300 elements (utility-class markup spends
hundreds of elements on a header, its menus and a hero), and elements that a
`position: fixed` rule selects — chat launchers, cookie banners, floating
buttons at the end of `<body>` — are treated as above the fold wherever they
sit in the document, together with their contents. The inlined block gets
larger on such pages (on one measured home page it grows from 25 KB to
45 KB against 118 KB of stylesheet), and the deferral gate is unchanged: a
stylesheet is still only made non-render-blocking with a validated browser
profile. The C API defaults `ps_html_config_t.critical_css_max_elements` and
`ps_critical_css_config_t.max_elements` change from 25 to 300 to match.
In the optimizer worker (not the C API's `ps_html_process` /
`ps_critical_css_extract`, which have no inline cap), the block is also now
subject to the same inline budget on both derivation paths: it is not inlined
(and the stylesheet stays render-blocking) when it would be 60% or more of a
combined stylesheet of 15 KB or more (the `--async-css-min-deferred-bytes`
threshold; a smaller sheet is still inlined in full as before), or when it
is larger than 64 KiB while the stylesheet stays render-blocking. A deferral
authorised by a validated browser profile is never vetoed by the 64 KiB cap.
The new `critical_css_skipped_byte_cap` counter on `/v1/stats` counts the
blocks the cap dropped.

Pages with a validated browser profile derive their block from the measured
fold added to the estimate, so their block grows in the same direction; a
validation record is keyed on the stylesheet alone and keeps authorising
deferral of the larger block until the page is re-validated. The direction
is a superset of what was validated, never a subset.

Security: on Windows, a local privilege-escalation issue is fixed: code
already running locally on a Windows host could gain the privileges of an
application that uses ModPageSpeed. Affected: the
`WeAmp.PageSpeed.AspNetCore` and `WeAmp.PageSpeed.NativeAssets.Windows`
NuGet packages (the latter carries `pagespeed.dll`), versions 2.0.0 through
2.1.0, and the Windows optimizer built from them. Update recommended. Linux
and macOS are not affected.

Changed: the optimizer's cache moved to a new on-disk format, and with it
to a new directory. The cache storage library now checksums documents with
CRC-32C (hardware-accelerated on x86-64 and ARMv8) and keeps the previous
pass of a full cache readable until its bytes are actually overwritten, so a
URL's original and its variants stay servable across a cache wrap. A
directory holds one format, so the default cache directory is now
`/var/cache/pagespeed-optimizer/v2` (2.1.0 used `.../v1`), and the
optimizer publishes `cache_dir_generation=2` in `pagespeed-shared.conf`.
After the upgrade the cache starts empty and refills as traffic arrives. The
`v1` directory is left on disk, which keeps a rollback to 2.1.0 warm; delete
it once you will not roll back. The packages print a notice when they find
it. If your web-server configuration names the cache path
(`pagespeed_cache_path`, `ModPagespeedDaemonVolumePath`), change `v1` to
`v2`. Upgrade the optimizer and the serving module together: a pair
linking different cache formats opens two different files instead of
sharing one. See UPGRADING.md.

Added: the nginx module checks that the optimizer uses the same cache format
it does. It compares its own cache-directory generation with the
`cache_dir_generation` the optimizer publishes in `pagespeed-shared.conf`. If
they differ (an optimizer rolled back, or the two packages upgraded
separately), nginx keeps serving but turns its cache off: requests go
straight to the origin, and nothing is read from or written to the cache,
and the optimizer is not notified. It logs one error that names both
generations, says which side is older, and gives the fix (upgrade both to the
same release, or run both from the same image tag). Before, such a pair
opened two different cache files, never shared a cache, and logged nothing.
The check runs at start and on every reload, and again whenever the optimizer
rewrites its shared config, so a finished rolling upgrade turns the cache
back on without an nginx reload. An optimizer that publishes no generation
(older than 2.1.0) gets one warning and the cache is used as before. The new
nginx variables `$pagespeed_cache_generation` (`match`, `mismatch` or
`unknown`), `$pagespeed_cache_generation_module` and
`$pagespeed_cache_generation_optimizer` expose the result for a log format
or a status location.

Fixed: in the container deployments the optimizer and nginx could overwrite
each other's cache writes. They ran in separate PID namespaces, and the cache
library recovered a cross-process write lock from a holder whose PID looked
gone, which a live process in another PID namespace does. The library now
tells a live holder from a dead one by a lock the kernel holds for each
process, which works across PID namespaces. Older builds still judge by PID,
so the compose files now run both services in the PID namespace of a small
`pidns` container, which keeps an upgrade safe while an old and a new build
share the named cache volume. `pidns` runs the digest-pinned Kubernetes pause
image, so an image upgrade never recreates it. Restarting the worker or nginx
leaves the other running; stopping or recreating `pidns` stops both, and
`docker compose up -d` brings all three back. The Helm chart (0.3.5) sets
`shareProcessNamespace: true` on the pod, for the same one-namespace layout
(its per-pod cache never mixes builds). Custom compose files that share the
volume across an upgrade should do the same.

Changed: the optimizer's systemd unit admits `mincore(2)` in its system-call
allow-list. The cache library now checks whether data is already in memory
before it issues a readahead hint, including when it reopens its cache at
start. Without it, a host that masked the browser-analysis profile (which
also admits `mincore`) would have the optimizer killed with `SIGSYS`.

Fixed: under heavy write traffic from both the web server and the optimizer,
one process could take over a cross-process cache lock that another, merely
descheduled, process still held, and the two writes could overlap. A process
now waits for a live holder. A write or removal that has waited 250 ms in
total behind other holders gives up and reports the cache as busy; the write
is dropped and redone on the next miss, and a purge reports failure instead
of success.

Fixed: the Windows optimizer worker (`factory_worker.exe`) starts on a
Windows Server that has no Visual C++ runtime installed. It used to fail at
once with a missing-DLL error (exit code 0xC0000135) for any argument,
`--help` included, unless the Visual C++ 2015-2022 redistributable was
present. The worker now carries the runtime itself, as `pagespeed.dll`
already did, so nothing beyond the operating system is needed.

Added: the Windows optimizer worker runs as a Windows service. Register it
with `--service` on its command line and the Service Control Manager starts
it, sees it as running once it is ready, and stops it gracefully (the same
shutdown Ctrl+C gives) on a service stop or at system shutdown. A start the
worker refuses is reported with the worker's exit code. A service has no
console, so `--log-file PATH`, valid only with `--service`, appends the log
to a file that can be read while the service runs; a log file that cannot be
opened stops the service with service-specific exit code 90. Run from a
console, `--service` is refused with a message saying so.

Fixed: more images now get a WebP or AVIF variant. The optimizer encodes a
variant, measures its perceptual quality, and re-encodes at a different
quality when the measurement falls outside the accepted band; a variant that
never reaches the band is not served. When the measurement came out BELOW the
band, the search used to raise the quality by a fixed amount per attempt, so
within its attempt budget it could only look a short distance above where it
started -- and an image whose acceptable quality lay further up was refused
even though an acceptable encode existed. Raising the quality now halves the
range that is left on each attempt instead, which reaches the top of the
quality range without spending more encodes, so those images get their
variant. An image the optimizer has to encode near the top of the range to
satisfy the band is what gains; the case this was diagnosed on was a
photograph stored as a PNG, which was being served as the original PNG to
every client.

An image that already received a variant may now receive a slightly
different one, usually slightly larger: the optimizer stops at the first
encode that lands inside the band, and it now arrives at the band from a
different direction, so it settles on a different encode than before.

Two things are deliberately unchanged. The rule about what is servable is the
same: an image that cannot reach the band is still refused. And the other
direction is the same: when a variant measures ABOVE the band the optimizer
still corrects it downward by at most the distance it always did, because an
over-quality variant only costs bytes while an under-quality one is visible,
so that correction stays cautious. Variants that were previously refused
because the upward search could not reach them are retried the next time the
optimizer works on that URL, with no cache clearing needed.

Fixed: an image inside `<noscript>` is no longer treated as the page's largest
image. A browser that runs scripts never creates the elements inside a
`<noscript>` (nor those inside `<template>`, `<noembed>` or `<noframes>`), so
the preload link, the Early Hint and the `fetchpriority="high"` the optimizer
emitted for such an image fetched a file the page never shows, at the highest
priority, ahead of the real content. The common case is the lazy-loading
fallback `<img data-src="hero.jpg" class="lazy"><noscript><img
src="hero.jpg"></noscript>`, where the optimizer picked the `<noscript>` copy.
Such images are now passed over: the next image the page does create is the
candidate, or none when there is no other. For a hero that is loaded by
script (an `<img data-src>` without a `src`, plus the `<noscript>` copy) that
next image may well be below the fold, so such a page gets no image hint at
all; the script-loaded-hero entry above describes that rule. The
`<noscript>` image also no
longer takes the `fetchpriority="high"` given to the first image when no
candidate is found, no longer counts toward the first images that are kept
from lazy-loading, and is left as the author wrote it, without
`loading="lazy"`; the same goes for an `<iframe>` inside `<noscript>`.

## 2.1.0 — 2026-09-17

Changed (plan for this before you upgrade): **the disk cache starts empty.**
This release moves the optimizer to a new on-disk cache format. The new
binary opens a new cache file instead of converting the old one, so every
deployment begins with a cold cache that refills as traffic arrives. Nothing
is lost that cannot be rebuilt and no configuration change is needed, but
expect a temporary drop in cache hit rate and a matching rise in origin
fetches and optimization work until traffic has warmed the cache again --
so upgrade at a quiet hour if your origin is sensitive to that.

Check your free space before you start. During the upgrade both the old and
the new cache file exist, so the cache directory needs room for a second
volume: free space at least equal to your configured cache size, on top of
whatever the existing volume already occupies. If the directory has that
room, leave the old file where it is -- that is what makes a rollback warm --
and delete it once you are confident you will not roll back. **If it does
not, stop the optimizer, delete the old cache file, and only then start the
new one.** The new volume is extended to its full configured size while the
optimizer starts, ahead of any cleanup, so starting first on a directory
sized for a single volume can exhaust the disk. The file is allocated
sparsely, so that failure would not show up at the upgrade: it would show up
hours later, mid-traffic, as the cache warms into space that is not there.

If a web server on the same host carries the serving module, start the
optimizer before it: until the optimizer has created its new volume the module
refuses to start rather than degrading, so the web server does not come up.
At boot the packaged unit now handles the order for you -- see UPGRADING.md.

Downgrading is warm provided you still have the old file -- an earlier binary
reopens it untouched, and nothing in this release removes it: a full cache
purge (`POST /v1/cache/purge` with `"scope":"all"`) and the automatic recovery
the web-server module runs when it cannot open the cache both clear only the
volumes of the format they are running, so the rollback survives them. (A
volume still sitting at the un-fingerprinted legacy path, written by a build
that predates format-stamped filenames, carries no format to respect and is
still cleared.) The old
file is therefore yours to delete, whenever you are confident you will not
roll back to the build that wrote it.

Fixed: on a host that was momentarily busy when the optimizer started, the
browser-analysis sandbox probe could declare the sandbox unavailable for the
daemon's whole lifetime. The probe gives its test process a bounded wait, and
when that wait elapsed without an answer -- say because a loaded machine
simply never scheduled the probe inside it -- the refusal was reported with
the timeout's generic remedy instead of the real cause. A probe attempt that
times out, or whose process cannot be started under resource pressure, is now
retried before any outcome is reported, so a transient stall resolves to the
answer the next attempt reaches: when a syscall filter is responsible, the
refusal again names the SIGSYS and the remedy that actually fixes it.

Fixed: a URL whose optimized variants were re-recorded many times could
permanently stop accepting new ones. Every re-record used to leave the
superseded copy linked behind the new one, so the stored chain for that URL
grew on every refresh while the number of distinct variants stayed put,
until it reached its limit and every further write to that URL was refused.
The URL then froze: reads kept succeeding, so nothing looked wrong, but the
browser was served an increasingly stale version that was never replaced.
Superseded copies are now unlinked as the replacement is written, so the
chain no longer grows with refreshes. A chain that still reaches the limit
recovers by itself only in the narrow case where the URL holds that one
variant and nothing else; a URL that also holds its original -- the ordinary
case for an optimized page -- is not covered by that reset, and is recovered
instead by clearing the entry at the next revalidation.

Fixed: after content was re-optimized, replaced or purged, the in-memory
cache tier could keep serving the superseded copy until it happened to be
evicted. The stale in-memory entry is now dropped when the content behind it
is re-recorded or removed, so a refresh takes effect immediately instead of
after an unpredictable delay.

Changed: the cache enforces a 64 MB ceiling on a single stored object. The
limit was already documented but was never applied; an over-size write is now
rejected before anything is buffered, which also bounds how much of one
response the cache holds in memory at once. Almost nothing reaches it in
practice: cached originals are capped at 16 MiB well before this, so it
applies only to an optimized variant, and an optimized variant that large is
outside anything the optimizer produces.

Changed: the bundled Cyclone cache library is licensed under the Apache
License 2.0, matching the rest of the distribution. `NOTICE` and the SBOM
record it.

Changed: license — the source tree is now under the Apache License 2.0 (was
BUSL-1.1).

Changed: mod_pagespeed 2.1 is licensed under the Apache License 2.0. Every feature is
available to everyone. The console shows a single dismissible pointer to
support subscriptions. A 2.0 configuration starts unchanged (see
UPGRADING.md).

Changed: the NOTICE product line and the SBOM root package now use the
mod_pagespeed 2.1 identity; the SBOM file is `sbom/mod_pagespeed-2.1.spdx.json`.

Added (host packages): the deb and rpm packages ship `THIRD-PARTY-NOTICES`
next to `LICENSE` and `NOTICE` (`/usr/share/doc/pagespeed-optimizer/` on
Debian and Ubuntu, `/usr/share/licenses/pagespeed-optimizer/` on Enterprise
Linux), so the notices of the components statically linked into the daemon
travel with the binaries the way the Docker images and the NuGet packages
already carried them. `THIRD-PARTY-NOTICES` now also lists the Rust standard
library and the `flo_curves`, `color_quant`, `scoped_threadpool` and
`miniz_oxide` crates that the SVG vectorizer links.

Fixed: a cache purge, and the automatic recovery the web-server module runs
when it cannot open the cache, no longer delete a cache file left by a
previous release's on-disk format. Both cleared every cache file belonging to
this cache whatever format it was written in, so either one silently removed
the volume an operator was keeping in order to roll back. Files from another
format are now left alone -- they are not this build's data to remove -- which
means they stay on disk until you delete them yourself.

Fixed: a URL whose stored variants could no longer be replaced or removed --
the cache accepted the removal and kept serving the same stale entry -- was
served unoptimized while being re-optimized over and over, and never
recovered. The optimizer now clears such a URL's cache entry outright at the
next revalidation, so the URL is optimized again from the fresh origin
response instead of repeating the cycle.

Fixed: the optimizer's systemd unit now starts ahead of `apache2.service` /
`httpd.service` / `nginx.service` and counts as started only once its notify
socket exists
(bounded 30 s wait), so a web server that carries the module directives and
boots on the same host finds the daemon on its first attempt.

Removed: the `/v1/license/*` endpoints (404), the `license` object and
`checks.license` entry in `/v1/health`, and the `x-pagespeed-warn` response
header. Monitoring that keyed on `checks.license.pass` should key on `ready`
/ `status` instead.

Changed: `agent_optimize` (the same-URL markdown variant for AI agents), the
synthesized `/llms.txt` index and the browser-analysis suite are enabled by
their operator flags alone (`--agent-optimize`, `--agent-optimize-llms-txt`,
`--enable-browser-analysis`). The `agent_optimize_entitled` key in
`pagespeed-shared.conf` keeps its name for compatibility with 2.0-era readers
and mirrors the operator flag.

Removed: instance telemetry. The daemon no longer derives a machine id or
writes `pagespeed.instance-id`, and it makes no outbound request of its own
accord; the only egress is what the operator configures (origin fetches, the
Web Bot Auth and RSL-CAP key directories). A `pagespeed.instance-id` file a
2.0 install left behind is left in place and never read.

Changed (host packages): the optimizer daemon's systemd unit now **enforces**
its system-call allow-list by default. Earlier 2.1 release candidates shipped
the unit log-only, with enforcement an opt-in drop-in the operator installed
after a soak; the allow-list — systemd's `@system-service` group minus
`@privileged` and `@resources`, plus `RestrictNamespaces=yes` — now lives in
the unit itself, and the kernel terminates the daemon (`SIGSYS`, exit status
31) on the first call outside it. The list is in the unit rather than a
drop-in on purpose: no drop-in can be installed "alone" any more, which
retires the earlier warning that the browser-analysis file must never be
installed without its companion. The flip rests on the syscall census across
three distributions and the package's own verification, which on every build
runs the real daemon and a real headless Chrome under the enforcing profile
and asserts no kill; the unit keeps `SystemCallLog=~@system-service`, so calls
outside the group are still recorded. What changes on upgrade: the host
enforces from the service restart the package performs on install. Browser
analysis works under it with no extra step: the `20-browser-analysis.conf`
re-admission list for headless Chrome's own sandbox ships installed and
active as a vendor drop-in next to the unit (it only adds to the allow-list);
a host without browser analysis can mask it with an empty same-named file
under `/etc/systemd/system/pagespeed-optimizer.service.d/` to take the
narrower daemon-only profile. Opting out of enforcement: copy
`/usr/share/doc/pagespeed-optimizer/90-syscall-filter-off.conf.example` into
that `.service.d/` directory, `systemctl daemon-reload`, restart — it resets
both directives, and it survives `apt upgrade` and `dnf upgrade` because the
package never writes under `/etc/systemd`. Confirm
either posture with `systemctl show -p SystemCallFilter pagespeed-optimizer`
(a long allow-list when enforcing, `SystemCallFilter=~` when opted out); the
daemon's own `syscall_filter` health field says `"filtered"` in both. A kill
by the profile reads `code=dumped, status=31/SYS` in `systemctl status` (no
dump is written), or `Chrome exited (status=0, signal=31)` in the journal
when the browser was the victim; the kernel's audit record (type `1326`)
names the call by number — `ausearch -m SECCOMP -i` where `auditd` runs,
`journalctl -k | grep 'type=1326'` where it does not (a kill carries `sig=31`;
`sig=0` records are the log filter's entries), `ausyscall <N>` to name a bare number. Update recommended for host
installs.

Fixed: origin refresh no longer false-purges unchanged origins every
freshness cycle (#1503). Both front ends fire the origin-refreshed sentinel
unconditionally on an age-expired re-fetch, and the worker purged the URL's
whole variant set on arrival — and with the identity/original-format slot
holding the worker's own proactive variant (flagged `kFlagWorkerProcessed`),
the inline rebuild was refused, so every TTL expiry cost a purge plus a
deferred re-optimization of identical bytes (on a module-serves front end
that never serves stale, a recurring dead window with nothing optimized to
serve at all). The worker now decides changed-vs-unchanged first, hashing
the pristine origin reference — the durable-original sentinel (`0x0C`) read
by exact id, else a genuine flag-clear identity, never the worker-processed
slot — against the stored content-hash oracle. An unchanged origin with a
freshly re-recorded reference gets its variant set restamped in place from
the fresh origin metadata (no purge, no rebuild), where "fresh" is
discriminated relatively — the re-record postdates the variant set's own
stamps — so an Age-backdated re-record from a CDN-fronted origin is
recognised as the re-record rather than deferred forever; an unchanged
reference
whose re-record has not landed yet (the 1.16 module sends the sentinel ahead
of its re-record) defers the decision to the record+notify that follows,
where the image branch now runs its content-hash check over the pristine
reference as well and restamps on a match. A genuinely changed origin still
purges and rebuilds exactly as before. Text resources (CSS/JS, and HTML
without `agent_optimize`) carry no content-hash oracle and keep the
per-cycle purge — the false-purge fix covers URLs with the oracle (all
images, agent-markdown HTML). New counters: `origin_refresh.unchanged`
and `origin_refresh.deferred` in `/v1/stats`.

Added: `GET /v1/stats` (and the `/v1/ws/stats` stream, which shares the same
builder) now carries a `serve_classes` block whenever the serve-stats mmap is
available: the five-class serve partition (`optimized`, `original_cold`,
`original_pending`, `original_declined`, `original_skew`), the orthogonal
`notify_suppressed` counter, and the `class_unrecognized` /
`flags_unrecognized` drop counters that keep the partition honest. These
counters are written by the serving front end — live where the 1.16 module
(mod_pagespeed) fronts the cache, still all-zero under an nginx 2.0 or
ASP.NET front end, where all-zero means "not instrumented", not "nothing
happened". No struct or ABI change; the block is read from the existing v8
serve-stats layout.

Fixed: `systemctl reload pagespeed-optimizer` terminated the daemon instead
of reloading it. The unit declared no `ExecReload=`, so systemd fell back to
sending SIGHUP to the main process, and the daemon — which installed no
SIGHUP handler — died on it; with `Restart=on-failure` it came straight
back, so every "reload" was an unannounced restart that dropped in-flight
optimizations and reopened the cache volume. Reload has no honest semantics
for this daemon — its settings are fixed at startup, and the hot-reloadable
subset lives behind `PATCH /v1/config` — so the daemon now ignores SIGHUP
and the unit declares an `ExecReload=` that fails loudly and points at
`systemctl restart pagespeed-optimizer`. Update recommended for host
installs.

Fixed: a package upgrade left `/etc/default/pagespeed-optimizer` at 0644
root:root. The file is one of the two `EnvironmentFile`s the optimizer unit
reads, and the design gate for those files is 0640 root:pagespeed (the other,
`/etc/pagespeed-optimizer/daemon.env`, carries the generated API/PURGE tokens
and was already enforced). The gap was the upgrade path: dpkg and rpm replace
an operator-unedited `/etc/default` file with the payload's mode and
ownership, and nothing re-asserted the gate afterwards — fresh installs were
fine, upgrades were not. The packages now ship the file at 0640, the
maintainer scripts re-pin the mode on every install and upgrade (an edited
file keeps its contents; only the mode is re-pinned), and a tmpfiles.d `z`
line re-scopes the group to `pagespeed` on every install, upgrade and boot.
Update recommended for host installs.

Fixed: the companion `20-browser-analysis.conf` drop-in shipped as an
example for deployments that run browser analysis under the opt-in enforcing
syscall profile did not re-admit everything headless Chrome's sandbox needs:
with the 1.16.0-rc.10 copy installed, enforcement killed Chrome at launch and
browser analysis backed off to unavailable. The drop-in has now been measured
against a running Chromium under the packaged service unit and completed; the
enforcing profile itself and the default unit are unchanged. One name arrived
after that measurement: `mincore`, which Chromium's MemoryInfra thread calls
in a burst every few minutes — every shorter observation window
records zero calls, so the miss only surfaced when a burst happened to land
inside a CI render cycle and the enforcing profile killed the browser
process. The name is now re-admitted. Host installs:
the package now suggests a browser and the packaged `/etc/default` file and
the browser-analysis documentation say which package to install and how to
point the daemon at it. Update recommended if you enabled the enforcing
drop-in together with browser analysis.

Fixed: with browser analysis enabled and a persistent profile directory, the
headless browser could not start after the optimizer's container was
recreated (an image upgrade, a `docker compose up` that changed the service,
a host reboot) or after a host's name changed: the profile kept a lock from
the previous browser, every launch exited immediately with status 21, and
browser analysis stayed down until the lock was removed by hand. The
optimizer now removes a lock that belongs to another host or to a process
that is no longer running before each launch (and logs the previous owner;
a profile directory must not be shared between optimizer instances),
names a locked profile in the launch-failure log line instead of only the
exit status, and clears the failure count and retry delay reported under
`browser` in `/v1/health` once a launch has stayed up for a minute. Update
recommended if browser analysis is enabled.
Fixed: the management API serves the web console's static bundle — `GET` and
`HEAD` requests to `/console` and paths under it — without requiring the API
token, matching the documented behavior. The bundle carries no operational
data; every `/v1/*` data endpoint, and every non-GET/HEAD request, still
requires the token when one is configured.

Fixed: `GET /v1/health` and `/v1/stats` report the connection figures of the
management API listener itself in `connections` — the cap it actually enforces
(32 by default) and its live active count — rather than the notification
listener's separate `--max-connections` limit (128 by default).

Fixed: with browser analysis enabled, the 1.16.0-rc.9 container image could
not start the headless browser. Every launch failed immediately and the
optimizer retried it every few seconds, so browser-driven optimizations never
ran and the host accumulated a core dump per attempt. The optimizer now hands
the browser an environment that matches the unprivileged user it runs as, and
a browser that keeps failing at launch is retried with an increasing delay
(up to five minutes) with a single log line naming the condition; `/v1/health`
reports the failure count and the current retry delay under `browser`. A
latent fault in the browser-exit path that could stop the optimizer itself
after a browser exit is closed as well. Affects 1.16.0-rc.9 only. Update
recommended if browser analysis is enabled.

Security: the optimizer daemon's management API is no longer
open by omission, and headless Chrome no longer runs unsandboxed. Two
changes, both with an operator-visible default flip.

The management API now enforces one rule while parsing its configuration:
remote is never unauthenticated, and unauthenticated is never remote. Any
combination that breaks it is a refusal to start, with a message naming the
flag that would make the requested posture legal. Previously an unset token
made every endpoint answer without a credential -- including cache purge and
the cached-URL inventory -- and an unset token also silently opened all read
endpoints. Both are closed: an absent token now fails closed, and
`--api-read-open` is an explicit choice rather than a side effect of a
credential someone forgot. A new `--api-socket` serves the same HTTP API over
a group-scoped unix socket (mode 0660) as the recommended local transport: a
connection accepted there is an authenticated peer, because reaching the
socket already means being in the daemon's group, so no token is asked for on
reads or on cache purge and the daemon binds no TCP port at all. A TCP bind
stays available and is loopback-only unless `--api-allow-remote` and a token
are both set; the two transports are mutually exclusive, and `--api-bind`
takes an IPv4 literal (hostnames and IPv6 are refused by name at startup). Package installs now generate
`PAGESPEED_API_TOKEN` and `PAGESPEED_PURGE_TOKEN` into
`/etc/pagespeed-optimizer/daemon.env` (0640 `root:pagespeed`) once, at install
time, never overwriting an existing value -- so cache purge over the
management socket works on a stock install instead of answering "no purge
token configured", and enabling the API does not require inventing a
credential. Update recommended; review your configuration if you exposed the
management API.

Headless Chrome now runs with its own sandbox. `--no-sandbox` was previously
passed unconditionally, so every headless render of untrusted page content ran
without kernel-enforced isolation -- a review item open in this codebase since
2024. A new `--browser-sandbox` takes `require` (the default) or `off`. In
`require` mode the daemon probes at startup: if the sandbox is available Chrome
runs sandboxed, and if it is not, browser analysis refuses to initialize with
one message naming the cause and the remedy while the daemon keeps serving
without it. It never falls back to an unsandboxed browser, and there is
deliberately no mode that does. `off` is the documented opt-out and is loud:
a warning at startup and on every browser start. `GET /v1/health` and
`/v1/stats` report the resolved state as `browser_sandbox` (`"on"`,
`"unavailable"`, `"off"`, `"disabled"`), so a monitoring check can see an
unsandboxed browser without reading logs. Chrome's profile directory is also
now pinned by the daemon (0700, inside the service runtime directory) instead
of left to Chrome to choose.

Two follow-ups to that gate make its diagnostics honest. When the browser
sandbox probe is refused, the daemon now distinguishes a kernel syscall filter
denying it from a probe that simply did not answer in time -- previously both
reported the same "did not complete", which sent operators looking at the wrong
thing. The syscall-filter case names the kind of setting that produces it and
points at the browser-analysis documentation, so it is actionable rather than a
dead end. And `GET /v1/health` and `/v1/stats` now report `syscall_filter`
(`"filtered"`, `"none"`, `"unknown"`), read from the kernel's view of the
running process: a monitoring check can see whether a deployment is running
under a kernel syscall filter without reading a unit file on the host. It is
read-only reporting and not a setting -- the daemon does not install the filter
itself. Note that `"filtered"` means *a* filter is attached, not that any
particular profile is: a container started with your runtime's default seccomp
profile already reports `"filtered"`, and so does a stock package install on a
host, because the unit below attaches one.

The optimizer daemon's systemd unit now ships a hardened profile. The kernel
and host surfaces the daemon never needs are closed off -- kernel tunables,
modules and logs, control groups, the system clock, the hostname, other users'
processes, SUID/SGID bits, realtime scheduling and personality changes -- the
address families it may use are restricted to the four it actually uses, and
core dumps are disabled, because a dump of this process would contain cache
contents and credentials. Syscall filtering ships in **log-only** mode: the
unit records every system call outside systemd's normal system-service set and
lets it proceed, so an operator can read a full traffic cycle's worth of
evidence out of the audit log before turning on enforcement (where those
records land depends on whether an audit daemon is running -- the packaged
documentation gives both reads and the check that decides which applies). Enforcement is then a
drop-in the package installs as an example, plus a companion drop-in for
deployments that run browser analysis, meant to re-admit what headless
Chrome's own sandbox needs (the rc.10 copy was incomplete; see the entry
above). Install the first without the second and the daemon still
starts and still serves; browser analysis refuses to initialize and names the
restriction, rather than falling back to an unsandboxed browser.

To be precise about what changes on upgrade: **no system call is killed by
default** -- the enforcing profile is opt-in and arrives only with that
drop-in. (Superseded within this release: enforcement is now the default and
the opt-in drop-in is retired -- see the "Changed (host packages)" entry at
the top of this section.) The rest of the hardening above does ship enabled,
and is a behaviour change. The daemon can now open only unix, netlink and IPv4/IPv6
sockets; it can no longer write kernel tunables, load modules, read the
kernel log, change the system clock or hostname, acquire SUID/SGID bits or
realtime scheduling; it cannot see other users' processes in `/proc`; and it
writes no core dumps. If you depend on one of those -- a core dump for crash
triage is the realistic case -- restore it with a drop-in of your own.
Containers are covered from the other side, since a container has no systemd
and the unit profile does not apply there at all: the package now ships a
Chrome-compatible container seccomp profile. Update recommended.

Breaking for container users, 2.0 -> 2.1 (migration notes):

- **Helm pod seccomp profile.** Was: `podSecurityContext` was empty, so pods
  inherited whatever the cluster defaulted to -- on many clusters that is
  seccomp *unconfined*, which is weaker than what a plain `docker run` gives
  you. Now: the chart sets `seccompProfile.type: RuntimeDefault`. If a
  workload of yours needs a syscall the runtime's default profile blocks, opt
  out with `podSecurityContext: {seccompProfile: null}` in your values --
  Helm deep-merges values, so setting the key to `null` is what removes it;
  an empty `podSecurityContext: {}` will NOT override the chart default.

- **Management API.** Was: the container published the API on `0.0.0.0`, and
  the token was optional -- when unset, every endpoint including cache purge
  answered without a credential. Now: the image defaults to a loopback bind, a
  token is required, and a non-loopback bind refuses to start without both
  `PAGESPEED_API_ALLOW_REMOTE=true` and a token. If you deliberately published
  the API, set both and put it behind your reverse proxy's own authentication
  as well. When the API is enabled and you supply no token, the entrypoint now
  generates one per container start and prints it once to the container log —
  along with a generated PURGE token, so cache invalidation works out of the
  box. **Both are printed to stdout: if you ship container logs off-host, you
  are shipping those credentials with them.** Set `PAGESPEED_API_TOKEN` and
  `PAGESPEED_PURGE_TOKEN` yourself to keep them out of the log and stable
  across restarts.
- **Browser sandbox.** Chrome declines to sandbox itself as root. The images no
  longer run the optimizer as root (see below), so the `require` default is now
  satisfiable in a container -- but the container runtime's default seccomp
  profile also has to permit user namespaces. Where it does not, browser
  analysis refuses to start and `/v1/health` reports
  `browser_sandbox: "unavailable"` naming the cause; the daemon keeps serving.
  Run with a Chrome-compatible seccomp profile, or set
  `PAGESPEED_BROWSER_SANDBOX=off` to accept an unsandboxed browser deliberately.
- **Shared cache volume.** The worker and nginx images now share the cache
  through group `pagespeed` at a fixed **GID 918**, present in both, instead of
  making the volume world-writable. The optimizer in the worker and combined
  images runs as the unprivileged `pagespeed` user (UID 918); nginx's worker
  processes join the group. `/data` is 2750 -- readable and traversable by the
  group, writable by nobody but the optimizer, because the serving module only
  ever opens files the optimizer authored and never creates any. The cache
  volume and sockets are 0660, and nothing on the volume is world-readable or
  world-writable any more. The optimizer also starts with no capabilities and
  with new privileges disabled, so the drop cannot be walked back.

  Existing deployments do not need to change anything -- the entrypoint still
  starts as root, prepares the volume and drops privileges itself -- but three
  cases need attention. If you run the worker with an explicit `user:` /
  `--user`, use `918:918`, and make sure a bind-mounted data directory is owned
  by it. On Kubernetes set `securityContext.fsGroup: 918`. If you mount the data
  directory into a *third* container that reads the cache, add `918` to that
  container's groups.

  A volume created before this release is migrated in place on first start: the
  entrypoint takes ownership of the cache files the optimizer authors, logs each
  one, and keeps the existing cache rather than abandoning it and cold-starting.
  Only root-owned cache content is migrated -- that is the previous release's
  optimizer, the one identity whose authorship is not in question; content owned
  by any other user is refused rather than adopted. Where the entrypoint cannot
  take ownership safely it refuses **before** the optimizer starts, exits 78,
  names the path, and prints the one-line remedy -- rather than exiting into a
  restart loop whose only symptom is that the web server never starts -- and
  leaves the data directory unreadable, so nothing can reach the volume while it
  is in that state. Files already taken over before the refusal keep their new
  ownership; the printed remedy is safe to run over them. Exit 78 always means
  the configuration or the volume rather than a transient fault, which is worth
  distinguishing in restart alerting. Set
  `PAGESPEED_ADOPT_VOLUME=off` to opt out of the in-place migration and be told
  what to fix by hand instead.

Package installs are unaffected by both: the API ships disabled, and browser
analysis is off by default.

Security: the packaged optimizer daemon no longer runs
as root, and nothing it creates is world-accessible anymore. The
`pagespeed-optimizer` deb/rpm now creates a dedicated unprivileged
`pagespeed` system user (via sysusers.d), runs the daemon as
`User=pagespeed` with an empty capability set, and moves the cache into a
versioned directory `/var/cache/pagespeed-optimizer/v1` (3770 setgid+sticky,
`pagespeed:pagespeed`, tmpfiles.d). The cache volume, notify/health
sockets, and serve-stats mmap are now explicitly 0660 owner+group (were
world-writable 0666/0777 under the old `UMask=0000` unit), and
`pagespeed-shared.conf` is 0640 (was world-readable). The serving module's
web-server user reaches everything through membership in group `pagespeed`
(the module packages perform that join). Upgrades cold-start the daemon
cache by design: no installer chowns or migrates pre-existing root-owned
cache content, and the postinst prints a one-line notice when it detects
one. The daemon refuses to start — loudly, naming the cause and the
migration doc — when its cache directory is missing, unwritable, or holds
content owned by another uid. Also new: `--cache-dir` (default
`/var/cache/pagespeed-optimizer/v1`; `--cache-path` remains as the expert
override), a `cache_dir_generation` field published in the shared config
(C API 1.10: `ps_read_shared_config_generation`) so a
module/daemon generation skew fails loudly, and a secrets env file
`/etc/pagespeed-optimizer/daemon.env` (0640 `root:pagespeed`) so
`--api-token` no longer rides the process command line, where it was exposed
to other local accounts on the host. Update recommended.

Action required on upgrade: the daemon's default cache and socket paths move
with this change, but your web server keeps whatever path you configured.
After upgrading, point `pagespeed_cache_path` (nginx) or
`ModPagespeedDaemonVolumePath` / `ModPagespeedDaemonSocketPath` at
`/var/cache/pagespeed-optimizer/v1/cache` and
`/run/pagespeed-optimizer/notify.sock`, then restart the web server. Until you
do, in-place optimization stays off and the log reports the socket as absent
even though the daemon is running — the module is still looking at the old
location. The upgrade prints the same reminder.

Fixed: the JavaScript minifier now handles an object literal that spreads the
result of a call. In `{...f(), k: v}` -- a shape that bundler output and
analytics trackers produce routinely -- the spread argument was read as if it
were a property name, so the call's parenthesis was taken for a method
shorthand's parameter list and the comma that follows had nothing to close.
Minification of the file then failed and the script was served exactly as
received -- no optimized variant was written. Spread of a call is now
recognized as a value, so these files minify normally.
One deliberate change on invalid input: `{...a: 1}` -- a spread element cannot
take a property colon -- is now refused instead of tolerated, which leaves the
script byte-for-byte as received. Output for all other valid JavaScript is
unchanged. Affects all earlier releases. Update recommended if you serve
JavaScript through the optimizer daemon or the middleware.

Fixed: the JavaScript minifier no longer drops a required line break after a
`let` declaration whose binding is preceded by an HTML-style comment. `<!--`
opens a comment anywhere, and `-->` opens one at the start of a line; with
either between `let` and the name it binds, the declaration was misread as an
ordinary identifier and the line break that ends it was removed. Where that
line break was the only thing separating the declaration from the next
statement, the result no longer parsed -- and because a script is parsed as a
whole, the failure took the entire file down, not just the statement. Both
comment forms are now recognized, so the line break is preserved. (2.0.41
fixed the same misreading for `//` and `/* */` comments; the HTML comment forms
remained.) These forms are rare in modern JavaScript, and output for all other
valid JavaScript is unchanged. Affects all earlier releases. Update recommended
if you serve JavaScript through the optimizer daemon or the middleware.

Fixed: a serving module or middleware that opens the optimizer daemon's cache
volume as a member of the daemon's group — the default arrangement after the
privilege drop above — was refused with an I/O error and ran with in-place
optimization off for the life of every worker process, while still reporting
itself healthy, so a site could serve entirely unoptimized responses with no
failing check to show for it. Only the process that created the volume can set
its mode, so a peer was being refused for not changing a mode that was already
correct. The client now accepts a volume that already carries the expected
mode. It still refuses a volume whose mode is wrong, one reached through a
symlink, and — new — one that a second name is hard-linked to. Affects the
1.16.0-rc.7 package pair; update recommended.

Fixed: the ASP.NET Core host now provisions its own cache directory, so the
worker it starts comes up on a machine where the optimizer was never
installed from a package. The daemon validates its cache directory at
startup and refuses to start when the directory is absent — the right
behaviour for the packaged service, whose directory is created ahead of it,
but the NuGet package has no such install step. The host was relying on that
directory happening to be created first by the request-side cache, so
whichever of the two ran first decided whether the worker survived startup:
the worker came up on one run and exited on the next, and when it exited,
optimization stayed off and the worker's local API never answered. The
directory is now created before the worker is started, owner-only, at
whatever location `Cache.VolumePath` selects; a directory that already
exists is left exactly as it is. No configuration change is required.

Fixed: image optimization for a lossy WebP source on a desktop-class request
no longer decodes the source image twice when only the original-format
variant is served. The optimization pass now reuses the decode it already
performed, halving the decode work on that path; optimized output is
unchanged. (#1407)

Fixed: a URL whose optimized variants were evicted from the cache while the
optimizer still remembered processing them is no longer skipped forever.
Previously, every renotification for such a URL was dropped as "already
processed" without checking that anything servable remained, so the front
end kept falling through to the unoptimized original with no path back.
The optimizer now validates a dedup hit against the cache and, when
nothing servable remains for the URL, forgets the stale entry and
reoptimizes; these recoveries are visible in a new `dedup_healed`
counter on the stats endpoints. A family with nothing servable is not
always a lost one, though: several paths record a terminal decision
while writing nothing servable (a deterministic CSS or JS minify
failure, an integrity-pinned URL, an oversized image), and a decline
tombstone is written when ANY slot declines, so its presence alone does
not prove a family is empty by decision. The reoptimization is therefore
bounded to at most once per URL per ten seconds rather than forbidden
outright: a changed source is still picked up, while a terminal decision
cannot turn into a per-request re-optimization loop. Deferred heals are
visible in a new `dedup_heal_rate_limited` counter on the stats
endpoints.

Fixed: an origin-content refresh can no longer rebuild a URL's optimized
variants from superseded bytes. When the refreshed origin had not (yet)
been recorded at the default cache slot, the refresh handling could keep
the optimizer's own previous output there and reuse it as the source for
the rebuilt variants, republishing stale content as freshly optimized.
The refresh now keeps that slot only when it holds a genuine origin
recording, and otherwise defers the rebuild until the fresh content
arrives; these deferrals are visible in a new
`origin_refresh_rebuild_refused` counter on the stats endpoints.

Added: a Debian package for the standalone optimizer daemon
(pagespeed-optimizer). tools/packaging/build-optimizer-deb.sh wraps a built
worker binary into a versioned .deb carrying a hardened systemd unit, an
/etc/default/pagespeed-optimizer conffile for overrides, and maintainer
scripts that enable and start the service on install, stop it on removal,
and remove its state directory only on purge. The package also ships the
C API client library (libpagespeed.so) in the multiarch libdir with an
ldconfig refresh, so a serving module can bind the daemon by soname out of
the box, and the unit's cache path is an extensionless stem the serving
module can actually locate (the daemon derives the physical volume name by
inserting a generation/geometry suffix before any extension) — without
either, module integrations silently fell through to serving unoptimized.
The package depends only on glibc (floor derived as the max
across both shipped ELF objects); the C++ runtime is linked statically by
the build's release toolchain. An RPM sibling
(tools/packaging/build-optimizer-rpm.sh) packages the same payload for
EL hosts with the same derived floor, version tripwire, and self-test
discipline. (#1392, #1399)

Fixed: building the worker from source with a host GCC toolchain now works.
The switch-fallthrough annotation degraded to a no-op outside clang (GCC then
correctly refused the unannotated fallthrough); two locals crossing setjmp in
the PNG/JPEG conversion paths were not volatile, so their values after a
libpng/libjpeg error longjmp were formally indeterminate; and three
const-qualified scalar casts tripped -Werror=ignored-qualifiers. All are
fixed for both toolchains; release binaries were unaffected. (#1388)

Fixed: on resized viewports, the original-format image slot for a lossy
WebP source is now re-encoded at the viewport dimensions using the
request's own quality settings (Save-Data reductions included), instead
of a second full-size re-encode of the origin under the resized variant
id -- and that re-encode is bound to the same quality-verification
verdict as every other path: a candidate that fails verification is
declined and the original bytes are served. PNG keeps its full-size
stream optimization (re-encoding would un-palette palettized sources)
and GIF is carried verbatim; lossless WebP sources remain untouched.
(#1380)

Fixed: a failure inside the quality-verification metric itself is no longer
recorded as a catastrophic quality measurement. Metric errors are now reported
on their own channel, so an affected variant is declined as unmeasurable on
every format arm instead of shipping without a verdict, and a decline no
longer cites a score that was never produced. (#1382)

Fixed: the decoded-size limit for monochrome AVIF images now accounts for the
full-size color conversion performed during decoding, so an image sized just
under the limit no longer transiently allocates about three times that limit.
(#1382)

Fixed: an image variant refused by quality verification was also counted as
skipped-for-no-savings when its original-format slot stayed empty, overstating
both counters; the refusal is now counted only once. (#1382)

Added: variants refused by quality verification are now remembered per source
image, so repeated cache notifications for an image no longer re-run the full
optimization attempt ladder for a variant that was already refused and never
stored. The skip is visible in a new `ssimulacra2_decline_tombstone_hits`
counter, and a changed source image retries its variants immediately. (#1382)

Fixed: re-optimizing a lossy WebP image in its own format is now bound to
the same quality-verification verdict as the format conversions. This
path previously accepted its result on the size test alone, so a
re-encode that failed verification -- including catastrophically low
scores -- could replace the original; it is now declined and the original
bytes are served instead. Lossless WebP sources remain untouched, and
JPEG's accept-at-the-cap behavior is unchanged. Update recommended where
quality verification is enabled. (#1385)

Fixed: image decoding no longer terminates the process on input it
cannot decode. A truncated PNG — or any undecodable bytes offered to a
format's decoder — now fails cleanly and is rejected instead of crashing
the worker. Update recommended: any deployment that serves images from
untrusted sources was exposed to process termination on malformed input.
(#1371)

Fixed: a stored image variant is now bound to its quality-verification
verdict. When the optimizer's SSIMULACRA2 check measures a WebP or AVIF
candidate below the configured acceptance floor — including
catastrophically low scores, which are legitimate verdicts — the variant
is declined instead of stored, and serving falls back to the remaining
variants and the original. A candidate whose quality cannot be measured
at all (a failed decode-back, or a pixel layout not comparable with the
source) is declined on every format arm rather than shipped unverified —
previously this fired for every monochrome image. Among competing encode
attempts, the one closest to the acceptance band is the one stored, and
the shipped attempt's encoder setting is what gets recorded. Declines
are counted in a new `ssimulacra2_declines` counter — a decision, not an
error. (#1381)

Fixed: an image whose pixel decode fails — some GIFs, for example — is no
longer stored only under a format-specific variant it was never converted to.
Its bytes now go to the original-format variant, which every client can select,
so such an image is served from cache instead of falling through to the origin's
copy for every client that does not advertise that format.

A counter, `image_unconverted_fallthrough`, now records each such refusal —
"there was nothing to convert" was previously indistinguishable from "the
optimizer ran and could not win", which is why this went unnoticed. (#1374)

Fixed: lossy WebP images are optimized rather than passed through. A WebP
origin encoded above the quality this pipeline targets was previously served as
it arrived, on the assumption that a WebP is already optimal; it is not, and
such an image now re-encodes. The result is kept only when it is strictly
smaller than the origin — the same rule JPEG and PNG already get — so an image
the encoder cannot beat is still served untouched, and a *lossless* (VP8L)
origin keeps the old passthrough, because every WebP encoder here is lossy and
a size gate cannot see a fidelity change. Lossy images that merely carry an
alpha channel are optimized like any other.

Reachability, stated precisely: the optimized bytes are stored at the variant a
WebP-negotiating client selects, so that is who receives them. A client whose
`Accept` names AVIF negotiates to the AVIF variant, finds none for a WebP
origin, and is served the origin's own bytes rather than the smaller WebP
sibling it also accepts — the selection inversion tracked in #1376, which is
where the remaining gap lives. (#1375)

Fixed: a request that sends no `Accept` header is now classified as `*/*`,
per RFC 9110 §12.5.1. It was the only request shape that resolved differently
from the wildcard it stands for, and the effect was that such a client was
served the original of every resource whose optimized variants all sit at
converted formats, instead of an optimized one. (#1377)

Fixed: a stylesheet with an invalid value in a complete longhand family no
longer loses the whole family through minification. CSS drops one declaration
for an invalid longhand but every declaration the shorthand would have set for
an invalid shorthand, so collapsing `padding-top/right/bottom/left` around a
typo — `padding-right:red`, a mistyped unit, a malformed `calc()`, a colour
that is not one, an unknown `overflow` keyword — turned one ignored declaration
into the loss of all of them. The collapse now checks each member value against
what that longhand accepts and declines the collapse otherwise, so the typo
costs exactly what it costs a browser. The check is per longhand, so a negative
`padding` or `border-width` — invalid, and previously collapsed — is declined
too, while a negative `margin` still collapses.

This is not free on well-formed CSS: a family the check cannot positively
recognise is left as longhands, which costs a few bytes. The complete list of
value shapes that no longer collapse is: math and environment functions
(`calc()`, `min()`, `max()`, `clamp()`, `env()`); `url()` values; colour
functions other than `rgb()`/`rgba()`/`hsl()`/`hsla()`, such as `color-mix()`
and `oklch()`; the slash-alpha (`rgb(0 0 0 / 50%)`) and `<angle>`-hue
(`hsl(120deg …)`) colour forms; the modern space-separated colour form
(`rgb(255 0 0)`); and numbers in scientific notation. Plain
`rgb()`/`rgba()`/`hsl()`/`hsla()` colours — with a well-formed comma-separated
argument list — and container-query units (`cqw`, `cqi`, …) do collapse. (#1378)

Workbench: the operator surface now names and explains the three
notify-rejection counters added by PR #1314 — `rejected_version`
(version skew between components), `rejected_malformed` (unparseable
notifications), and `rejected_sentinel` (reserved sentinel name). The
metrics page shows human-readable descriptions for all six notification
counters.

Fixed: ASP.NET Core middleware read-back now honors the true origin-revalidation
signal via `ReadResult.OriginCcFlags` (PS_CC_ORIGIN_* bitfield). The middleware
write path persists origin Cache-Control state using `ps_parse_cache_control`, so
cache entries carry the correct revalidation requirement and aggressive-mode
`stale-if-error` is properly suppressed when the origin requires revalidation.
For a private cache (in-process middleware), only `no-cache` and `must-revalidate`
trigger revalidation; `proxy-revalidate` and `s-maxage` are ignored per RFC 9111
§5.2.2.9-10. (#772)

Fixed: `ps_cache_stats` now fills only the caller-declared struct prefix and
reports the bytes written in `out->struct_size`. An out struct whose
`struct_size` is unset or smaller than the size of the first field is rejected
with `PS_ERR_INVALID_ARG`. Previously the call cleared and filled the
library's own size of the struct regardless of the caller's — harmless while
caller and library share the same header, but an overrun for a caller built
against a smaller, older definition of the struct once the library's grows.
(#1304)

Changed: the nginx serve path now re-validates a cache HIT's selected image
variant against the request's negotiated capability mask immediately before
serving, as a second, independent layer behind variant selection. Selection
already refuses a format-incompatible variant (the WebP/AVIF fix above), so
this check changes nothing a correctly-functioning selector hands down: a
stored Original remains the universal fallback, stored SVG remains universal,
and an exact format match serves exactly as before. Should a selector
regression or a differently-scored peer ever hand down a WebP or AVIF variant
the request's mask does not name, the variant is now refused at the seam —
the request falls through to re-optimization exactly as on a cache miss, and
a WARN log names the URL with the stored and request masks. No counter was
added: the shared stats file's layout is version-pinned and its reserved
anomaly counters belong to a different writer, and this event should never
occur.

Added: the C API publishes `PS_FLAG_ORIGIN_HEADERS_NOT_REPRODUCIBLE`, a
stored-entry flag a front end sets while recording a response whose headers
include something no later serve can reproduce. Until now that knowledge was
lost at the moment it was learned: the question can only be answered with the
origin's complete header set in hand, and on a cache hit those headers are
gone. A serve path was therefore left with two options, and no way to tell
which one it was in — answer from the entry and drop headers the origin sent,
silently, or give up optimizing the whole class.

With the flag on the entry it has a third: serve optimized where the headers
are reproducible, which is the large majority of responses, and fall through to
the plain response where they are not. Falling through is visible and
measurable; dropping a header is neither. `ps_headers_sidecar_classify` already
answers the question a writer sets the flag from, so no new classification is
involved.

The flag is advisory. It records what the origin sent and gates nothing: a
marked response is stored, scored, optimized and expired exactly as an unmarked
one is, and a front end that does not set it behaves exactly as before. It sits
on the entry the writer stamped — the optimizer's own variants are written with
their own flags and do not carry it — so a serve path reads it back from that
entry by id.

One effect reaches the wire, for a front end that serves marked entries: the
weak `ETag` of a hit covers the flag, so a marked entry does not revalidate
against an unmarked one, which is correct because the two are not served the
same way. Nothing in the shipped engine serves marked entries today, so no
existing deployment sees it. API version 1.7 → 1.8; additions only, so existing
callers and binaries are unaffected.

Fixed: a request whose `Accept` header advertised no image format at all could
be answered with a WebP or AVIF variant it never said it could decode. Variant
selection hard-disqualified a transfer-encoding mismatch but treated an
image-format mismatch as merely a low score — and a family holding only WebP
and AVIF variants (exactly what a resource stored as a durable original
produces, since the stored original itself is never selectable) had no
format-compatible member to outscore them. Worse, the WebP and AVIF entries
tied at exactly the same score, so which undecodable format the client
received depended on cache listing order.

Format mismatches are now disqualified the same way encoding mismatches are: a
stored WebP or AVIF variant is served only to a request whose negotiated mask
names that format, with the original format remaining the universal fallback
and SVG — which the optimizer only ever stores for content it produced itself
— unchanged. When no variant in the family is compatible, selection returns
nothing and the request falls through to re-optimization, the same as a cache
miss. The disqualify is deliberately strict in one direction: a client that
sent `image/*` or `*/*` and could in fact decode a stored AVIF may now miss
the cache where it previously hit, because the negotiated mask cannot prove
that acceptance — a re-optimization is the safe cost, undecodable bytes were
not. Equal-scoring alternates also no longer resolve by listing order: ties
break toward the system's own format preference (AVIF over WebP over
Original, the order `Accept` negotiation itself uses), then toward the
numerically larger variant id, so the same family answers every listing order
the same way.

Fixed: a front end that stores a response as a durable original — the storage
class holding the bytes the origin sent — and then notifies the optimizer now
gets that resource optimized. Until now it got nothing, and got it silently: the
notification was accepted, the optimizer looked for something to work on, found
nothing it was allowed to use, and returned. Nothing errored and nothing was
logged that distinguished it from a resource with no cache entry at all, so what
an operator saw was a cache filling up and an optimizer that never produced
anything.

The cause was the interaction of two behaviours that are each correct. Stored
originals are never returned by ordinary cache selection — that is the guarantee
that keeps a stored copy of the origin's bytes from ever being served in place
of an optimized variant — and the optimizer was looking for its input through
that same selection. It now asks for the stored original deliberately, by name,
which is how the class was always meant to be read, and only after ordinary
selection has found nothing usable. Anything already being optimized is
optimized from the same input as before; nothing that was preferred as an input
is preferred any less.

The guarantee itself is unchanged and unchanged in scope: no request, of any
shape, is answered with a stored original by ordinary selection, before or after
the optimizer has used one as input. Nor does using one as input change how long
its bytes may be used: an optimized variant built from a stored original carries
that original's origin caching state verbatim, so it goes stale exactly when the
original would have. The existing refusal to optimize a resource whose origin
negotiates on `Accept` also still applies, and now reads that marker off a
stored original as well, so the refusal cannot be escaped by storing one.

What this covers is the resource the notification names, and the sub-resources
optimizing a page pulls in — a page's external stylesheets, `@import` targets,
and the images it measures — are NOT covered: those still resolve through
ordinary selection only. On a front end that stores nothing but durable
originals, a page's external stylesheet therefore reads as absent until that
stylesheet is itself recorded and notified, and until then the page is
re-optimized on its cooldown rather than settling. It does settle once each
sub-resource has been through the optimizer, because the optimizer's own output
is an ordinary cache entry. Widening the remaining reads is a separate change.

The statistics surface gains `source_reads_from_durable_original`, which counts
the inputs that came from the stored original rather than from ordinary
selection. It reads zero on a deployment whose front end stores ordinary cache
entries, and tracks the notification rate on one that stores durable originals —
which is the distinction the logs could not previously make.

Fixed: re-recording a sentinel entry — the content hash rewritten when a page's
origin bytes change, the `/llms.txt` pair refreshed on its TTL, the agent
markdown variant re-rendered on refresh — no longer leaves the superseded copy
linked under the same id. Every such refresh used to add one node to the URL's
alternate chain while reads kept finding the newest, so nothing looked wrong
until the chain reached the storage layer's traversal ceiling — at which point
the whole key stopped accepting alternate writes and the URL silently lost every
cache class, not just the one that grew. A re-record now unlinks the previous
entry before writing its replacement, so a single writer per URL keeps one node;
concurrent writers for the same URL and id can still accumulate, bounded by the
chain ceiling and made visible in the log, until a later storage version makes
replacement unconditional. One consequence of replacing rather than adding: the
previous entry is removed when the write begins and the new one exists when it
completes, so a write abandoned in between leaves the URL without that entry
until the next store — which reads as an ordinary miss, never as wrong bytes.

Added: the C API publishes `PS_FLAG_ORIGIN_VARIES_ACCEPT`, the stored-entry flag
that records "the origin negotiates on `Accept` itself", together with
`ps_vary_varies_accept` — the predicate that answers whether a response's `Vary`
calls for it. A writer storing a durable original MUST set the flag when that
predicate says so. The optimizer refuses to derive variants from an entry
carrying it, and refusing is the only correct outcome: the stored copy is
whichever representation the first requester's `Accept` elicited, so a variant
family derived from it would be served to clients that asked for something else.
The flag is the entire record of that decision, because on a cache hit the
origin's own `Vary` is gone.

This closes a gap rather than adding an option. The obligation existed and the
optimizer already honoured the flag, but there was no published constant to set
and no exported way to compute it, so a writer using only documented API could
not comply — and the omission is silent, which is why it is called out here
rather than left to the reference. `ps_vary_varies_accept` is the second half of
the same verdict `ps_vary_uncacheable` already answered; both classify one value
once, so they cannot disagree. API version 1.6 → 1.7; additions only, so
existing callers and binaries are unaffected.

Added: the optimizer now publishes the size it opened its cache volume with, so
that another process opening the same volume can inherit that number instead of
assuming one. The volume's on-disk filename is derived from its geometry, which
means a second process opening the same directory with a different size does not
collide with the optimizer and does not fail — it quietly creates and uses a
different file, shares nothing, and runs a permanently cold cache, with no error
on either side. The only way to be sure two processes are looking at the same
cache is for the second one to be told the number rather than guess it.

The size appears in the shared configuration file the optimizer already writes,
and the C API exposes it as `ps_read_shared_config_volume_size`. A caller that
gets 0 back is being told the size is not known — no configuration file, an
unreadable one, or one written by an older optimizer — and the documented
answer to 0 is to decline to open the volume, not to substitute a default,
because substituting a default is exactly what produces the second cold cache.
Nothing existing reads the new value: the bundled front end resolves the file a
different way and is unaffected.

The shared configuration's schema version deliberately did not move. Its version
gate is a reader-side "I cannot read this at all" — a reader seeing a higher
version discards the entire file and falls back to built-in defaults for every
setting in it — and unknown keys are ignored by design, so every already
installed reader keeps working unchanged. Raising the version to announce an
optional key would have degraded all of them in exchange for announcing
something none of them consult.

The C API also gains `ps_cache_config_init_sized`, which fills the cache
configuration structure while writing no byte past the size the caller states it
owns. The existing `ps_cache_config_init` is not size-aware — it writes the
structure as *this* library defines it, which overruns a caller compiled against
an older, shorter definition before that caller can check anything. Callers that
may meet a newer library should prefer the sized form; `ps_cache_config_init` is
unchanged and keeps working for callers whose definition matches.


Added: the notification protocol and the C API now carry the options a request
resolved to. A module in front of the optimizer resolves its own configuration
per request — globals, per-host, per-directory, per-request overrides — and
until now none of that reached here at all.

A notification may now carry that resolved configuration as a value, together
with a signature over it. The value is carried, never interpreted: nothing in
the optimizer merges configuration, inherits from it, or reads policy out of it.
The signature is checked byte for byte against the value it arrived with, on
every notification that carries one. That check is what it is for: a sender and
this optimizer that have drifted apart in how they render a configuration find
out on the first notification rather than never.

What the optimizer then does with an accepted context is worth stating plainly,
because it is less than the field's name suggests. The work is done and stored
under the default context, whatever context named it. That is not a shortcut. On
this surface optimized output is a function of the resource and of the request —
the client's capabilities, the content type, whether the request was an entitled
agent request — plus this optimizer's own configuration, which a notification
cannot reach. No value a module resolves per request reaches a rewriter here, so
two requests that resolved to two different configurations cannot produce two
different optimized artifacts, and one stored artifact is the correct answer for
both of them. Splitting the cache by a name that separates nothing would turn
one warm cache into several cold ones and buy nothing. Requests that supply no
options context, which is every deployment shipping today, are unaffected in
every respect and key byte for byte as they always have.

An options context that arrives from a format this release does not read, with a
malformed signature, or with a signature that does not match its own contents is
refused: the notification is dropped before anything is read or written, the
resource it named is served without optimization that time round, and the
refusal is counted in `rejected_option_context` and reported with a rate-limited
log line naming which of those it was. An oversized payload is refused a layer
earlier, as a frame this release cannot accept, so it is counted in
`rejected_malformed` rather than with the three above — and the sending side
refuses to put one on the wire in the first place.

The statistics and metrics endpoints carry the other half too:
`accepted_non_default_option_context` counts notifications accepted while naming
a configuration other than the default one, which is how a deployment sees that
its front end is resolving and sending contexts at all, and where that work is
landing.

The notification protocol version moved with the field. Version skew between a
module and this optimizer therefore behaves the way it always has: a
notification from a peer speaking another version is refused whole and counted,
the resource it named is served without optimization that time round, and
nothing is written. That is deliberately the outcome rather than reading the
part of the message that looks familiar, which would mean acting on fields whose
meaning is guesswork.

The C API gains `ps_notify_worker_ex`, which takes every parameter
`ps_notify_worker` takes plus the agent-request bit and the options context, and
`ps_option_context_signature` for computing a signature over a canonical
payload. `ps_notify_worker` is unchanged and keeps working. Exporting the
signature function is deliberate: every consumer that declares an options
context has to produce byte-identical signatures for byte-identical payloads
indefinitely, and a consumer that reimplements it and drifts by one byte has
every notification it sends refused.

Fixed: a resource whose origin negotiates on `Accept` is now cached and served
faithfully, and is excluded from optimization. An origin that answers a
request with `Vary: Accept` is telling every cache in front of it that IT
chooses the representation from what the client asked for. Until now that
declaration was accepted for storage and then ignored twice over.

It was ignored on the way in. The response was cached and also queued for
optimization, and the optimizer worked from whichever representation the
FIRST visitor's `Accept` happened to elicit from the origin. Everything
derived from it was therefore derived from one arbitrary visitor's
negotiation result, and later visitors — including ones whose `Accept` would
have asked the origin for something else — were served from that capture.
Such a response is now stored exactly as the origin sent it and is never
handed to the optimizer, the same treatment a response marked `no-transform`
already received. The entry records the reason, so a later request can tell a
resource that was deliberately left alone from one that has not been optimized
yet. Note the scope: this affects only resources the origin itself declares as
Accept-negotiated. Ordinary resources are optimized exactly as before, and
image format selection on our own side is unchanged.

It was ignored on the way out. A response served from cache is rebuilt from
the entry, at which point the origin's headers are long gone — so an origin
`Vary: Accept` on a stylesheet or a script was dropped from the response
entirely, while the same response passing straight through carried it. A
shared cache or CDN sitting between the install and its visitors then stored
that response keyed without `Accept`, and could hand one visitor's
representation to a visitor who asked for something else. Responses served
from cache now carry `Accept` in `Vary` whenever the entry records that the
origin negotiated on it. This is deliberately not applied across the board:
declaring `Accept` on every stylesheet and script would multiply the number of
copies every downstream cache keeps of resources that do not vary at all, so
it is declared only where the origin actually asked for it.

Fixed, separately and with wider reach than the above: an expired resource is
now re-cached after it is refreshed. The serving stage attached its own `Vary`
to the response before it was known whether the response would be served from
cache or fetched from the origin. On an expired resource it was fetched, and
the header went out with the request and came back attached to the origin's
reply, where the cache read it as though the origin had sent it. For images
that value names a field the cache deliberately refuses to store on, so the
refreshed image was judged uncacheable: it was fetched from the origin again
on the next request, and again on the one after, and was never re-optimized.

This reached images whose origin does not support conditional requests, or
whose content had changed — that is, any refresh answered with a full
response. Images from an origin that answers `304 Not Modified` were never
affected, because that exchange never consults the header in question. The
header is now attached only to responses actually served from cache.

Operators should expect a one-time revalidation for affected resources.
Entries recorded as Accept-negotiated carry a different entity tag from ones
that are not, because the two are served with different downstream cache
keying and are not interchangeable. A resource whose origin starts or stops
sending `Vary: Accept` therefore costs each visitor one full response, once,
after which conditional requests resume as normal.

A resource that was already cached and optimized before its origin began
sending `Vary: Accept` is handled too, and it is the case worth calling out
because it is the one every existing install is in. The copies built while it
was an ordinary resource are discarded rather than left in place — they would
otherwise keep being served in preference to the origin's own representation,
since a compressed copy is a better match for most visitors than an
uncompressed one. Recovery costs one origin fetch and happens the first time
the resource is refreshed after the origin changes.

The reverse direction works too: an origin that stops sending `Vary: Accept`
releases the resource back into optimization the next time it is refreshed.

Unchanged in both directions: a `Vary` this cache cannot key on — `Vary: *`,
or one naming a field such as `Cookie` or `Origin` — is still refused
outright and the response is served straight through without being stored, and
an `Accept` appearing beside such a field does not soften that refusal. Cache
entries written by earlier versions are read exactly as before; the record
this change writes uses space the entry format already reserved, so no cache
needs to be rebuilt.

Changed: version skew between the optimizer daemon and the components that
notify it is now reported instead of being silently absorbed. Notifications
have always carried a protocol version, and one carrying an unexpected version
has always been refused rather than half-read — which is the safe direction,
because acting on a message you cannot read is how a cache gets a wrong entry
written into it. What was missing was any way to tell that this was happening:
a refused notification looked exactly like a site that simply never warms up.
Refusals are now counted by cause, and a refusal caused by a version
disagreement is logged with both versions named, so the fix is readable off the
line. Three new counters appear on the statistics and Prometheus surfaces:
`rejected_version`, `rejected_malformed`, and `rejected_sentinel` (respectively:
a sender speaking another protocol version, a truncated or corrupt message from
a sender that agrees on the version, and a message naming a reserved cache
entry class that is not a valid notification trigger). The log line for a
version disagreement is rate-limited to one per minute per sending version, so
a misconfigured sender cannot flood the error log.

Added: a health check for the shared configuration file that the daemon writes
and the server module reads. If that file declares a schema version the running
build cannot read, the file is not parsed at all and the build falls back to
its compiled-in defaults — the install keeps serving and keeps optimizing, but
it does so on defaults rather than on the settings in the file. Until now that
happened silently outside the server module, which meant an install could run
for a long time in a configuration nobody had chosen. It is now reported the
moment it is observed, with both the file's version and the build's version
named and a statement of what is in effect instead, and `/v1/health` reports
`shared_config_version` as failing (overall status `degraded`) for as long as
the process has seen the mismatch. Operators running a matched set of
components will see no change.

Added: the cache gained a storage class for a response's request-independent
headers. A cache entry has always reproduced the headers the cache itself
needs — `Cache-Control`, `Content-Type`, `Content-Length`, `ETag`,
`Last-Modified`, `Expires` — and anything else the origin sent was not
reproducible from a stored entry, so serving such a response optimized would
have meant serving it with a header removed. Those responses were therefore
left alone. This class is what removes that obstacle: a per-URL block holding
the request-independent headers verbatim, exactly as the origin sent them, so
that a response can later be served optimized with its headers intact.

As with the durable-original class above, the storage and the API to use it
land first: nothing in the engine writes or serves these blocks yet, and no
serving behaviour changes in this release. What ships is the class, its
admission rules, and the C API an embedder uses to store one — so that a cache
written now is one a later version can serve from.

The headers kept are `Content-Security-Policy` (see below),
`Access-Control-Allow-Origin`, `X-Content-Type-Options`, `Referrer-Policy`,
`Cross-Origin-Opener-Policy`, `Cross-Origin-Embedder-Policy`,
`Cross-Origin-Resource-Policy`, `Permissions-Policy`, and the origin's own
`Vary` string. The list is closed and is not configurable, deliberately: a
header whose value depends on who is asking must never be replayed to the next
client, and that is not a per-deployment judgement. A response carrying
anything outside the list is still served plain — correctly, just not
optimized in place — and a count of those is kept in-process so the size of
that class can be observed.

A `Content-Security-Policy` carrying a nonce is never stored, and a resource
whose CSP carries one is never optimized in place. A nonce is per-response by
construction: replaying it to the next visitor would defeat the policy it is
part of. The detection is deliberately broad — a policy that merely mentions
`nonce-` anywhere is treated as carrying one — because the cost of being wrong
in that direction is one resource served as it always was, and the cost of
being wrong in the other is a security policy quietly disarmed.

Stored blocks are never served by ordinary cache selection: a block of headers
is not a representation of a resource and no request is ever answered with one.
A read always returns the most recent block. Where a single writer stores for a
URL, a later response replaces the block rather than adding to it; where
several writers store for the same URL concurrently, superseded blocks can
accumulate until a later version of the storage layer makes replacement
unconditional. The accumulation is bounded and logged rather than silent.

For embedders: `ps_cache_write_headers_sidecar` (PS_API 1.4) offers a
response's complete header set for storage, and `ps_headers_sidecar_classify`
answers the same admission question with no cache involved. You pass the whole
header set, not a curated one — the call is the gate, which is also why
`ps_cache_write_sentinel` refuses this entry's id. A refused response is not an
error: the call succeeds, reports what it decided, and stores nothing. Read the
header notes before building on it: the same concurrent-purge constraint that
applies to writing originals applies here, replacement is scoped to a single
writer per URL, and a missing block must be read as "this response is not
optimizable" rather than as "optimized, with no headers".

Added: the cache gained a storage class for the ORIGINAL of a resource — the
bytes the origin sent, before any optimization — held as an entry of its own
rather than in the slot an optimized variant may later take. What it buys is
rebuilding: with the original still stored, a changed optimization setting can
produce new variants without fetching the resource from the origin again. The
engine does not populate this class yet; the storage and the API to use it land
first, so that a cache written now is one a later version can read.

How long a stored original may be used is the origin's decision, not a retention
setting: it is governed by the `Cache-Control` and validators the origin sent,
evaluated the same way every other cache entry is. When the origin's response is
refreshed, the stored original is dropped in the same operation as the variants
derived from it, so a rebuild can never mix new variants with superseded bytes.

Stored originals are never served by ordinary cache selection: no request, of
any shape, is answered with the origin's own bytes merely because a copy of them
happens to be stored. They are read deliberately, by the code that wants them.

Re-recording an original replaces it, and a read always returns the most recent
one. That replacement holds for a single writer per URL; several writers storing
for the same URL at once can leave superseded copies behind, bounded by the
storage layer's chain limit but costing volume, since each copy is a whole
response body, and the copies retained are the oldest ones, reclaimed only by
normal volume eviction — so serialise them if you store originals from more
than one process. A later storage version makes replacement unconditional with no change
on your side. Note also that the replacement is not instantaneous: because the
write streams, the previous original is removed when the write starts and the
new one exists when it completes, so a stream that is abandoned, that the
storage layer refuses at close, or that exceeds the size limit leaves the URL
with no stored original. That reads as a miss — a
re-fetch, never wrong bytes.

Capacity planning, worth doing before this class is in use: storing originals
adds roughly one further copy of each recorded resource, and for image-heavy
pages the original is often the largest object in its family. Our sizing
guidance is to plan for about 2.5x your current cache volume for a typical live
set and about 3x for an image-dominated site, with 1.5x to 3.2x covering the
site shapes we have looked at; your own mix is the better guide once the class
is in use. Under-sizing costs no correctness — the volume evicts as it always
has — but it costs hit rate, so raise the volume first.

Responses larger than 16 MB are not kept as originals — above that size the
copy costs more than the rebuild it saves. The limit is a fixed property of the
build: no configuration file or directive changes it. It is enforced while the
response streams rather than after it has been buffered, so an oversized
response never costs the memory the limit exists to avoid. A response over the
limit is simply not stored as an original; nothing else about serving it
changes. There is no operator-facing metric for these skips yet: the C API
reports each one at the call that skipped it, with the limit named in the error
message, and an aggregate count exists in-process for a future stats surface.

For embedders: `ps_cache_write_original` (PS_API 1.3) stores an original through
the C API, taking the same write parameters as an ordinary write, and
`ps_cache_read_alternate` with `PS_SENTINEL_ORIGINAL` reads it back. It is a new
entry point, so nothing existing changes; `ps_cache_write_sentinel` refuses the
original's id, because the class carries entry metadata and a size limit that a
raw sentinel write would skip. Read its header notes before building on it: an
original you write is not fenced against a concurrent purge of the same URL,
which is a constraint a producer has to close rather than assume.

Changed: a cache entry now also records the origin's `Cache-Control` header
verbatim, next to the parsed form it already kept, so that anything which has to
reproduce the origin's own directives has the bytes rather than a
re-synthesis of them. Two further per-entry fields are added and left unused for
now, in preparation for upcoming work.

Entries written by earlier versions are still read, unchanged. Entries written by
this version are NOT readable by an earlier one: a downgraded build treats them
as a miss and re-records, so the cache re-warms rather than a downgraded build
misreading anything. Plan a downgrade as a cold cache, not as a rollback with no
effect. In practice 2.1 also moves the on-disk cache format, so a 2.0 build
reopens its own pre-upgrade volume and never reads an entry 2.1 wrote (see the
cache-format entry at the top of this section); the rule stated here is what
applies wherever an entry-format skew does meet inside one volume.

Note for embedders that set `max_metadata_size` explicitly: its default rises to
878 bytes, derived from the largest metadata blob the format can now produce. A
ceiling below that does not truncate anything — it refuses the write whole, so
affected entries are silently never stored, which in production looks like a
cache that never warms. Two ways to be affected, not one: every entry grows by
10 bytes regardless of what the origin sends, so a pinned ceiling can start
losing entries that were previously just inside it even with no long headers at
all; and separately, an entry can now carry up to 256 bytes of origin
Cache-Control.

Also for embedders: `ps_cache_write_sentinel` now refuses sentinel ids that are
reserved for entry classes which do not exist yet, returning the invalid-argument
error. Ids that name no class remain writable. No shipped id changes behaviour —
every id the API documents as usable stays usable.

Added: the embedding C API can now record and read back an origin's caching
state, and can answer the caching questions itself. A cache write accepts the
origin's `ETag`, `Last-Modified`, `max-age` / `s-maxage` and Cache-Control
directives, and new accessors read them back from a cache hit; three new
entry points evaluate whether an entry is still fresh, assemble the
`Cache-Control` value to send with it, and decide whether a response carrying
a given `Vary` may be cached at all. Previously an embedder had to implement
RFC 9111 a second time to answer those, and two caches disagreeing about
whether the same bytes are fresh is not a difference anyone notices until it
is serving stale content. Nothing existing changed: the write parameters grew
by appending, so code built against the previous version keeps working
unmodified, and an embedder that sets none of the new fields gets exactly the
previous behaviour.

Note for embedders: the freshness and Cache-Control entry points take a
cache-scope field whose default (zero) is SHARED, matching a proxy — the
deployment these are primarily for. An origin-private integration, such as
in-process middleware serving one application, must set it to private, or
`s-maxage` and `proxy-revalidate` will be applied where they should not be.

Note for embedders storing responses that arrive through another cache: the
insertion time is now yours to supply, and it should be the time the origin
generated the response, not the time you stored it. A response that reached
you carrying `Age: N` was already N seconds old, and recording your own clock
instead grants it N extra seconds of apparent freshness — behind a CDN, on
every response. `ps_age_adjusted_insert_time` does the arithmetic; leaving the
field at zero keeps the previous behaviour of stamping the local clock.

Added: the library's C API gains a documented stability contract
(`lib/pagespeed/ABI.md`) and the checks that enforce it. A published
structure's layout is now pinned at compile time, so moving a field fails the
build on every platform; and a separate check fails the change if an entry
point disappears, if the exported set drifts from what the header declares, or
if the version number does not move the way the change requires.

Fixed: four C API entry points — the agent-negotiation helpers, the
agent-aware cache read, and the content-binding accessor — were documented and
built but never actually exported, so any attempt to call them from a
separately compiled program failed to resolve them at load time. They are
exported now.

Added: the shared serve-statistics file gains a serve-class and worker-load
block. The optimizer now records how busy its own work queue is — a running sum,
a sample count and a high-water mark — so a monitoring tool can report average
and peak backlog over any interval instead of guessing from a single poll. The
file also reserves counters for how each response was served (optimized, or
original bytes because the optimized copy was absent, still being produced,
declined, or a version mismatch was detected), plus a count of records the
optimizer could not interpret, so a gap in those figures is visible rather than
silent; they stay at zero until a front-end that classifies serves ships. Nothing changes about how requests are
served or queued: this block is observation only. Two library entry points are
added for reading and writing it, and no existing entry point changed.

Note for operators: this bumps the serve-statistics file version, which resets
its counters once on upgrade, exactly as previous versions of that file have.
The optimizer recreates the file automatically and now logs a warning naming
both versions when it does, so a front end left on the older version — which
stops recording until it is upgraded — is visible in the log instead of only as
flat counters.

Fixed: re-optimizing a JPEG could encode it at a higher quality than the
original was saved at, producing a larger file with no visible improvement —
detail the source already discarded cannot be restored by spending more bytes
on it. A JPEG re-encode is now capped at the quality detected in the source
image, and the perceptual quality check no longer raises quality past that cap.
Sources saved at a high quality, and conversions to WebP or AVIF, are
unaffected. `--no-quality-cap` turns the cap off and now takes effect;
`--quality-cap-margin` is still accepted but no longer raises the cap.

Fixed: AVIF image candidates were shipped without the verify-and-re-encode
quality check that guards the other formats — the quality verifier could not
decode its own AVIF output, so a badly degraded AVIF encode would ship instead
of being caught and re-encoded at higher quality. AVIF candidates are now
decoded and verified like the other formats, and a verification that cannot
run now logs a loud warning instead of passing silently. Enabling the AV1
decode path also makes origin-served AVIF decodable and transcodable for the
first time (previously declined by construction); decode is capped at 50 MB of
pixels and runs in the isolated worker process, not the webserver.

For embedders: PS_API 1.9 adds size-aware entry points `ps_html_config_init_sized`
and `ps_critical_css_config_init_sized`, completing the set alongside
`ps_cache_config_init_sized`. The three legacy initializers
`ps_cache_config_init`, `ps_html_config_init` and `ps_critical_css_config_init`
now write only their PS_API 1.8 prefix (48, 128, and 88 bytes respectively),
pinned so future struct growth forces a developer decision. Callers compiled
against older headers must use the sized entry points or pass a buffer large
enough for the current library's layout.
