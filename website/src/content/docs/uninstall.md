---
title: 'Uninstall and rollback'
description: 'Remove mod_pagespeed per shape (apt, dnf, cPanel, Docker, Helm, IIS, NuGet), what each leaves behind, cache cleanup, and rolling back a release.'
order: 56
group: 'Operate'
lastUpdated: 2026-12-24
datePublished: 2026-10-08
faq:
  - q: 'Does removing the packages delete the cache?'
    a: 'On Debian and Ubuntu, not on `remove`; `apt-get purge` deletes the worker cache at its default location, `/var/cache/pagespeed-optimizer`. On the Red Hat family, which has no purge step, `dnf remove` keeps it from 2.13.0 (earlier releases deleted it); delete it by hand. A relocated cache directory and the module cache under `FileCachePath` are yours to delete, on every distribution.'
  - q: 'Can I roll back to the previous release?'
    a: 'Yes. Roll the module and the `pagespeed-optimizer` worker back together, optimizer first. Going back past a release that changed the cache format, as 2.14.0 did, starts with an empty cache, because the old cache files are deleted after the upgrade.'
---

Removing mod_pagespeed is the reverse of installing it: take the module
out of the web server, stop the worker, then decide what to do with the cache
and configuration each shape leaves behind. The last section covers rolling
back to a previous release instead.

Before you remove the module, remove or comment out the `pagespeed` directives
and, on nginx, any `load_module` line you added by hand: a web server that starts with
directives from a module that is gone fails to start.

## Apache and nginx packages

```bash
# Debian / Ubuntu: keep the configuration files, or purge them
sudo apt-mark manual apache2                                     # Apache: keep Apache when the module pulled it in
sudo apt-get remove mod-pagespeed pagespeed-optimizer            # Apache
sudo apt-mark manual nginx                                       # nginx: keep nginx when the module pulled it in
sudo apt-get remove nginx-module-pagespeed pagespeed-optimizer   # nginx
sudo apt-get purge  mod-pagespeed pagespeed-optimizer            # also removes configuration and the default cache
# AlmaLinux / RHEL / Rocky
sudo dnf remove --noautoremove mod-pagespeed pagespeed-optimizer            # Apache: --noautoremove keeps httpd
sudo dnf remove --noautoremove nginx-module-pagespeed pagespeed-optimizer   # nginx: --noautoremove keeps nginx
sudo systemctl restart apache2   # httpd on Enterprise Linux, or nginx
```

On nginx, restart after removing the module; do not reload. With 2.13.0 or
earlier, a later reload can stop nginx.

:::warning[Removing the module package can take the web server with it]
When the module package pulled the web server in as a dependency, the package
manager counts it as unused once the module is gone. `dnf remove` without
`--noautoremove` removes it in the same transaction, including `httpd`,
`httpd-core` and `mod_http2` for Apache and `nginx`, `nginx-core` and
`nginx-filesystem` for nginx. On Debian and Ubuntu the next
`apt-get autoremove` removes it, including `apache2`, `apache2-bin`,
`apache2-data` and `apache2-utils` for Apache and `nginx` for nginx, unless
`apt-mark manual apache2` or `apt-mark manual nginx` ran first.
`apt-get remove` or `purge` on its own leaves the web server installed.
:::

What stays after `remove` on Debian and Ubuntu (`purge` deletes the
configuration and the default cache):

- The module configuration: `pagespeed.conf` and `pagespeed_daemon.conf` under
  `/etc/apache2/`, and your own nginx `pagespeed` directives.
- The worker's host overrides, `/etc/default/pagespeed-optimizer`, and
  `/etc/pagespeed-optimizer/daemon.env`.
- The worker cache at `/var/cache/pagespeed-optimizer`. `purge` removes only
  this default location; a relocated cache directory is yours to remove, and
  so is the module's own cache under `FileCachePath`
  (`/var/cache/ngx_pagespeed` in the nginx examples).
- The repository: `/etc/apt/sources.list.d/modpagespeed.list` and
  `/usr/share/keyrings/modpagespeed-archive-keyring.gpg`, or
  `/etc/yum.repos.d/modpagespeed.repo` and
  `/etc/pki/rpm-gpg/RPM-GPG-KEY-modpagespeed`. Delete them to stop the
  repository from being offered.

On the Red Hat family, rpm has no purge step. From 2.13.0, `dnf remove` keeps
the worker cache at `/var/cache/pagespeed-optimizer` and
`/etc/pagespeed-optimizer/daemon.env` (the generated tokens), and a reinstall
uses the same tokens; earlier releases deleted both. To delete them:
`sudo rm -rf /etc/pagespeed-optimizer /var/cache/pagespeed-optimizer`. The
configuration files follow rpm's own rule: one you did not edit
(`/etc/httpd/conf.d/pagespeed.conf`, `pagespeed_daemon.conf` and
`/etc/default/pagespeed-optimizer`) is deleted, and one you edited stays,
renamed with a `.rpmsave` suffix. The repository files stay, as above.

