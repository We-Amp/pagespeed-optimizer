---
title: 'Troubleshoot common issues'
description: 'Fix common mod_pagespeed issues: cache misses, images not converting to WebP or AVIF, the optimizer worker not processing, and socket diagnostics.'
order: 58
group: 'Operate'
menu: true
lastUpdated: 2026-12-27
---

Start with what you run:

- **The Apache, nginx or IIS module.** It sends `X-Mod-Pagespeed` or
  `X-Page-Speed`. Go to [Native module issues](#native-module-issues). If only the
  files at their own address stay unoptimized, see
  [Worker not processing content](#worker-not-processing-content).
- **Docker, Helm or ASP.NET Core.** It sends `X-PageSpeed`, without the second
  hyphen. `HIT` means the response came from the cache: the optimized variant, or
  still the original while the worker has not written one. `MISS` means it came from
  your origin. Look for your symptom below.

The worker's flags are in the [worker configuration](/docs/worker-configuration/);
the module's settings are in the [configuration reference](/docs/configuration/).

## Cache miss on every request

**Symptom:** Every response has `X-PageSpeed: MISS`, even for URLs that have
been requested before.

**Possible causes:**

1. **Cache file not shared.** The nginx module and worker must use the
   same cache file path. Verify that `DaemonVolumePath` in your nginx
   config matches the worker's cache (`--cache-dir` / `--cache-path`).

   **After an upgrade this is the first thing to check.** The worker's default
   paths are `/var/cache/pagespeed-optimizer/v4/cache` since 2.14.0
   (`.../v3/cache` in 2.5 through 2.13) and
   `/run/pagespeed-optimizer/notify.sock`, but your web-server configuration
   keeps whatever it was set to. A configuration still naming the
   `/var/lib/pagespeed-optimizer/...` paths makes the module attach to the
   abandoned cache and report the socket as **absent** — "start the optimizer worker" —
   while the optimizer worker is running perfectly well somewhere else. Repoint the
   directives and restart the web server.

   ```bash
   # Check nginx config
   nginx -T 2>/dev/null | grep DaemonVolumePath

   # Check worker process (in a container the process is factory_worker)
   systemctl status pagespeed-optimizer
   ```

2. **Permissions.** The cache directory and every file in it must be owned
   by the worker's user (`pagespeed` in the packaged install), mode 0660
   owner+group — and the nginx worker user must be in group `pagespeed`.
   Check:

   ```bash
   ls -la /var/cache/pagespeed-optimizer/v4/
   id www-data   # (or apache / nginx) — must list "pagespeed"
   ```

   Fix with (the module package's postinst normally does the join):

   ```bash
   sudo usermod -a -G pagespeed www-data
   sudo systemctl restart nginx   # group membership applies on restart
   ```

3. **Memory-mapped directory not enabled.** Both processes must open the cache
   with mmap directory sharing. This is automatic in the worker and nginx
   module, but if you see persistent misses, the processes may have separate
   in-memory directories. Restart both to re-sync:

   ```bash
   sudo systemctl restart pagespeed-optimizer
   sudo systemctl reload nginx
   ```

4. **Worker and module from different releases.** If the error log has a
   line starting `pagespeed: cache-directory generation mismatch`, the worker
   and the nginx module use different cache formats (typically one was rolled
   back, or the packages were upgraded separately). The module then serves
   with its cache off, so every response is a `MISS`. The line names both
   generations and which side is older. Install the optimizer the repository
   offers and upgrade or roll back both together, or run both containers from
   the same image tag; the module turns its cache
   back on by itself once they match. Check the current state:

   ```bash
   grep -E 'cache-directory generation|cache has moved' /var/log/nginx/error.log | tail -1
   grep cache_dir_generation /var/cache/pagespeed-optimizer/v4/pagespeed-shared.conf
   ```

   Or expose `$pagespeed_cache_generation` (`match`, `mismatch`, `retired`,
   `unknown`)
   in a log format or status location, see the
   [configuration reference](/docs/worker-configuration/#cache-directory-generation-check).

5. **Cache size too small.** If the cache is full, the oldest entries are
   overwritten to make room, and are gone before they can be served again. Check cache utilization via the management
   socket:

   ```bash
   echo "STATS" | socat - UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.mgmt
   ```

   Look at `cache.size` relative to your `--cache-size` setting. If they are
   close, increase the cache size.

## X-PageSpeed: MISS on every reload in Chrome

**Symptom:** In Chrome you keep seeing `X-PageSpeed: MISS` and the original
image on every reload, and you are not sure optimization is working.

**Cause:** Almost certainly nothing is wrong. Chrome DevTools open with
**Disable cache** ticked, or a hard reload (`Cmd/Ctrl+Shift+R`), both make the
browser send `Cache-Control: no-cache` on every request. mod_pagespeed honors
that by revalidating and serving the unmodified origin response
(`X-PageSpeed: MISS`) instead of a cached optimized variant. Real visitors do
not send `no-cache`, so they get the
optimized variant once the worker has written it.

**Fix:** Untick **Disable cache** (or do a normal reload) and the same image URL
is served from the cache with `X-PageSpeed: HIT`. Once the worker has written
the variant, the body is a smaller `image/webp` or `image/avif`. From the command line, request without the
no-cache header to see the variant directly:

```bash
curl -sI http://localhost:5050/hero.jpg -H 'Accept: image/webp'
```

## Worker not processing content

**Symptom:** The cache has original content (`X-PageSpeed: HIT`) but images
are not transcoded, CSS/JS are not minified, and no optimized variants appear.

**Possible causes:**

1. **Worker not running.** Verify the worker process is active:

   ```bash
   # systemd
   sudo systemctl status pagespeed-optimizer

   # Docker
   docker compose ps worker
   ```

2. **Socket path mismatch.** The worker writes its socket path to
   `pagespeed-shared.conf` (next to the cache file), which nginx reads
   automatically. Verify the shared config file exists and contains the
   correct socket path:

   ```bash
   # Check the shared config and socket file
   cat /var/cache/pagespeed-optimizer/v4/pagespeed-shared.conf
   ls -la /run/pagespeed-optimizer/notify.sock
   ```

3. **Socket permissions.** If the socket exists but nginx cannot connect,
   the nginx worker user is almost certainly not in group `pagespeed` (the
   socket is 0660 `pagespeed:pagespeed` by design — never world-writable).
   The worker's log distinguishes "permission denied" from "socket absent";
   the fix is the group join plus a web-server restart.

4. **Content type disabled.** The worker may have processing disabled for
   specific content types. Check for `--disable-html`, `--disable-css`,
   `--disable-js`, or `--disable-image` flags in the worker's startup command.

5. **Content too large.** The worker silently skips content exceeding size
   limits. Check worker logs for "too large" warnings:

   ```bash
   sudo journalctl -u pagespeed-optimizer | grep "too large"
   ```

   Increase limits with `--max-html-size`, `--max-css-size`, `--max-js-size`,
   or `--max-image-size` as needed.

## Stylesheets or images are left out {#files-left-out}

**Symptom:** With the Docker images or the Helm chart, a page gets no critical CSS
from its external stylesheets, or `@import` rules are not flattened. If only the
`width` and `height` of images are missing, see
[Image dimensions](/docs/worker-configuration/#image-dimensions).

Before the worker uses a stylesheet or image for a page, it requests that file from
your site, to confirm that every visitor may have it. The worker log says when it
leaves a file out:

- **`not confirmed as served to anonymous clients`:** the worker could not request
  the file or got no usable answer.
  - nginx does not know the host name of the page, for example with
    `server_name _;`. See [The name of your site](/docs/browser-analysis/#site-name).
  - Visitors use a port in the address that nginx itself does not listen on, for
    example with `-p 8080:80`. Then only `--host-alias` with that port helps.
  - The name does not resolve inside the worker's container, or your site does not
    answer within 3 seconds.
  - The answer is a redirect, for example from HTTP to HTTPS.
  - The file is on another host than the page, such as a CDN. The worker never
    requests those, so for them this line is normal.
- **`not served to anonymous clients`:** your site answered, but not with a file for
  every visitor. The worker sends a `HEAD` request without cookies or a login. The
  worker accepts only status 200. It refuses an error status such as 401, 403 or
  404, and an answer with `Set-Cookie`, with `Cache-Control: private` or
  `no-store`, or with a `Vary` that names anything but `Accept-Encoding`.

:::next-release{after="2.14.0"}
The worker logs one line when it leaves out a stylesheet because nginx does not know
the name of your site. It starts with `The web server does not know` and says what to
set.
:::

## ASP.NET Core dashboard shows zeros

**Symptom:** The Dashboard shows zeros and nothing moves in DevTools when using
the ASP.NET Core middleware.

**Cause:** Almost always worker coordination. On ASP.NET Core releases before
2.0.14, `Worker.SocketPath` could default to a value that left the middleware
and worker unconnected, so no optimized variants were built and the Dashboard
stayed at zero. From 2.0.14 the default is an auto-resolved per-process socket
with coordination on, so the minimal `AddPageSpeed()` + `UsePageSpeed()` setup
works with no `Worker` config.

**Fix:** Upgrade to 2.0.14+ and confirm you have not set `Worker.SocketPath` to
`null` or `""` (either disables coordination and logs a startup warning) or
`Worker.AutoStart` to `false`.

One thing that is _not_ a fault: unlike
[the 1.x `.pagespeed.` URL scheme](/pagespeed-markers/#pagespeed-url), 2.0 does not
rewrite URLs into those links — the HTML stays clean and the original URL serves
optimized bytes through content negotiation, so you will not see new asset URLs in the
page source. To verify it is working, request a content route and check for
`X-PageSpeed: HIT`:

```bash
curl -i http://localhost:5050/
```

Then confirm transcoding on the same image URL — the following should return a
much smaller `Content-Type: image/webp` response with `Vary: Accept`:

```bash
curl -sI http://localhost:5050/hero.jpg -H 'Accept: image/webp'
```

A full walkthrough is in the
[getting-started guide](/docs/aspnet-getting-started/#verify-the-install).

## Admin console savings total reads lower after updating

**Symptom:** After updating, the [admin console](/docs/admin-console/)'s
savings total reads lower than before, or the console shows only a total with
no split.

**Cause:** Expected, not a regression. The console now shows how much of the
saving on responses served from the optimizer's cache came from compression
applied by mod_pagespeed and how much from its optimization; your web server's
own compression on other responses is not counted. The two parts, plus a share
not yet attributed, add up to the total saving. The total now counts HTML that
the optimizer makes larger, for example by inlining above-the-fold CSS or
adding preload hints; earlier versions counted that as zero, so the total can
read lower than before without anything optimizing less.

**Fix:** Nothing to fix. After the update the caches start cold, so the split
fills in as pages are re-optimized; until then the console shows the total
only.

## Images not converting to WebP/AVIF

**Symptom:** Image requests with `Accept: image/webp` still return a JPEG or PNG.

**Look at the size first.** If the image is smaller than your own file, this is not a
fault: the WebP was not smaller, so you get the optimized JPEG or PNG.

**Possible causes when the image is unchanged:**

1. **Worker has not processed yet.** After the first request (cache miss), the
   worker optimizes asynchronously. The first few requests may serve the
   original. Wait a moment and request again.

2. **Image too large.** Images larger than `--max-image-size` (default 10 MB)
   are skipped. Check worker logs:

   ```bash
   sudo journalctl -u pagespeed-optimizer | grep "Image too large"
   ```

   The worker also doesn't convert an image that takes more than 50 MiB once
   decoded, about 17 megapixels without transparency. AVIF originals
   are served as they are.

3. **Image transcoding disabled.** Verify `--disable-image` is not set.

4. **Transcoding failed.** Some images (corrupted, unusual color profiles,
   very large dimensions) may fail to transcode. Check for error messages:

   ```bash
   sudo journalctl -u pagespeed-optimizer | grep -i "transcode\|failed\|error"
   ```

5. **Decoded pixel buffer too large.** The worker enforces a 50 MB limit on
   decoded pixel buffers to prevent out-of-memory conditions. A 10000x10000
   RGBA image decodes to ~400 MB and will be rejected. There is no
   configuration override for this limit.

6. **Proactive variants not enabled.** Without `--proactive-image-variants`,
   the worker only produces the single format matching the notification mask.
   WebP variants are only created when a WebP-capable client triggers the
   first notification.

## Debug logging

Enable debug-level logging to see detailed processing information:

```bash
# systemd: set LOG_LEVEL=debug in /etc/default/pagespeed-optimizer, then restart
sudoedit /etc/default/pagespeed-optimizer
sudo systemctl restart pagespeed-optimizer

# Docker: set PAGESPEED_LOG_LEVEL=debug in the worker's environment, then recreate it
docker compose up -d worker
```

Debug logging shows:

- Every notification received (URL, content type, capability mask)
- Deduplication decisions (which notifications are skipped)
- Cache reads and writes (key, size, success/failure)
- Image decode/encode details (format, dimensions, output size)
- CSS/JS minification results (original size vs. minified size)
- HTML scanning and critical CSS extraction details

For JSON log format (recommended for parsing):

```bash
factory_worker --log-format json --log-level debug
```

Parse JSON logs with `jq`:

```bash
sudo journalctl -u pagespeed-optimizer -o cat | jq 'select(.level == "ERROR")'
```

## Management socket diagnostics

The management socket provides real-time insight into the worker's state.

### Check overall health

```bash
echo "STATS" | socat - UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.mgmt
```

In the container images the management socket is `/data/pagespeed.sock.mgmt`. On the packages, run these commands as root or as a member of group `pagespeed`.

Look for:

- **High `errors` count** — Processing failures. Check logs for details.
- **`cache.entries` is 0** — Cache may not be opening correctly.
- **`notifications.received` is 0** — The worker is not receiving notifications
  from nginx. Check socket connectivity.
- **`variants.written` is 0 but `notifications.received` is high** — The worker
  receives notifications but fails to write variants. Check for permission
  issues or content processing errors.

### Purge and re-test a specific URL

To force the worker to re-process a URL:

```bash
# PURGE needs AUTH first, on the same connection. The worker's
# PAGESPEED_PURGE_TOKEN is not in your shell by itself; read it in first.
# Packages: the env file is readable by root and group `pagespeed`, one KEY=value per line
PAGESPEED_PURGE_TOKEN=$(sudo sed -n 's/^PAGESPEED_PURGE_TOKEN=//p' /etc/pagespeed-optimizer/daemon.env)
# Container images and the Helm chart: when you did not set it, the worker
# writes the generated token to /data/generated-tokens (mode 0600) at start --
# `docker exec <worker> sed -n 's/^PAGESPEED_PURGE_TOKEN=//p' /data/generated-tokens`
# or `kubectl exec <pod> -c worker -- sed -n 's/^PAGESPEED_PURGE_TOKEN=//p' /data/generated-tokens`
# -- or set it yourself in the compose file's `environment:` and use that value.

# Purge all variants
printf 'AUTH %s\nPURGE localhost /images/photo.jpg\n' "$PAGESPEED_PURGE_TOKEN" | socat - UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.mgmt

# Request the URL again (triggers a cache miss and new notification)
curl -H "Accept: image/webp,*/*" http://localhost/images/photo.jpg -o /dev/null -w "%{size_download}\n"

# Wait a moment for the worker to process, then request again
sleep 2
curl -H "Accept: image/webp,*/*" http://localhost/images/photo.jpg -o /dev/null -w "%{size_download}\n"
```

If the second request returns a smaller size, the worker is processing
correctly for that URL.

A refused purge says why: `ERR authentication required` means this connection
sent no valid `AUTH` (an `AUTH` on another connection does not count);
`ERR invalid token` means the token was wrong, which is also what an empty
`$PAGESPEED_PURGE_TOKEN` produces; `ERR no purge token configured` means the
worker started without a token, so no purge is possible until it has one. The
responses are listed under [`AUTH`](/docs/api-reference/#auth-token).

Over the HTTP API, a `403` whose body says `purge_blocked` means the worker runs
with [`--block-purges`](/docs/worker-configuration/#--block-purges). The commands
above still work then.

### Cannot connect to management socket

If `socat` or Python fails to connect to the management socket:

```bash
# Verify the socket file exists
ls -la /run/pagespeed-optimizer/notify.sock.mgmt

# Verify the worker is running
sudo systemctl status pagespeed-optimizer

# Check socket permissions
stat /run/pagespeed-optimizer/notify.sock.mgmt
```

The management socket is created when the worker starts and removed when it
shuts down. If the socket file does not exist, the worker is not running or
failed during initialization.

## Common error messages

### nginx: unknown directive "pagespeed" {#unknown-directive-pagespeed}

nginx read a `pagespeed` directive while the module is not loaded, so it
refuses the whole configuration. Either load the module or remove the
`pagespeed` lines; [nginx: unknown directive "pagespeed"](/docs/nginx-unknown-directive-pagespeed/) lists the causes
and the steps.

### "Failed to open cache at ..." {#failed-to-open-cache-at}

The worker logs `Cache open failed at …` when it cannot open the cache file, and a line starting `Cache directory …` when it refuses to start. (The lowercase `pagespeed: failed to open cache at` comes from the reverse-proxy nginx module.) The
optimizer worker refuses to start (loudly, naming the cause) when its cache directory
is missing, unwritable, or holds content owned by another uid — it never
chowns or migrates content itself. Read the refusal line in the journal; it
distinguishes "does not exist" from "permission denied" from
"foreign-owned". For the packaged layout, recreate the directory the
declarative way:

```bash
sudo systemd-tmpfiles --create pagespeed-optimizer.conf
```

Up to 2.13.0, when the web server user was not in the `pagespeed` group,
`pagespeed-doctor` advised giving the optimizer's cache directory to that user.
After that command the optimizer did not start. If you followed that advice, run
`pagespeed-doctor` from 2.14.0 or later as root: it recognizes the wrong owner and
prints the command that gives the directory back to the optimizer.

### "cache reset refused: another process still has this cache open" {#cache-held-open}

The optimizer logs this in a line that starts with `Cache open failed at …`. Up to
2.14.0 the line ends with `Restart the web server so the cache can be reset`. That
alone is not enough.

The cache file is damaged, for example because something emptied it or wrote over
it, and the optimizer has to make it new. It does not do that while a web server
process still has the file open. It then runs without its cache until you restart
it: your site stays up, but the optimizer makes no new files, and its
[health line](/docs/monitoring/) starts with `DEGRADED`.

Stop the web server, restart the optimizer, then start the web server. A restart
or reload of the web server alone does not help, because the optimizer opens the
cache only when it starts. The cache starts empty and fills again by itself.

- **Linux packages**, with `nginx`, `apache2` or `httpd` as the web server. Stop
  every web server on the machine that uses this cache:

  ```bash
  sudo systemctl stop nginx
  sudo systemctl restart pagespeed-optimizer
  sudo systemctl start nginx
  ```

- **IIS**, in an elevated Command Prompt:

  ```bat
  iisreset /stop
  net stop WeAmpPageSpeedOptimizer
  net start WeAmpPageSpeedOptimizer
  iisreset /start
  ```

- **Docker Compose**, with the service names of the example file:

  ```bash
  docker compose stop nginx
  docker compose restart worker
  docker compose start nginx
  ```

- **The combined image:** restart the container.
- **Helm:** delete the pod. The web server and the optimizer run in the same pod,
  and the new one starts both.

If the line comes back, a process still has the file open: look for an old web
server process, or for another container that uses the same volume.

To empty the cache, [purge it](/docs/http-api/#post-v1cachepurge). Do not empty or
overwrite the `cache-*` file yourself while the optimizer or a web server is
running: that damages it.

### nginx: "failed to open cache at ..." {#nginx-failed-to-open-cache}

The nginx module logs this line when the cache file is there and it cannot open
it. Requests are served without the cache meanwhile, and the module tries again
at most once a second. The line gives the reason and what to do. It is logged
when the failure starts, when the reason changes, and once a minute while it
lasts.

| Reason in the line | What to do |
| --- | --- |
| `another process is opening it` | Normal while the optimizer starts. If it lasts, look in the optimizer's log. |
| `the cache file is damaged` | Stop nginx, restart the optimizer, which repairs the file when it starts, and start nginx. See [the steps](#cache-held-open). |
| `the cache file has another cache format` | Install the same release of the optimizer and the module, and restart both. |
| `the cache file cannot be used` | Check that the web-server user is in the cache directory's group (`pagespeed` in the packages), and that other users have no access to the file. The optimizer sets the permissions when it starts. |
| `the cache file was created with settings this module does not use` | Install the same release of the optimizer and the module, and restart both. |

A line that starts with `waiting for the optimizer to create the cache volume`
is not a failure: there is no cache of the published size yet. If it lasts, check
that the optimizer is running and uses the same cache path as nginx.

### "Failed to bind to ..." {#failed-to-bind-to}

The Unix socket path is already in use by another process, or a stale socket
file exists from a previous crash. The worker removes stale socket files on
startup, but if another instance is running, you will see this error. Stop the
other instance first.

### "Max connections reached"

The worker is at its connection limit. This can happen under heavy load when
nginx sends many notifications simultaneously. Increase the limit:

```bash
factory_worker --max-connections 256
```

### "Client buffer exceeded max size"

A single notification is larger than `--max-buffer-size` (default 1 MB). This
typically indicates a malformed message. If you have legitimate very long URLs,
increase the buffer size.

### "URL too long"

The notification URL exceeds `--max-url-length` (default 8192 bytes). Increase
the limit if your site uses very long URLs, or consider whether the long URL
is intentional.

## Browser analysis issues

Browser analysis requires headless Chrome and is disabled by default. Enable it
with `--enable-browser-analysis`. These issues only apply when browser analysis
is active.

### Chrome not found

**Symptom:** Worker logs `Chrome failed to start` or `Chrome binary not found or not executable`
on startup with browser analysis enabled.

**Fix:** The worker looks for Chrome at the path specified by `--chrome-binary`
(default: `/usr/bin/chrome-headless-shell`). Verify the binary exists and is
executable:

```bash
ls -la /usr/bin/chrome-headless-shell
# or wherever your Chrome is installed

# If Chrome is elsewhere, specify the path:
factory_worker --enable-browser-analysis --chrome-binary /usr/bin/chromium
```

In Docker containers, install `chrome-headless-shell` or `chromium`. The
workbench-demo Docker image includes it by default.

### CDP connection failures

**Symptom:** Worker logs `Pipe read error` or `Chrome pipe closed (EOF)` during
analysis. Browser profiles are not generated.

**Possible causes:**

1. **Chrome crashed.** The worker automatically restarts Chrome after a 2-second
   delay. Check logs for the crash reason:

   ```bash
   sudo journalctl -u pagespeed-optimizer | grep -i "chrome\|crash\|exit"
   ```

2. **Memory limit exceeded.** If Chrome's RSS exceeds `--chrome-max-memory`
   (default 512 MB), the worker kills and restarts it. Increase the limit for
   sites with large pages:

   ```bash
   factory_worker --enable-browser-analysis --chrome-max-memory 1024
   ```

3. **Startup timeout.** Chrome may take longer to start in resource-constrained
   environments. Increase `--chrome-startup-timeout` (default 10000 ms):

   ```bash
   factory_worker --enable-browser-analysis --chrome-startup-timeout 20000
   ```

### No Markdown copy, or an `/llms.txt` without titles {#no-markdown-copy}

With the pagespeed-optimizer nginx module, versions 2.10.0 through 2.14.0, this
is a known limit. See
[Serve Markdown to AI agents](/docs/agent-optimize/) for what it affects and
what you can do.

### Analysis timeouts

**Symptom:** Worker logs `session timeout` for browser analysis. Some pages
never get browser-validated profiles.

**Fix:** The per-page timeout is controlled by `--chrome-page-timeout` (default
60000 ms). Complex pages with many stylesheets may need more time. However,
if timeouts are frequent, the root cause is often Chrome struggling with
inlined CSS volume. Check the page's stylesheet count and total CSS size.

```bash
# Check browser analysis status via management socket
echo "BROWSER-STATUS" | socat - UNIX-CONNECT:/run/pagespeed-optimizer/notify.sock.mgmt
```

The response includes `analysis_errors`, `chrome_crashes`, and `queue_depth`
counters.

### Browser analysis not improving results

**Symptom:** Browser analysis is enabled and running, but HTML output is
identical to heuristic-only mode.

**Possible causes:**

1. **Profile TTL too short.** If `--browser-profile-ttl` is very short, profiles
   expire before they are used. The default (86400 seconds / 24 hours) works for
   most sites.

2. **Template mismatch.** Browser profiles are keyed by DOM structure hash. If
   every page has a unique structure (e.g., inline content changes the DOM tree),
   each page gets its own profile and re-analysis runs constantly. This is normal
   for highly dynamic sites but reduces the benefit.

3. **Critical CSS disabled.** Check whether `--no-browser-critical-css` is
   set; it keeps the heuristic critical-CSS extraction. The
   `--no-browser-lazy-loading`, `--no-browser-lcp-preload` and
   `--no-browser-image-sizing` flags are accepted but ignored, so they never
   explain missing output.

4. **The stylesheets are left out.** See
   [Stylesheets or images are left out](#files-left-out).

## SVG vectorization issues

SVG auto-vectorization converts suitable raster images (logos, icons, flat
illustrations) to SVG format. It runs in `detect` mode by default, which only
evaluates candidacy without producing SVG output. Set `--svg-mode auto` for
production serving.

### No SVG variants produced

**Symptom:** The worker processes images but no SVG variants appear in the cache.

**Possible causes:**

1. **SVG mode is `detect` (the default).** In detect mode, the worker evaluates
   images for SVG candidacy and logs scores, but does not vectorize. Set
   `--svg-mode auto` or `--svg-mode preview` to produce SVG output:

   ```bash
   factory_worker --cache-path /data/cache.vol --svg-mode auto
   ```

2. **Candidacy threshold too high.** The `--svg-candidacy-threshold` (default 50)
   filters out images with low vectorization suitability. Photos and complex
   textures score low and are rejected. This is by design -- SVG is only
   beneficial for simple graphics. Lower the threshold to see more candidates:

   ```bash
   factory_worker --svg-candidacy-threshold 30
   ```

3. **Images too large.** The `--svg-max-pixels` flag (default 65536, about 256x256)
   limits which images are evaluated. Large photos are excluded because
   vectorization produces enormous SVGs. Increase for larger icons:

   ```bash
   factory_worker --svg-max-pixels 262144  # ~512x512
   ```

4. **Image processing disabled.** If `--disable-image` is set, all image
   processing is skipped, including SVG vectorization.

### SVG variants larger than raster

**Symptom:** Debug logs show `svg_size_rejected` counter increasing. SVGs are
produced but discarded.

This is the size gate working correctly. If the vectorized SVG is not smaller
than the smallest raster variant written for the image in the same pass (or
the original, when it is smaller still), the SVG variant is discarded. This
is common for photos and complex images. The `svg_bytes_saved` stat shows cumulative savings for
SVGs that did pass the gate.

### SVG path count exceeded

**Symptom:** Debug logs show `svg_path_count_rejected` counter increasing.

Complex images produce SVGs with many `<path>` elements, which can slow down
browser rendering. The `--svg-max-paths` flag (default 500) limits the maximum
path count. If you want to allow more complex SVGs:

```bash
factory_worker --svg-max-paths 1000
```

Be cautious: SVGs with thousands of paths can cause rendering jank on mobile
devices.

### LCP images not vectorized

**Symptom:** The LCP hero image qualifies for SVG but no SVG variant is produced.

By default, `--svg-exclude-lcp true` skips vectorization for images identified
as the Largest Contentful Paint candidate. SVG path tessellation in the browser
can be slower than decoding a raster image, potentially regressing LCP.

If your LCP image is a simple logo or icon that renders quickly as SVG:

```bash
factory_worker --svg-exclude-lcp false
```

## Vary header and cache poisoning

**Symptom:** All responses are cache misses. The cache never populates even
though nginx and the worker are running correctly.

**Cause:** The interceptor adds a `Vary: User-Agent` token to mark device-aware
responses. In builds before **2.0.16**, that token could be evaluated as part of
the response's own cacheability check, causing every response to be treated as
uncacheable.

**Fix:** Upgrade to **2.0.16 or newer**, where this is resolved — confirm with
the `X-PageSpeed` response header. If the symptom persists after upgrading,
[contact support](/contact/) with your worker version and a sample response's
headers.

## Native module issues

The issues below are specific to the in-process module (Apache, nginx, IIS)
rather than the Docker / nginx reverse-proxy worker. With the Apache or nginx
package, start with `sudo pagespeed-doctor --host <your-domain>`, or
`--url https://<your-domain>/` if your site redirects to HTTPS: it
[checks the installation](/docs/pagespeed-doctor/) and names what to repair.

### No X-Mod-Pagespeed or X-Page-Speed header

**Cause:** mod_pagespeed is not running or not intercepting the response.

**Fix:**

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

- Verify the module is loaded: `sudo nginx -T 2>/dev/null | grep -n 'load_module.*pagespeed'` should print the `load_module` line (run it when `nginx -t` passes). `nginx -V` lists only modules compiled into nginx, not a packaged dynamic module.
- Ask your site at its own address, not `localhost`, and follow a `301` to its new address: see [the first check](/docs/is-it-working/).
- Verify `pagespeed on;` is set in your server block.
- Check that the response Content-Type is `text/html`. mod_pagespeed only rewrites HTML responses.

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

- Verify the module is loaded: check `apachectl -M` for `pagespeed_module`.
- Verify `ModPagespeed on` is set.
- Verify `AddOutputFilterByType MOD_PAGESPEED_OUTPUT_FILTER text/html` is present (usually set automatically).
- Check that the response Content-Type is `text/html`. mod_pagespeed only rewrites HTML responses.

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

- Open IIS Manager and verify the module appears under **Modules** for your site.
- Verify `pagespeed on` is set in your `pagespeed.config`.
- Check that the response Content-Type is `text/html`. mod_pagespeed only rewrites HTML responses.
- Check the [message history](/docs/admin-console/#message-history) for configuration errors, and the Windows Event Viewer (**Windows Logs > Application**) for entries from the source **PageSpeed**. Set `pagespeed UseEventLog on` to have warnings and errors written there.
- Verify that the IIS worker process (app pool identity) can read the `pagespeed.config` file.

</div>

### Pages are never served optimized / cache never warms

**Cause:** Resources are being optimized but the cache is not warming.

**Fix:**

- Optimization is progressive: the first request to a page triggers background optimization. Wait for the rewrite to complete and retry.
- If repeated requests still serve the original resources, check cache directory permissions and disk space.
- Verify the cache path exists and is writable by the web server process. A log line `CycloneCache failed to start` means the module could not open its cache file; see [Cache path and size](/docs/cache-configuration/#cache-path-and-size).

### Apache prefork: resource fetches time out after a restart or cache flush {#apache-prefork-keepalive}

**Symptom:** On Apache with the `prefork` MPM, right after a restart or a cache flush, some optimizations come out incomplete or are missing: an image sprite or a combined stylesheet is built from fewer inputs than the page has, or a page is served without a rewrite it normally gets. The error log shows `Fetch timed out:` warnings for resources on your own server, and the `curl_fetch_timeout_count` statistic in the [admin console](/docs/admin-console/) goes up. A while later, once the inputs have been fetched again, the results are complete.

**Cause:** To optimize a page, the module fetches the page's resources, usually from the same server. It keeps those connections open so they can be reused. Under `prefork`, every open connection holds one whole Apache child process, even while it is idle. Apache keeps the child waiting for the next request for [`KeepAliveTimeout`](https://httpd.apache.org/docs/2.4/mod/core.html#keepalivetimeout) (5 seconds in the stock configuration), and then for up to about 2 more seconds while it closes the connection. A burst of fetches, such as a cold cache after a restart, can leave many children sitting idle this way. With a small [`MaxRequestWorkers`](https://httpd.apache.org/docs/2.4/mod/mpm_common.html#maxrequestworkers), new fetches and visitor requests then wait for a free child, and a fetch that waits longer than [`FetcherTimeOutMs`](/docs/configuration/#fetchertimeoutms) (5 seconds by default) fails.

**Who is affected:** Apache with `prefork` (common with `mod_php`) and a small process pool. With the Debian and Ubuntu packaged `prefork` pool (150 children) or larger, this is unlikely to be noticeable. The `event` MPM and nginx do not tie up a worker for an idle keep-alive connection; the `worker` MPM ties up one thread rather than a whole process.

**Fix:**

- Shorten `KeepAliveTimeout`. A child held by an idle connection is then released after about the timeout plus 2 seconds. A value of 1 or 2 seconds is a common choice for `prefork`:

  ```apache
  KeepAliveTimeout 2
  ```

- If memory allows, raise `MaxRequestWorkers` (and `ServerLimit` with it) so a burst of fetches leaves children free for visitors.
- Where you can, move to the `event` MPM. With PHP that means running PHP through PHP-FPM instead of `mod_php`.

`MaxKeepAliveRequests` does not help here: it limits how many requests a connection carries, not how long an idle connection holds a child. Turning `KeepAlive` off avoids the problem but makes every visitor open a new connection for each request, so prefer a short `KeepAliveTimeout`.

Restart Apache, or reload it gracefully, to apply the change.

Newer releases of the module also close their own idle fetch connections after about a second under `prefork`, so a child is no longer held for the whole `KeepAliveTimeout`. The settings above still help: visitors' idle connections hold children the same way. This is tracked as [mod_pagespeed#1125](https://github.com/We-Amp/mod_pagespeed/issues/1125).

### Apache event: an old process stays after a graceful restart {#apache-event-old-process}

**Symptom:** On Apache with the `event` MPM, after `apachectl graceful`, one or more of the old child processes stay for a while. The new processes already answer requests.

**Cause:** This is how Apache works, with or without the module. An old process first finishes the requests it is working on, so a long download can keep it for minutes. It also closes its side of each idle connection and waits for the client to close the other side: up to 30 seconds on Apache 2.4.48 and older, about 2 seconds on 2.4.49 and later. A browser, a proxy or a monitoring tool that does not close its side causes that wait. Before 2.14.0 the module's own fetches from the same server could cause it too; since 2.14.0 the module closes those connections after one second without a fetch.

**Fix:** None needed. The old process takes no new connections and ends when its last connection is closed. Do not kill it: that cuts off the visitors it is still serving. If old processes stay much longer, look at Apache's [`mod_status`](https://httpd.apache.org/docs/2.4/mod/mod_status.html) page for the requests that are still running.

### Stylesheets and scripts respond slowly while images are being optimized {#slow-ce-while-optimizing-images}

**Symptom:** On the first visit to an image-heavy page, for example after a deploy or a cache clear, the page stays blank for several seconds. Once image optimization has finished, the same page loads normally. In one lab test on a 2-CPU server, Largest Contentful Paint rose from about 0.35 s to 9.4 s on such a first view.

**How to confirm:** Request a stylesheet or script that the module serves with an extended cache lifetime (its URL contains `.pagespeed.ce.`) while images on the page are still being optimized, and look at the response time:

```bash
curl -s -o /dev/null -w '%{time_total}s\n' 'https://example.com/css/site.css.pagespeed.ce.HASH.css'
```

If those responses take seconds during that window and are fast afterwards, and other optimized resources are not affected, this is the cause. The URL to test is the `.pagespeed.ce.` one in the page's HTML.

**Workaround:** The heavy image work and these responses share the expensive rewrite pool, whose size [`NumExpensiveRewriteThreads`](/docs/configuration/#numexpensiverewritethreads) controls. With `auto` it is sized from the CPUs the process may use, half of them divided by the number of server processes, never fewer than one. On nginx the divisor is `worker_processes`: with `worker_processes auto` (one worker per core), or with workers pinned by `worker_cpu_affinity`, `auto` resolves to one expensive thread per worker. Setting a larger explicit value, at the `http` level, relieves the stall; in the lab test above, 4 removed it entirely.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
http {
    pagespeed NumExpensiveRewriteThreads 4;
}
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedNumExpensiveRewriteThreads 4
```

Put it in the server configuration, outside any virtual host.

</div>

Restart the web server to apply it. The directive is global and cannot be set per virtual host or location. The cost is more image work at the same time, so higher CPU use and more memory at peak while a page's images are being optimized; raise it in steps and watch request latency, as described in [Optimization threads](/docs/configuration/#optimization-threads). Reducing the number of images optimized per page also helps.

This was fixed in 2.9.0 ([mod_pagespeed#781](https://github.com/We-Amp/mod_pagespeed/issues/781)): upgrade to 2.9.0 or later. The workaround above applies only to earlier releases.

### Why does a `.pagespeed.` URL return 404? {#optimized-resources-return-404}

A rewritten URL such as `/css/a.css+b.css.pagespeed.cc.HASH.css` carries what the module needs to rebuild the file: the original URL (or URLs, for a combined file), the filter id and a [content hash](/blog/content-hash-urls/). A flushed cache or a page cached by a CDN does not by itself break it: when the module gets a request for a `.pagespeed.` URL it does not have, it fetches the original and rewrites it again. A request whose hash is stale (the original changed after the page was cached) is still answered, with a shortened cache lifetime, rather than with a 404; the exception is a JavaScript source map, which is refused when its hash does not match. A 404 therefore means one of the causes below. The log line each one leaves tells them apart (the ones marked "info" need the log level raised to info; the admin console's [message history](/docs/admin-console/#message-history) shows the same messages):

| Log text | Cause |
| --- | --- |
| nothing from the module; the web server answers 404 itself | The request never reached the module ([routing](#pagespeed-404-routing)) |
| `Decoding of resource name … failed because … no filter with id` or `… cannot decode the URL` (info) | The URL names a filter id this module does not know, or the filter cannot decode the name |
| `Decoding of resource name … failed because … filter_id … is forbidden` (info) | The filter is disabled for the request by [`ForbidFilters`](/docs/configuration/#forbidfilters) (or `ForbidAllDisabledFilters`) |
| `Invalid resource signature for … provided. Received …` (info) | [URL signing](#pagespeed-404-signing) is on and the signature does not match |
| `Resource based on … but cannot access the original` (warning) | [The original cannot be fetched](#pagespeed-404-original) |

<a id="pagespeed-404-original"></a>

**The original cannot be fetched.** The module rebuilds a file from its original, so a 404 from the origin (the file was removed or renamed), a fetch that fails (the origin refuses the module's request, a TLS or DNS problem, a timeout) or a domain the module is not [authorized](/docs/domain-configuration/#domain-authorization) to fetch from all end as a 404 on the `.pagespeed.` URL. For a file with a single original (an image, a stylesheet, a script), a rewrite that fails while the original is fetchable is answered with the original instead. A _combined_ file has several originals and no such fallback: if one of them cannot be fetched at that moment, the whole combined URL answers 404. A fetch that timed out, could not connect or got a 5xx answer is remembered for ten seconds, then retried; a 404 or 410 that the origin itself sent is remembered for five minutes by default. To see which input failed, look in the log for the `Resource based on …` warning above, then request that original URL yourself, from the machine that runs the module. Pages in a CDN or a browser cache that still name a removed original stay broken until the page is refreshed; purge those pages rather than the `.pagespeed.` URLs.

<a id="pagespeed-404-signing"></a>

**URL signing.** With `UrlSigningKey` set, every `.pagespeed.` URL carries a signature, and the module answers `403 Forbidden` for a URL with a wrong or missing one. [`UrlSigningKey`](/docs/configuration/#urlsigningkey) has the steps to turn signing on. Changing the key invalidates every signed URL in HTML that is already cached downstream. `pagespeed AcceptInvalidSignatures on;` (nginx) or `ModPagespeedAcceptInvalidSignatures on` (Apache) accepts them while you rotate the key. On nginx the signature also makes the hash segment longer (ten more characters by default), so the `[^.]{10}` in the `.pagespeed.` block [below](#pagespeed-404-routing), if you use it, no longer matches; use `[^.]{20}`.

<a id="pagespeed-404-routing"></a>

**The request never reaches the module.** Fix this per web server:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

On an ordinary site nothing is needed. The module answers its own addresses before `try_files`, `proxy_pass` and static files, also when you have a cache rule for `.css`, `.js` or images. Look at the `location` that the address falls under. These rules get in the way:

| That `location` has | Blocks to add |
| --- | --- |
| `return`, such as a 404 or a redirect | all three |
| `pagespeed off` | 1 |
| `if (!-e $request_filename) { rewrite … }` | 2 |
| `limit_except GET { deny all; }` | 3 |

Add the blocks you need to the `server` block of the site:

```nginx
# 1. Optimized files
location ~ "\.pagespeed\.([a-z]\.)?[a-z]{2}\.[^.]{10}\.[^.]+" { }
# 2. Scripts of the module
location ~ "^/pagespeed_static/" { }
# 3. Beacon
location ~ "^/ngx_pagespeed_beacon$" { }
```

Put them above every other regular-expression `location` (`location ~`) that matches the same address. Below it they do nothing. Next to a plain `location /` the position does not matter. A `location ^~` or `location =` that matches the address always wins: there these blocks do nothing.

<a id="pagespeed-location-access"></a>

Access rules, such as a password or an address list, also have to cover the optimized copies of a file. A copy has an address of its own, so a rule in `location = /path/file.css` does not apply to it. Keep such files in a directory of their own, put the rule on `location /that-directory/`, and exclude the directory from optimization with `pagespeed Disallow "*/that-directory/*";` in the `server` block. If a regular-expression location matches those files, such as one for `\.(css|js)$` or for `.pagespeed.` addresses, use `location ^~` for the protected directory, or put the same rules in that location too. `location ^~` also switches off the regular-expression locations for that directory, such as one for PHP. `pagespeed off` is not an access rule. After you add or change a rule, [purge the cache](/docs/cache-configuration/).

If the same `if … rewrite` stands directly in the `server` block, the scripts under `/pagespeed_static/` do not load and these blocks do not help. Move the rule into `location /` and add block 2.

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

If using `mod_rewrite`, add `RewriteCond %{REQUEST_URI} !\.pagespeed\.` to prevent rewrite rules from intercepting pagespeed URLs.

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

Check that URL Rewrite rules (if installed) do not intercept `.pagespeed.` URLs. Add a stop-processing rule before other rewrite rules:

```xml
<rule name="PageSpeed" stopProcessing="true">
    <match url="\.pagespeed\." />
    <action type="None" />
</rule>
```

Also verify that the IIS app pool has not been recycled mid-optimization. The module reloads its cache on app pool restart, but in-flight rewrites are lost.

</div>

Verify that the configuration options match between the HTML-serving VHost and the resource-serving VHost. A `.pagespeed.` URL is decoded with the options of the host and path it is requested on, so a filter enabled for the page but forbidden, or not configured, where the resource is served cannot be decoded there.

**A CDN or load balancer in front.** The CDN must send `.pagespeed.` requests to the server that runs the module, not to a separate storage origin, and it must forward the request path unchanged. If the CDN caches error responses, one early failure (a request that arrived while the original was unreachable) is replayed until its cache lifetime ends; give 404 responses a short TTL at the CDN. See [Behind a TLS terminator, load balancer or CDN](/docs/cdn-integration/#behind-a-tls-terminator-load-balancer-or-cdn).

**The beacon returns 404.** The beacon endpoint (`/mod_pagespeed_beacon` on Apache, `/ngx_pagespeed_beacon` on nginx, or the path set by `BeaconUrl`) is answered by the module, so the request has to reach it: on nginx a `return` or `limit_except` rule can stop it (see [the table above](#pagespeed-404-routing)), and on Apache the module answers the path itself, so a 404 there usually comes from a rule that sends the path elsewhere first, such as a `ProxyPass` or a redirect. The module matches the beacon path without its query string; check that the `BeaconUrl` in the page source is the path your server actually routes to the module. A beacon 404 costs the beacon-driven filters their data but does not affect the page. Without those filters, set `pagespeed CriticalImagesBeaconEnabled false;` (nginx) or `ModPagespeedCriticalImagesBeaconEnabled false` (Apache).

### IIS logs status 500 with sub-status 61 {#iis-500-61}

**Symptom:** The IIS log shows status `500`, sub-status `61`, for requests from AI
agents. Failed request tracing may write a file for each of them.

**Cause:** In versions 2.11.0 through 2.14.0, IIS logs every Markdown answer from
the HTML cache this way. The client normally received the right answer.

**Fix:** Leave sub-status `61` out of your reports and alerts, and ignore the trace
files with that sub-status.
[Markdown answers in the IIS log](/docs/html-cache/#iis-markdown-log) says more,
and how to recognize the rare request that really failed.

### mod_pagespeed broke my page layout or JavaScript

**Cause:** A filter is incompatible with your site's CSS or JavaScript.

**Fix:**

To give visitors the original pages at once, [turn the module off](/docs/uninstall/#turn-off). Then find the filter, on a test copy of the site or with the module on again:

1. Identify which filter causes the issue by adding [`?PageSpeed=off`](/pagespeed-markers/#pagespeed-off) to the URL to disable all optimization.
2. If the page works with `?PageSpeed=off`, narrow down the filter by disabling them one at a time, for example with [`?PageSpeedFilters=-combine_css`](/docs/filter-selection/#try-a-filter) on one request.
3. Common culprits:
   - [`defer_javascript`](/docs/javascript-filters/#defer_javascript) — can break scripts that use `document.write` or expect to run during parse.
   - [`combine_javascript`](/docs/javascript-filters/#combine_javascript) — can break a script that looks for its own `<script>` tag.
   - [`prioritize_critical_css`](/docs/css-filters/#prioritize_critical_css) — can cause flash of unstyled content if critical CSS detection is incomplete.
4. Disable the offending filter with `DisableFilters`.

### A browser refuses a stylesheet or script because of its `integrity` hash {#integrity}

**Symptom:** The browser console says that the hash in the `integrity` attribute does not match, or that a resource was blocked, for a file on your own site.

**Cause:** The page names the file with the hash of its original bytes, and the browser got a minified copy. Since 2.14.0 the module prevents this: it reads the `integrity` attributes of `<script>` and `<link>` elements, the `integrity` part of import maps and `Link` response headers in every page it parses, before the page is sent, and from then on serves those files with their original bytes. Files that no page names with a hash are optimized as before. The list of files is kept in `integrity-pins.v2` in the `FileCachePath` directory, so it survives a restart.

**What is not covered:**

- **Files that only a script names**, such as `fetch(url, {integrity: …})` or a `<script>` element that a script creates. No page shows the hash to the server.
- **Pages the module does not parse:** pages with optimization off, pages that come from another server, and what follows after `MaxHtmlParseBytes`. One parsed page that names the file is enough to protect it for these too.
- **A page that is sent during a reload of nginx.** A worker process that is stopping still answers the requests it has, but sends the page without reading it. If nobody viewed that page before and its file was already optimized, the browser refuses the file on that visit. From the next view on, the server sends the original, but that visitor's browser or a CDN can keep the minified copy until its lifetime ends, as described below for copies that are already stored.
- **Several servers, or several `FileCachePath` directories.** Each directory on each server has its own list. A server that has not sent the page yet can still minify a module script or an import-map file; stylesheets and classic scripts are safe, because they get a URL of their own.
- **The Envoy port** uses the same list, but this is not tested there.
- **Copies a browser, CDN or service worker already has.** After the update to 2.14.0 a returning visitor can still have a minified copy until its lifetime ends. Purge the CDN, or give the file a new name. The same holds for a CDN or proxy in front of a site that passes its limit (see below): it can still send an optimized copy that it stored before.
- **Pages kept for more than a day with `ModifyCachingHeaders off`.** The server remembers a name with a hash, or that a site passed its limit, at least until the end of the day after it last sent such a page. A browser or proxy that keeps the page for longer can then get an optimized file with it.
- **The thin nginx module** of the Docker and reverse-proxy shape. It learns the hashes from the optimizer, which reads a page after it was sent. So the first view of a page can fail when the file was optimized before, and with `--html-mode off` every view can, because no page is read. The optimizer also never reads a page that the cache does not store, such as one marked `private` or one requested with a session cookie, so files that only such pages name are never protected. The optimizer keeps its own list in `pagespeed-integrity-pins.conf` beside its cache. Exclude those files, and files that must work at the first view, with [`pagespeed_disallow`](/docs/worker-configuration/#pagespeed_disallow), for example `pagespeed_disallow /app/main.js;`.

**Fix:** for a case in this list, exclude the file with [`Disallow`](/docs/configuration/#disallow) (`pagespeed_disallow` in the thin nginx module).

**When more is left unoptimized than you expect:** the statistics page shows how many requests got the original for this reason (`integrity_originals_served_pinned`, `integrity_originals_served_full_bucket`, `integrity_originals_served_wildcard`, `integrity_originals_served_over_budget`, `integrity_originals_served_other_origin`).

- `integrity_wildcards_active` above 0: a page has more names with a hash, or a longer import map, than the module reads. All CSS and JavaScript of that server block is then served with its original bytes, until 30 days after the last such page. Images are still optimized. Split the import map to avoid it.
- `integrity_full_buckets` above 0: part of the list is full, and files that belong in that part are served with their original bytes. This ends by itself, two days after the last new name.
- `integrity_over_budget_active` above 0: a site (a server block) passed its limit of 4096 names in one day. A name on another host counts twice. All CSS and JavaScript of that site is then served with its original bytes until the end of the next day, and for longer if the site passes the limit again. Images are optimized as before, unless one of the names above the limit can be an image. The other sites in the same `FileCachePath` directory normally keep their own limit and their optimization. On a server with a very large number of sites, some of them can share a limit, or all of them can be served with their original bytes in this way; the line in the error log then says so. `integrity_pins_over_budget` counts the names above the limit. To stay below it, name fewer files with a hash, or use file names that change less often.
- `integrity_originals_served_other_origin` rises: a site above its limit also names files on another host. Until the end of the next day, all sites in that `FileCachePath` directory send the original when a page of another origin asks for a file, and add `Vary: Origin` to their answers. Their own pages still get optimized files.

Each of these also writes a line to the error log once a day while it lasts. For a site above its limit, the line has the name of the site and what you can do.

**To start again with an empty list**, for example after a site stopped using `integrity`: stop the server, remove `integrity-pins.v2` from the `FileCachePath` directory and start the server. Stored HTML pages are then stored again as well. An `integrity-pins.v1` file in that directory is no longer used, and you can remove it.

**The list of the optimizer** never forgets a file, because the optimizer cannot see whether a page that names the file is still in use. It has a limit for each site (a server block) and one for all sites together. A site that passes its limit is taken out of the list, and from then on the optimizer leaves all CSS and JavaScript of that site alone. Its files stay protected, and the other sites keep their optimization. The same happens to a site with an import map that is too long to read, and to the site with the most files when the whole list is full. With more sites than the whole list has room for, this holds for all sites. Images and HTML are still optimized.

- Only pages that are stored in the cache count, so error pages do not. A file on the page's own host name counts once for a site, whatever host name the visitor used.
- Visitors can still make a site reach its limit when it answers any path with a page that names its files with relative URLs (`src="app.js"`), as some single-page applications do. This affects that site only. Use URLs that start with `/`, or answer unknown paths with status 404.
- The log names the site and the reason, and each start of the optimizer logs how many sites are left alone. [`GET /v1/stats`](/docs/http-api/#get-v1stats) has them in `integrity_pins`.

This does not end by itself. To start again with an empty list:

1. Stop the optimizer, remove `pagespeed-integrity-pins.conf` and start the optimizer.
2. Purge the whole cache ([`POST /v1/cache/purge`](/docs/http-api/#post-v1cachepurge) with `"scope": "all"`). Pages that are in the cache are not read again until then, and their files could be minified.

A purge alone does not empty the list: a visitor who still has the page can request its files before the optimizer has read the page again.

**Shared hosting:** give each customer an own `FileCachePath`. All sites that use one directory share the list and its limits.

### A file that you store compressed is unreadable in the browser {#compressed-files}

**Symptom:** A stylesheet, script or SVG image that your site stores compressed, for example as `site.css.br`, does not work. The browser gets the compressed contents without a matching `Content-Encoding` header, or the page itself contains them. To check, open the file at its own address, for example `/css/site.css.br`, with [`?PageSpeed=off`](/pagespeed-markers/#pagespeed-off) added: the server then sends it with the right `Content-Encoding` header.

**Cause:** Version 2.13.0 could treat such a file as plain text. Since 2.14.0 the module leaves brotli and zstd files alone, and the web server itself answers every URL that ends in `.br`, `.gz` or `.zst`. A gzip file that a page links to, sent with `Content-Encoding: gzip`, is still optimized: the page then gets a new address for it, and that works. Files that the web server compresses while it sends them are not affected.

What goes wrong in 2.13.0:

| Server | In pages that link to the file | At the file's own address |
| --- | --- | --- |
| nginx | brotli and zstd | not affected |
| Apache | brotli and zstd | brotli and zstd, when a header rule (`Header set Content-Encoding`) states the encoding. Without the optimizer also `.css.gz` and `.js.gz`, for clients that do not accept gzip |
| IIS | brotli and zstd | with the optimizer `.css.br` and `.css.zst`, without it `.css.gz` and `.js.gz` |

The middle column applies when the module rewrites or inlines the CSS, JavaScript or images of the page. The link in the page then gets a new address that is broken for every visitor. On Apache, brotli and zstd files were also broken at their own address in the older versions we tested (1.16.0, 1.19.0, 2.5.0 and 2.9.0).

**Fix:** update to 2.14.0. If you cannot update yet, add a [`Disallow`](/docs/configuration/#disallow) line for each kind of file you use. Put it at the level of the server or virtual host (on IIS, in `pagespeed.config` before the first `hostname:` or `path:` rule), so that it applies to the pages as well as to the files. The `*` at the end makes the line match links with a query string too, such as `site.css.br?v=3`.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed Disallow *.css.br*;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDisallow *.css.br*
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed Disallow *.css.br*
```

</div>

Do the same for other kinds, for example `*.js.br*`, `*.svg.br*` and `*.css.zst*`. On Apache and IIS without the optimizer, also do it for `*.css.gz*` and `*.js.gz*`. If the name does not show that the file is compressed, such as a `site.css` that is stored as brotli, these lines do not match it. Add a line with its path: `*/css/site.css*`. Then reload nginx or Apache; IIS reads the change by itself.

**Then purge the pages in a CDN or another cache in front of the server,** and on a CDN the compressed files too. Stored pages keep the broken address until they are refreshed, also after the update to 2.14.0. You do not have to clear the module's own cache.

After the update to 2.14.0 you can remove the lines. Two cases are left, both for a compressed file with a plain name, such as `site.css`:

- **A brotli or zstd file in a directory that you map with [`LoadFromFile`](/docs/configuration/#loadfromfile).** Keep the line for it, or give it a name that ends in `.br` or `.zst` and change the links and the server's rules for the file to match.
- **A gzip file on IIS without the optimizer,** once a page links to it. Keep the line for it, or give it a name that ends in `.gz` and change the links and `web.config` to match.

The module recognizes brotli and zstd files by their name or their contents. Always send the matching `Content-Encoding` header: without it browsers cannot read the file. For IIS, see [Files that you store compressed](/docs/iis-configuration/#files-stored-compressed).

### Photos come out turned {#turned-photos}

**Symptom:** A JPEG photo is shown turned by a quarter or half turn, or mirrored, on a page that mod_pagespeed optimizes. With [`?PageSpeed=off`](/pagespeed-markers/#pagespeed-off) added to the address of the page, it is shown the right way up. If the page sets a width and a height, the photo can also look stretched.

**Cause:** This is a known issue. Many phones store a photo sideways and add an EXIF orientation that tells the browser how to turn it. When the module itself optimizes the photo, the result can lose that orientation without its pixels being turned. JPEG files without an orientation, or with the normal one, are not affected.

**Fix:** use one of these two workarounds. Both were tested on nginx and Apache.

1. **Leave those photos alone** with a [`Disallow`](/docs/configuration/#disallow) line that matches their addresses. They are then served as you stored them, without optimization.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed Disallow */photos/*;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDisallow */photos/*
```

</div>

2. **Let the optimizer handle images at their own address.** Run the [optimizer worker](/docs/worker-configuration/), connected to the module, and turn on [`ImagePreserveURLs`](/docs/configuration/#imagepreserveurls). The worker turns the pixels, so the photo is right and still optimized. The addresses of images in your pages then stay as they are, and images are not resized to the size in the HTML.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed ImagePreserveURLs on;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedImagePreserveURLs on
```

</div>

Reload the web server after the change. Purge pages and photos that a CDN or another cache still holds.

### An image loses its padding, size or border {#styles-by-image-address}

**Symptom:** Some images on an optimized page lose styling that your stylesheet gives them, such as padding, a size or a border. With [`?PageSpeed=off`](/pagespeed-markers/#pagespeed-off) added to the address of the page, they look right.

**Cause:** The stylesheet picks the images by their address, for example:

```css
img[src$="/icons/phone.png"] {
  padding-left: 20px;
}
```

mod_pagespeed changes the address of an image in the page when it optimizes the image or extends its cache time, and puts small images into the page itself. The address then no longer ends in `/icons/phone.png`, so the rule does not match. This can happen with the default filters. To check, search your stylesheets for `img[src`. Rules on `srcset` or on the address in a link can stop matching in the same way.

**Fix:** use one of these three.

1. **Select by class.** This is the best fix if you can change the site: give the images a class and use it in the stylesheet. The images stay fully optimized.

   ```css
   .icon-phone {
     padding-left: 20px;
   }
   ```

2. **Leave those images alone** with a [`Disallow`](/docs/configuration/#disallow) line that matches their addresses. They are then served as you stored them, without optimization.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed Disallow */icons/*;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDisallow */icons/*
```

</div>

3. **Keep the addresses of all images** with [`ImagePreserveURLs`](/docs/configuration/#imagepreserveurls). Images are still optimized, but at their own address: they are not resized to the size in the HTML and not put into the page (unless you switched on those filters by name), and their cache time is not extended.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed ImagePreserveURLs on;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedImagePreserveURLs on
```

</div>

On IIS, use the nginx lines without the `;`, in `pagespeed.config`. Reload the web server after the change. Purge pages that a CDN or another cache still holds.

### mod_pagespeed is not picking up file changes

**Cause:** Resources are cached with their original TTL or mod_pagespeed's implicit cache TTL.

**Fix:**

- With `EnableCachePurge on`, purge everything from the global admin page (a `POST` with the `X-Requested-With` header; a plain `GET` answers `405`, and the per-vhost `/pagespeed_admin` page refuses `*`): `curl -X POST -H 'X-Requested-With: XMLHttpRequest' 'http://yoursite.com/pagespeed_global_admin/cache?purge=*'`. Send it from a client the [admin access rules](/docs/admin-console/#setup) allow.
- With `EnableCachePurge` off (the default on Apache and nginx; the IIS installer's `pagespeed.config` turns it on), touch `cache.flush` in the `FileCachePath` directory: `sudo touch /var/cache/mod_pagespeed/cache.flush` on Apache, `sudo touch /var/cache/ngx_pagespeed/cache.flush` on nginx (the path in the Apache package's `pagespeed.conf` and in the nginx package's sample configuration; use the path your configuration names). See [Flush and purge](/docs/cache-configuration/#flush-and-purge).
- If resources are loaded from disk via `LoadFromFile`, mod_pagespeed compares the file's modification time each time it looks up its own stored result, so rewritten pages pick up a changed file at the next lookup. Two copies can stay old until their lifetime ends: one in a browser under the same URL and, if you use the optimizer worker (`DaemonSocketPath`), one in the optimizer's cache for the file's original URL.
- For immediate pickup, set a shorter `ImplicitCacheTtlMs` or purge the specific URL.

From 2.14.0, touching `cache.flush` also empties the cache with `EnableCachePurge on`, unless `CacheFlushFilename` names that same file. See [Flush the entire cache](/docs/cache-modes/#flush-the-entire-cache).

**A purge answers `403`.** [`BlockPurges`](/docs/cache-modes/#block-purges) may refuse it; the answer then contains `purge_blocked` or `Purge refused: BlockPurges`. With `console` on its list, or with `all`, the admin console refuses purges for everyone, also for an administrator on the server itself. On a console with `PublicAdminAccess on`, purges are accepted only from the server itself, over the loopback address, unless you set `BlockPurges none`. Touch `cache.flush` on the server to empty the cache in either case.

**Reloading the page shows the old version.** With `reload-html` in [`IgnoreClientDirectives`](/docs/cache-modes/#ignore-client-directives), a reload gets the stored page until it expires or is purged. Files work that way by default (`reload-files`). Purge the URL, or touch `cache.flush`.

### High memory usage

**Cause:** mod_pagespeed caches metadata and optimized resources in memory.

**Fix:**

- Check `CycloneRamCacheKb`. From v1.15.0+r18 the RAM tier is off by default (`0`); a positive value or `-1` (the pre-r18 default, which sizes it from `LRUCacheKbPerProcess`) adds per-process RAM on top of the shared memory-mapped cache.
- Reduce `DefaultSharedMemoryCacheKB` (default: 51200; 5120 on IIS).
- If using IPRO on a site with many unique uncacheable URLs, the metadata cache can grow. Consider disabling IPRO for those URL patterns.
- On Apache, look at `MaxConnectionsPerChild`. With `0`, the default, processes are not replaced, and under heavy load with large images each one can hold on to several hundred MB of free memory. This is also the case in 2.13.0. Set [`MaxConnectionsPerChild`](https://httpd.apache.org/docs/2.4/mod/mpm_common.html#maxconnectionsperchild) to a number above `0` to limit how long: Apache then replaces a process after that many connections.

### SELinux blocks mod_pagespeed

**Cause:** SELinux policy prevents the web server from writing to the cache directory. On Enterprise Linux both Apache and nginx run in the `httpd_t` domain, which can write files labelled `httpd_cache_t` but not the `httpd_sys_content_t` (read-only content) or generic `var_t` labels.

**Check:** `ls -Zd` on your `FileCachePath` shows its label, and `sudo ausearch -m avc -ts recent` lists the denials.

**Fix:**

- **Apache:** the stock targeted policy already labels `/var/cache/mod_pagespeed`, the package's cache directory, `httpd_cache_t`. If the label is wrong (a directory copied in from elsewhere), restore it with `sudo restorecon -Rv /var/cache/mod_pagespeed`.
- **nginx:** the stock policy has no rule for `/var/cache/ngx_pagespeed`, so it is labelled `var_t` and nginx cannot write to it. Add a persistent rule and apply it (`semanage` is in the `policycoreutils-python-utils` package):

  ```bash
  sudo semanage fcontext -a -t httpd_cache_t '/var/cache/ngx_pagespeed(/.*)?'
  sudo restorecon -Rv /var/cache/ngx_pagespeed
  ```

- **A cache directory you chose yourself:** the same two commands with your path. Do not use `chcon`: its label is lost at the next `restorecon` or file-system relabel.
- **Fetching:** the module fetches subresources over HTTP, including from the server itself over loopback, and the stock policy denies the web server outbound connections. Without the boolean below, resources are served unoptimized: `sudo setsebool -P httpd_can_network_connect 1`.
- **The optimizer worker:** the Apache module RPM installs the `pagespeed-optimizer` SELinux policy module and relabels `/var/cache/pagespeed-optimizer` and `/run/pagespeed-optimizer` itself; `sudo semodule -l | grep pagespeed-optimizer` confirms it is loaded. If the install could not load it, the package printed the retry command: `sudo semodule -i /usr/share/selinux/targeted/pagespeed-optimizer.pp`. The nginx module RPM does not ship this policy module, so on a host with only the nginx module nothing installs it: with SELinux enforcing, nginx cannot reach the worker's cache volume and notify socket, and in-place optimization through the worker stays off.
- **The optimizer worker on Enterprise Linux 10:** with the Apache package of 2.13.0 and earlier and SELinux enforcing, the worker did not start (`Failed to bind to /run/pagespeed-optimizer/notify.sock` in its journal), so in-place optimization stayed off. From 2.14.0 it starts. If you added the SELinux rules from our release notes for this, they are no longer needed after the update. Remove them then, as root:

  ```bash
  semanage fcontext -d '/run/pagespeed-optimizer(/.*)?'
  semanage fcontext -d -f s '/run/pagespeed-optimizer/notify\.sock'
  semanage fcontext -d -f s '/run/pagespeed-optimizer/notify\.sock\.health'
  ```

### Beacons causing unexpected POST requests

**Cause:** Filters like [`lazyload_images`](/docs/image-filters/#lazyload_images), `prioritize_critical_css`, and `add_instrumentation` use a [JavaScript beacon](/pagespeed-markers/#pagespeed-beacon) to report client-side data. The beacon sends POST requests to the beacon URL.

**Fix:**

- This is expected behavior, not an error.
- If you do not use beacon-dependent filters, you can disable the beacon: `pagespeed CriticalImagesBeaconEnabled false;`
- To suppress the `<noscript>` redirect tag inserted by some filters: `pagespeed SupportNoScriptEnabled false;`

### How to get more diagnostic information

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

- Check the admin page at `/pagespeed_global_admin/` for statistics, active filters, and cache status.
- Enable message history: set `MessageBufferSize` to a non-zero value, then view the messages on the Logs page, `/pagespeed_global_admin/#/logs`.
- Add the `debug` filter temporarily to see detailed rewriting information in HTML comments: `pagespeed EnableFilters debug;`
- Check nginx error logs for mod_pagespeed messages.

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

- Check the admin page at `/pagespeed_admin/` for statistics, active filters, and cache status.
- Enable message history: set `MessageBufferSize` to a non-zero value, then view the messages on the Logs page, `/pagespeed_admin/#/logs`.
- Add the `debug` filter temporarily: `ModPagespeedEnableFilters debug`
- Check Apache error logs for mod_pagespeed messages.

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

- **Windows Event Viewer:** Open Event Viewer and check **Windows Logs > Application** for entries from the source **PageSpeed**. Fatal errors and problems with the optimizer service are written here by default. For other warnings and errors, set `pagespeed UseEventLog on` in `pagespeed.config`. Look for mistakes in `pagespeed.config` itself in the message history.
- **Admin pages:** Navigate to `/pagespeed_admin/` for statistics, active filters, and cache status.
- **Message history:** Set `pagespeed MessageBufferSize 100000` in your config, then view the messages on the Logs page, `/pagespeed_global_admin/#/logs`. They are the messages of that application in the worker process that answers; see [Statistics and messages per worker process](/docs/iis-configuration/#per-worker-process).
- **Start-up status:** If the module cannot start for a site, a request from the server itself gets a page with the reason and an `X-Pagespeed-Init-Status` header; see [When a site does not start](/docs/iis-configuration/#init-status).
- **Error 500.19 after you edit `web.config`:** The installer registers the module for the whole server. Remove a second registration from the site's `web.config`.
- **DebugView:** Use the [Sysinternals DebugView](https://learn.microsoft.com/en-us/sysinternals/downloads/debugview) tool for real-time debug output. Enable debug logging by adding `pagespeed diagnose` to your server-level `pagespeed.config`. In DebugView, enable **Capture > Capture Global Win32** to see the output.
- **Debug filter:** Add `?PageSpeedFilters=+debug` to any URL to see detailed optimization decisions, timing data, and filter descriptions in HTML comments. The request needs the `RequestOptionOverride` token, or `AllowAllRequestOptions on` in the configuration; see [Request options](/docs/configuration/#request-options).
- **App pool permissions:** Verify that the IIS app pool identity has read access to `pagespeed.config` and write access to the cache directory. If the cache directory is not writable, open the site from the server itself: the module shows a page with the path, the identity and the error. With `UseEventLog on` the error is also in Event Viewer.

</div>

## Next steps

- [Worker configuration](/docs/worker-configuration/) — All worker flags and tuning
  options
- [API reference](/docs/api-reference/) — Protocol details for management socket
  and IPC
- [HTTP API Reference](/docs/http-api/) — REST and WebSocket endpoints for
  programmatic access
- [Web Console](/docs/workbench/) — Visual cache inspector, debug console, and
  real-time metrics
- [Deployment Guide](/docs/deployment/) — Production setup and monitoring
- [Hydrated pages](/docs/hydrated-pages/) — What is left unchanged on hydrated
  React, Next.js, Vue, Nuxt and Svelte pages, and what to do when one is missed
