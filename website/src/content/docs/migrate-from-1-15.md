---
title: 'Migrate from mod_pagespeed 1.15'
description: 'Move a 1.15 install to the current mod_pagespeed in place: one package upgrade adds the optimizer worker, most directives carry over; the cache starts new.'
order: 12
group: 'Upgrade and migrate'
menu: true
lastUpdated: 2026-12-26
datePublished: 2026-10-08
faq:
  - q: 'Does my 1.15 configuration carry over?'
    a: 'Most of it. The current mod_pagespeed keeps the same directives and the same filter names, and most 1.14 and 1.15 directives carry over; the [upgrade guide](/docs/upgrade/#settings-to-check-after-upgrading) lists the exceptions. On Apache, check your `.htaccess` files before you upgrade: since 2.9.0, `ModPagespeedMapOriginDomain`, `ModPagespeedMapProxyDomain` and `ModPagespeedCustomFetchHeader` give a 500 error there. The Apache packages add one file, `pagespeed_daemon.conf`, which points the module at the optimizer worker.'
  - q: 'Does the cache carry over?'
    a: 'No. The current release uses a newer cache format, so the cache starts empty and refills as traffic arrives. From 2.14.0 on, the module normally deletes the cache files 1.15 left under its file-cache path, so plan for an empty cache after a rollback too.'
---

The move from a 1.15 install is a package upgrade in place. The current mod_pagespeed
continues the 1.15 module lineage on top of a separate optimizer worker, keeps
the same directives and the same filter names, and installs from the same
signed repository your 1.15 packages came from. Most directives carry over; the
upgrade guide lists the
[settings to check](/docs/upgrade/#settings-to-check-after-upgrading). What you
gain is the worker.

## What changes

| In 1.15                                           | In the current mod_pagespeed                                                                                                                                                         |
| ------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| The module optimizes in process                   | The module still serves and rewrites in process; the `pagespeed-optimizer` worker builds optimized variants beside it and the module serves them from the shared cache |
| One package per web server                        | The Apache module package depends on `pagespeed-optimizer` at the same version; one upgrade command moves both                                                   |
| A Cyclone volume under the module's file-cache path | The module's own cache stays under the same path but starts empty; the worker keeps its volume under `/var/cache/pagespeed-optimizer/v4`                      |
| `X-Mod-Pagespeed` / `X-Page-Speed` headers        | Same names; the value is `on` instead of the version unless `ExposeVersionInHeaders on` is set                                                                  |
| Admin console at `/pagespeed_admin`               | Unchanged, plus an Overview page and panels for the worker                                                                                                     |

## Upgrade

On Apache, first look for directives that `.htaccess` files no longer accept.
Replace `/var/www` with the document roots of your sites:

```bash
sudo grep -RniE --include=.htaccess \
  '^[[:space:]]*ModPagespeed(MapOriginDomain|MapProxyDomain|CustomFetchHeader|ExperimentSpec.*alternate_origin_domain)' \
  /var/www
```

If it prints lines, move those directives to the server or virtual-host
configuration before you upgrade: since 2.9.0 they give a 500 error in
`.htaccess`, and `configtest` does not read those files.
[Check your .htaccess files](/docs/migrate-from-google-mod-pagespeed/#htaccess)
has the details. Then upgrade:

```bash
# Debian / Ubuntu
sudo apt-get update
sudo apt-get install --only-upgrade mod-pagespeed            # Apache
sudo apt-get install --only-upgrade nginx-module-pagespeed   # nginx
# AlmaLinux / RHEL / Rocky
sudo dnf upgrade mod-pagespeed             # Apache
sudo dnf upgrade nginx-module-pagespeed    # nginx
```

The `mod-pagespeed` package depends on `pagespeed-optimizer` at the exact same
version, so the Apache upgrade pulls the worker in. The nginx package
recommends the worker at the same version, so `apt-get` and `dnf` install it
by default (not with `--no-install-recommends` or `install_weak_deps=False`;
in that case run `sudo apt-get install pagespeed-optimizer` or `dnf install`
as its own command). Two directives hand nginx's in-place optimization to it;
see [Using the optimizer worker with nginx](/docs/installation-module/#using-the-optimizer-daemon-with-nginx).
The worker package adds the web server user to the `pagespeed` group whichever
package was installed first. Restart nginx afterwards so the membership takes
effect.

Then start things in order:

```bash
sudo systemctl restart pagespeed-optimizer   # the package starts it; make sure it is up
sudo systemctl restart apache2               # httpd on Enterprise Linux, or nginx
```

At boot the packaged unit orders the optimizer ahead of the web server and
counts it as started only once its notification socket exists. During the
upgrade itself, when you start things by hand, keep that order: optimizer
first, web server second.

On Apache the package also installs `pagespeed_daemon.conf`
(`/etc/apache2/conf-available/` on Debian and Ubuntu, `/etc/httpd/conf.d/` on
the Red Hat family), which sets `ModPagespeedDaemonSocketPath` and
`ModPagespeedDaemonVolumePath` to the worker's defaults, so the module reaches
the worker without editing any configuration. A file you created by hand
earlier at that path stops an unattended Debian upgrade with a dpkg prompt;
remove it before upgrading, or install with
`-o Dpkg::Options::=--force-confold` to keep it.

## The cache

The cache starts empty. A 1.15 install stores its cache in a Cyclone volume
under the module's file-cache path. The current module opens a new volume there,
in a newer format, and the optimizer worker opens its own under
`/var/cache/pagespeed-optimizer/v4`. The first requests after the upgrade are
misses and the cache refills as traffic arrives, so pick a quiet hour if your
origin is sensitive to that. The disk needs room for the old and the new
volumes during the upgrade.

From 2.14.0 on, the module normally deletes the old volume once no process has
it open, so plan for an empty cache after a rollback too.
[What happens to the old cache files](/docs/uninstall/#old-cache-files) lists
the exceptions.

## Platform notes

- **IIS / Windows Server.** The IIS package ships as a signed installer on the
  mod_pagespeed GitHub release: run the current MSI over the existing install
  and `iisreset`. Running the MSI takes every IIS site on the server down for
  the duration; plan a maintenance window. See
  [Install on IIS](/docs/install-iis/#install-the-module).
- **Debian 11 (bullseye).** Debian 11 is end of life and no longer supported,
  and the repository's bullseye suite carries no packages. Upgrade to Debian 12
  or later, then install the current packages.
- **cPanel EasyApache 4 (EL8).** The module runs without the optimizer worker.

## Verify

```bash
curl -s -o /dev/null -D - https://<your-domain>/ | grep -iE '^(x-mod-pagespeed|x-page-speed)'
```

The header name is unchanged; its value is `on` unless you set
`ExposeVersionInHeaders on`. Open the admin console's Overview page: the
optimizer card reads **Running** once the module has reached the worker, and the
Statistics page's `ipro_daemon_served` rises as in-place requests are answered
from the worker's cache. [Is it working?](/docs/is-it-working/) has the rest.

## Roll back

Roll the module and `pagespeed-optimizer` back together to the 1.15 packages
you ran. The cache starts empty again.
[Uninstall and rollback](/docs/uninstall/#roll-back-to-the-previous-release)
has the commands.