On cPanel / EasyApache 4: `sudo dnf remove ea-apache24-mod_pagespeed`. The
package's uninstall script reloads EA4 Apache, so the module is gone at once;
`/etc/apache2/conf.d/pagespeed.conf` is a `%config(noreplace)` file in the
package, so rpm keeps it as `pagespeed.conf.rpmsave` only if you edited it. See
[cPanel / EasyApache 4](/docs/cpanel/#uninstall).

## Docker

```bash
docker compose down        # stop and remove the containers; the cache volume stays
docker compose down -v     # also remove the cache volume
docker rmi ghcr.io/we-amp/pagespeed-nginx:<tag> ghcr.io/we-amp/pagespeed-worker:<tag>
```

A `docker run` of the combined image stops with `docker stop`; `--rm` removes
the container, and `docker rmi ghcr.io/we-amp/pagespeed-combined:latest`
removes the image.

## Helm

```bash
helm uninstall pagespeed
```

This removes every resource the chart created (Deployment, Service, Ingress,
HPA). The `emptyDir` cache goes with the pods.

## IIS

:::warning[Maintenance window]
Running the MSI — to install, upgrade, repair or uninstall the module — takes
every IIS site on the server down for the duration, not only the sites it
optimizes. The installer stops the Windows Process Activation Service (WAS)
and the World Wide Web Publishing Service (W3SVC), force-kills any `w3wp.exe`
worker process still running, and starts IIS again when it is done; anything
else that depends on WAS, such as the WCF non-HTTP activation services
(net.tcp, net.pipe, net.msmq), is stopped with it and not restarted. In-flight
requests are dropped. Plan a maintenance window.
:::

1. Remove the `pagespeed` directives you no longer want, or leave the
   `pagespeed.config` files in place for a later reinstall.
2. _Apps & features_ (or _Programs and Features_) → uninstall the mod_pagespeed
   IIS module, then `iisreset`.
3. The cache and configuration directories under `%ProgramData%\We-Amp\` stay
   on disk; delete them for a clean slate.

## ASP.NET Core

```bash
dotnet remove package WeAmp.PageSpeed.AspNetCore
```

Remove `AddPageSpeed()` and `UsePageSpeed()` from `Program.cs` and the
`PageSpeed` section from `appsettings.json`. The cache volume lives at the
path you configured under `PageSpeed:Cache`; delete it once the app no longer
runs the middleware. See
[ASP.NET Core settings](/docs/aspnet-configuration/#cache-volume).

## Roll back to the previous release

Roll the module and the `pagespeed-optimizer` worker back together: they are a
matched pair, and a module and a worker on different cache formats do not
share a cache. Start the optimizer first, then the web server.

**Packages.** If the repository still offers the previous version, pin both
packages. The module and the worker have different version strings: the module
carries a release suffix (`2.11.0-r1` on Debian and Ubuntu, `2.11.0-1` on
AlmaLinux, RHEL and Rocky), the worker does not (`2.11.0`). Each module package
requires one exact worker version, and the package manager does not pick an
older worker for you, so naming only the module fails or leaves the newer
worker in place. The worker version is not always the module version without
its suffix, so read it from the module's dependency instead of guessing:

```bash
# Debian / Ubuntu: list the module versions, then read the worker it requires
apt-cache policy mod-pagespeed
apt-cache show mod-pagespeed=2.11.0-r1 | grep ^Depends
#   Depends: ..., pagespeed-optimizer (= 2.11.0)
sudo apt-get install mod-pagespeed=2.11.0-r1 pagespeed-optimizer=2.11.0

# AlmaLinux / RHEL / Rocky
dnf --showduplicates list mod-pagespeed
dnf repoquery --requires mod-pagespeed-2.11.0-1 | grep pagespeed-optimizer
#   pagespeed-optimizer = 2.11.0
sudo dnf downgrade mod-pagespeed-2.11.0-1 pagespeed-optimizer-2.11.0-1

# If your configuration names the cache path, change it back first (see below)
sudo systemctl restart pagespeed-optimizer && sudo systemctl restart apache2   # or nginx
```

Replace `2.11.0` with the release you are rolling back to. On Debian and Ubuntu,
`apt-get` can ask about settings files that you edited, as it does for an upgrade.
Keep your version: that is the default answer. If you pass `-y` or run it from a
script, add these options, or it can stop with exit code 100:

```bash
sudo apt-get install -y --allow-downgrades \
  -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold \
  mod-pagespeed=2.11.0-r1 pagespeed-optimizer=2.11.0
```

If it stopped at a question and left the packages half installed, run
`sudo dpkg --configure -a --force-confold`.

On nginx, the module package is `nginx-module-pagespeed`
(`2.11.0-r1~<codename>` on Debian and Ubuntu, `2.11.0-1.el9` on AlmaLinux,
RHEL and Rocky). Pin it in place of `mod-pagespeed`, together with the worker
version it recommends. The nginx packages only recommend the worker, they do
not require it, so read the `Recommends` line, not `Depends`:

```bash
apt-cache show nginx-module-pagespeed=2.11.0-r1~noble | grep ^Recommends
sudo apt-get install nginx-module-pagespeed=2.11.0-r1~noble pagespeed-optimizer=2.11.0

dnf repoquery --recommends nginx-module-pagespeed-2.11.0-1.el9 | grep pagespeed-optimizer
sudo dnf downgrade nginx-module-pagespeed-2.11.0-1.el9 pagespeed-optimizer-2.11.0-1
```

Releases 2.8.2 and earlier of the nginx packages have no `Recommends` line.
Module 2.8.2 pairs with worker 2.8.1, because there is no worker 2.8.2; earlier
releases use the same version number as the module.

The `nginx-module-pagespeed-nginxorg` package, for nginx.org's nginx, is built
against one exact nginx release (2.11.0 needs nginx 1.30.8). Rolling it back
therefore also pins nginx to the version in its `Depends`. Copy the module's
version string from `apt-cache madison nginx-module-pagespeed-nginxorg`, then
read what it needs:

```bash
apt-cache show nginx-module-pagespeed-nginxorg=<module version> | grep -E '^(Depends|Recommends)'
sudo apt-get install nginx-module-pagespeed-nginxorg=<module version> \
  nginx=<nginx version from Depends, e.g. 1.30.8-1~noble> pagespeed-optimizer=2.11.0
```

Otherwise install the `.deb` or `.rpm` files you kept from the previous
release (`dpkg -i`, or `dnf install ./<file>.rpm`).

If your web-server configuration names the optimizer's cache path, change it
back to the directory of the release you return to, after the package command and
before the restarts: releases 2.5 through 2.13 use
`/var/cache/pagespeed-optimizer/v3/cache`, 2.14.0 uses
`/var/cache/pagespeed-optimizer/v4/cache`.

**Docker.** Set the previous tag in `deploy/.env` (`PAGESPEED_VERSION=`) and
run `docker compose up -d`; both images move together.

**Helm.** `helm history pagespeed` lists the revisions, and
`helm rollback pagespeed <revision>` returns to one.

**IIS.** Uninstall the current module, run the previous MSI, `iisreset`. Each
MSI run takes every IIS site on the server down for the duration (see
[IIS](#iis) above).

**ASP.NET Core.** Pin the previous package version in the project file
(`<PackageReference Include="WeAmp.PageSpeed.AspNetCore" Version="<version>" />`)
and redeploy.

### What happens to the old cache files {#old-cache-files}

A release that changes the cache format opens new cache files and never reads
the old ones. Up to 2.13 the old files stayed on disk until you deleted them.
From 2.14.0 on they are deleted, so a rollback to 2.13 or earlier starts with
an empty cache:

- **The optimizer** deletes old cache files in its own cache directory when it
  starts, on every install type. From 2.14.0 on, the packages use
  `/var/cache/pagespeed-optimizer/v4`, and the deb and rpm packages then remove
  the old directories `v1`, `v2` and `v3` beside it. A directory stays, without
  its cache files, when it holds saved settings (`pagespeed.json`) or a file the
  optimizer did not write, when its access rules (`rsl_cap_enforcement`) are on,
  or when your web-server configuration or the optimizer's own settings still
  name it. A `v1` directory that is still named keeps its cache files as well.
- **The Apache and nginx modules and the Envoy filter** delete old files of
  their own cache, under `FileCachePath`, when the server starts or reloads.
  They also delete files of another cache size that were not written for 24
  hours. On IIS this applies only to the per-site directories the module makes
  itself.

A file that a running process still has open stays until a later start. On a
network file system such as NFS nothing is deleted: remove old files there by
hand. A cache from before 2.1.0 under `/var/lib/pagespeed-optimizer` is
not deleted either.

An upgrade never deletes saved optimizer settings (`pagespeed.json`). With the
packages, settings you save after the upgrade are in
`/var/cache/pagespeed-optimizer/v4/pagespeed.json`. The earlier release does not
read that file, and when you upgrade again, it is used instead of settings you
saved in the meantime.

After a rollback, the cache files of the newer release stay on disk. To free the
space, delete only those files: `cache-*` in `v4` for the packages, `cache-10-*`
in the data directory for containers, and `cyclone-10-*` and `cyclone.dat-10-*`
under `FileCachePath` for the modules. Before you delete the whole `v4`
directory, copy `pagespeed.json` somewhere safe.
