---
title: 'Migrate from ngx_pagespeed'
description: 'Replace an open-source ngx_pagespeed build, compiled in or from a third-party package, with the signed mod_pagespeed nginx module: what carries over.'
order: 13
group: 'Upgrade and migrate'
menu: true
lastUpdated: 2026-12-26
datePublished: 2026-10-08
faq:
  - q: 'Do my pagespeed directives carry over from ngx_pagespeed?'
    a: 'Most of them. The native nginx module keeps the `pagespeed` directive surface and the classic filter names. A few retired filters and experimental options are accepted and ignored with a warning, and four directives are new. An `ExperimentSpec` that sets options above directory scope now fails at load, and `MapProxyDomain` no longer forwards visitor cookies or credentials to the mapped host; the [upgrade guide](/docs/upgrade/#settings-to-check-after-upgrading) lists the other settings to check. Seven removed names (listed under Configuration compatibility) are accepted with a deprecation warning since 2.9.0 and do nothing; earlier releases refuse to start with them. Delete them.'
  - q: 'Why does nginx refuse to load the new module?'
    a: 'Each module build is pinned to the exact nginx version your distribution ships. An nginx from another repository, including the one a third-party ngx_pagespeed package was built against, has a different version string and nginx refuses the module. Run the stock nginx, or contact us for a matching build.'
---

Already backed up? Go to the [steps](#steps).

The current mod_pagespeed continues the nginx port. If you run the open-source
`ngx_pagespeed` today, whether you compiled it into nginx yourself or
installed a third-party package build of it such as the GetPageSpeed packages,
the move is a package swap: remove the old module, install the signed
`nginx-module-pagespeed`, keep your `pagespeed` directives. Most of them carry
over; [Configuration compatibility](#configuration-compatibility) lists the
exceptions. The package loads the module itself, so after a restart your site
runs on a module built against current nginx and kept security-patched. For a fresh install
rather than a move, start at [PageSpeed for nginx](/nginx/).

## Before you start

Record what you run, and keep what you need to go back: the nginx configuration, the old module file, and the nginx version that module was built for. nginx refuses a module built for another version, so a rollback needs all three. Apart from the `systemctl` commands and the reinstall of a third-party package, the backup and rollback commands were checked in clean Debian 12 and AlmaLinux 9 containers with the distribution's nginx package.

Record what runs today (the same on every distribution):

```bash
# the nginx version; write it down
sudo nginx -v
# prints a line when nginx itself was built with ngx_pagespeed
sudo nginx -V 2>&1 | grep -o 'ngx_pagespeed[^ ]*'
# the header is present when the module is active
curl -s -o /dev/null -D - https://<your-domain>/ | grep -i '^x-page-speed'
```

Back up on Debian and Ubuntu:

```bash
sudo mkdir -p /root/ngx-pagespeed-backup
sudo cp -a /etc/nginx /root/ngx-pagespeed-backup/etc-nginx
# the old dynamic module, if there is one
sudo cp -a /usr/lib/nginx/modules/ngx_pagespeed*.so /root/ngx-pagespeed-backup/
```

Back up on Enterprise Linux: AlmaLinux, RHEL and Rocky:

```bash
sudo mkdir -p /root/ngx-pagespeed-backup
sudo cp -a /etc/nginx /root/ngx-pagespeed-backup/etc-nginx
# the old dynamic module, if there is one
sudo cp -a /usr/lib64/nginx/modules/ngx_pagespeed*.so /root/ngx-pagespeed-backup/
```

If `sudo nginx -V` shows a `--conf-path` outside `/etc/nginx`, back up that directory instead.

If the module is compiled into nginx, there is no module file. Keep the nginx binary itself:

```bash
# where the nginx binary is; write it down
sudo sh -c 'command -v nginx'
sudo cp -a "$(sudo sh -c 'command -v nginx')" /root/ngx-pagespeed-backup/nginx-binary
```

**Mind the nginx version.** Each `nginx-module-pagespeed` build is pinned to
the exact nginx version your distribution ships (see the
[compatibility table](/docs/installation-module/#nginx-compatibility)), and
nginx refuses to load a module built for another version. A third-party
ngx_pagespeed package usually targets, or comes with, an nginx from that same
third-party repository rather than the distribution's. Before you install,
decide whether to move nginx back to the distribution package too; otherwise
[contact us](/contact/) for a matching pinned build. If you are also upgrading
the distribution, read
[nginx: before you upgrade the distribution](/docs/migrate-from-google-mod-pagespeed/#nginx-distribution-upgrade)
first.

## Steps

1. **Remove the old module and its repository.** Uninstall the third-party
   package, and disable the repository it came from so the package manager
   cannot pick the old build again; for a compiled-in module, plan to replace
   the nginx binary with the distribution's. Leave your `pagespeed` directives
   in place.
2. **Install the signed module.** First
   [see which nginx you have](/docs/installation-module/#which-nginx). The commands
   below are for the distribution's own nginx. With nginx.org's nginx, use the
   package name and the extra `include` line from that step instead.

   ```bash
   curl -fsSL https://packages.modpagespeed.com/install.sh | sudo sh
   sudo apt-get install nginx-module-pagespeed    # Debian / Ubuntu
   sudo dnf install nginx-module-pagespeed        # AlmaLinux / RHEL / Rocky
   ```

3. **Remove the old `load_module` line.** The package loads
   `ngx_pagespeed_module.so` itself; remove any `load_module` line that named
   the old build, so that
   `sudo grep -Rns '^[[:space:]]*load_module.*pagespeed' /etc/nginx /usr/share/nginx/modules`
   shows exactly one line, the package's. If `nginx -t` then reports
   `unknown directive "pagespeed"`, no line loads the module; see
   [nginx: unknown directive "pagespeed"](/docs/nginx-unknown-directive-pagespeed/).
4. **Test and restart:** `sudo nginx -t && sudo systemctl restart nginx`.
5. **Verify:** `curl -s -o /dev/null -D - https://<your-domain>/ | grep -i '^x-page-speed'`. The header
   is present and reads `on` by default; set the server-wide
   [`ExposeVersionInHeaders`](/docs/configuration/#expose-version-in-headers) option
   if you want it to carry the module version. [Is it working?](/docs/is-it-working/) has
   the other checks.

The nginx package recommends the `pagespeed-optimizer` worker, so apt and dnf install it along with the module by default. nginx uses the worker only after you set `pagespeed DaemonSocketPath` and `pagespeed DaemonVolumePath`; see [Using the optimizer worker with nginx](/docs/installation-module/#using-the-optimizer-daemon-with-nginx).

## Configuration compatibility

| Directives and filters                                                                                                                                                                                                                             | Status in the current mod_pagespeed                                                                                                   |
| ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------- |
| `pagespeed on/off`, `RewriteLevel`, `EnableFilters`, `DisableFilters`, `ForbidFilters`, `Domain`, `MapOriginDomain`, `MapRewriteDomain`, `LoadFromFile`, the admin and statistics paths, `FetchHttps`, `UseNativeFetcher` and the rest of the [configuration reference](/docs/configuration/), except the rows below | Carry over; check the [changed defaults](/docs/upgrade/#changed-defaults) for options you leave unset |
| `MapProxyDomain` | Carries over, but no longer forwards visitor cookies, credentials or client-address headers to the mapped host. If that host relies on them, change that setup before you move |
| `ExperimentSpec` | Accepts only options that can be set per directory. A spec that sets any other option now fails at load; set such options outside the `ExperimentSpec` |
| `DistributeFetches`, `DistributedRewriteKey`, `DistributedRewriteServers`, `DistributedRewriteTimeoutMs`, `FileCacheCleanIntervalMs`, `FileCacheInodeLimit` and `MaxPrefetchJsElements` | Deprecated. From 2.9.0 on, nginx accepts these names and logs `pagespeed <Name> is deprecated and has no effect`, as Apache does. Earlier releases fail `nginx -t` with `not recognized`. Delete the lines; none has a replacement. The disk cache stays within `FileCacheSizeKb`. |
| `FileCachePath`                                                                                                                                                                                                                                    | Accepted; the module keeps its Cyclone volume under it                                                                        |
| `ShardDomain`                                                                                                                                                                                                                                      | Works, logs a deprecation warning: sharding hurts with HTTP/2 and HTTP/3. Remove it                                           |
| `UseExperimentalJsMinifier`                                                                                                                                                                                                                        | Accepted and ignored; the tokenizer-based minifier is the only one, the legacy minifier was removed                           |
| `ExperimentalCentralControllerPort`, `ExperimentalPopularityContestMaxInFlight`, `ExperimentalPopularityContestMaxQueueSize`                                                                                                                        | Accepted and ignored; the gRPC central controller was removed                                                                 |
| `in_place_optimize_for_browser`, `AllowVaryOn`, `PrivateNotVaryForIE`                                                                                                                                                                              | Retired: accepted with a warning, no effect. Remove them                                                                      |
| `defer_iframe`, `div_structure`, `explicit_close_tags`, `mobilize_precompute`, `split_html`, `split_html_helper`, `flush_subresources`, `make_google_analytics_async`                                                                               | Filter names still parse, log a warning and do nothing. Remove them                                                           |
| `insert_ga`, `AnalyticsID`                                                                                                                                                                                                                         | Deprecated with a warning: Universal Analytics stopped processing hits in 2023                                                |
| `DaemonSocketPath`, `DaemonVolumePath`, `DaemonApiSocketPath`, `DaemonServeStoredEncodings`                                                                                                                                                        | New: hand in-place optimization to the optimizer worker                                                                       |

These behaviours differ from ngx_pagespeed even where the directives carry over: a request's PageSpeed query parameters, headers and cookies enable core filters only unless you configure a `RequestOptionOverride` token or `AllowAllRequestOptions on` (so `?PageSpeedFilters=+debug` needs one of them; see [Request options](/docs/configuration/#request-options)), a request's `PageSpeed=on` no longer turns the module on where the configuration turns it off, and the module answers its own URLs only for the request as the client sent it, not after an internal redirect (see [Module URLs, internal redirects and off](/docs/installation-module/#nginx-internal-redirects)). The upgrade guide has the full list of [settings to check](/docs/upgrade/#settings-to-check-after-upgrading) and of [options that load with a warning](/docs/upgrade/#options-that-load-with-a-warning). Apart from the seven deprecated names above, no directive was renamed. Run `sudo nginx -t` before you restart: it prints every deprecation warning and stops at the first directive it rejects. The `.pagespeed.` resource URLs, the `X-Page-Speed`
header and the beacon paths are unchanged, so existing CDN rules keep working.

## The cache

The module keeps its cache in a Cyclone volume under `FileCachePath`. The
per-resource files an older ngx_pagespeed left in that directory are ignored,
not deleted, and resources are re-optimized on first request, so expect a
brief warm-up. Cache contents persist across restarts, so the warm-up is a
one-time cost. Remove the old per-resource files once the new module has run
for a while; leave the Cyclone volume beside them alone.

## Roll back

A rollback puts back the old module and the nginx version it was built for. If you moved nginx to the distribution's package for this migration, nginx has to go back as well: the old module does not load into another nginx version. The steps use the backup from [Before you start](#before-you-start).

1. **Stop nginx and remove the new module.** `apt-mark manual nginx` and `--noautoremove` keep nginx installed when the module package brought it in.

   ```bash
   sudo systemctl stop nginx
   # Debian / Ubuntu
   sudo apt-mark manual nginx
   sudo apt-get remove nginx-module-pagespeed
   # AlmaLinux / RHEL / Rocky
   sudo dnf remove --noautoremove nginx-module-pagespeed
   ```

   Remove `pagespeed-optimizer` too if nothing else on the server uses it.

2. **Put the old configuration back.** This also undoes every other change made in `/etc/nginx` since the backup; the current files stay in `/etc/nginx.new`. It removes the `DaemonSocketPath` and `DaemonVolumePath` directives as well, which the old module does not know. Restore to the directory you backed up from; the commands use `/etc/nginx`.

   ```bash
   sudo mv /etc/nginx /etc/nginx.new
   sudo cp -a /root/ngx-pagespeed-backup/etc-nginx /etc/nginx
   ```

3. **Put back the nginx the old module was built for.** That is the version you wrote down before you started. Reinstall that nginx package from the repository it came from, or, for a compiled-in module, put the saved binary back:

   ```bash
   sudo cp -a /root/ngx-pagespeed-backup/nginx-binary <the path you wrote down>
   ```

   With a compiled-in module, skip step 4.

4. **Restore the old module file and its `load_module` line.**

   ```bash
   # Debian / Ubuntu
   sudo mkdir -p /usr/lib/nginx/modules
   sudo sh -c 'cp -a /root/ngx-pagespeed-backup/ngx_pagespeed*.so /usr/lib/nginx/modules/'
   # AlmaLinux / RHEL / Rocky
   sudo sh -c 'cp -a /root/ngx-pagespeed-backup/ngx_pagespeed*.so /usr/lib64/nginx/modules/'
   ```

   The `load_module` line you removed in step 3 of the migration comes back with the restored `/etc/nginx` if it was there; if the check below shows no line, add it at the top of `/etc/nginx/nginx.conf`. On Enterprise Linux a line in `/usr/share/nginx/modules` is not in the backup. Check that exactly one line loads the module:

   ```bash
   sudo grep -Rns '^[[:space:]]*load_module.*pagespeed' /etc/nginx /usr/share/nginx/modules
   ```

5. **Test and start:** `sudo nginx -t && sudo systemctl start nginx`.

If the old module came from a third-party package, run the steps in the same order: step 1, then step 2 to restore the saved configuration. Before step 3, enable the old repository again if you disabled it, and disable ours: the old package can have the same name, `nginx-module-pagespeed`, and with both repositories enabled the package manager can install our module again. On Debian and Ubuntu, remove our list file; with dnf, leave our repository out of the install command. Then reinstall the old nginx and module packages from the old repository.

```bash
# Debian / Ubuntu
sudo rm /etc/apt/sources.list.d/modpagespeed.list
sudo apt-get update
# AlmaLinux / RHEL / Rocky
sudo dnf install --disablerepo=modpagespeed nginx-module-pagespeed
```

Step 4 restores the saved module file and checks the `load_module` line, and step 5 tests the configuration and starts nginx. [Uninstall and rollback](/docs/uninstall/) covers removing the packages for every server; it does not replace the steps above.
