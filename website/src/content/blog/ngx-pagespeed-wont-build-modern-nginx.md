---
title: "ngx_pagespeed won't build on nginx 1.23+: errors and fix"
description: "Why archived ngx_pagespeed fails to compile on nginx 1.23+ (header API change, sys_siglist, no arm64 PSOL), and the prebuilt module for apt or dnf."
date: 2026-06-06
lastUpdated: 2026-12-10
tags: ['ngx_pagespeed', 'nginx', 'migration', 'troubleshooting']
product: '1.1'
howTo:
  name: 'Install the prebuilt nginx-module-pagespeed instead of compiling ngx_pagespeed'
  description: 'Replace a failing from-source ngx_pagespeed build with the signed, prebuilt nginx-module-pagespeed package from packages.modpagespeed.com, on Debian, Ubuntu, AlmaLinux, RHEL or Rocky.'
  steps:
    - name: 'Add the signed repository'
      text: 'Run curl -fsSL https://packages.modpagespeed.com/install.sh | sudo sh. The script detects your distro, installs the GPG signing key, and writes the apt or yum source file.'
    - name: 'Install the module'
      text: 'On Debian or Ubuntu, run sudo apt-get install nginx-module-pagespeed. On AlmaLinux, RHEL or Rocky 9 and 10, run sudo dnf install nginx-module-pagespeed. The package loads the module itself, so there is no load_module line or .so path to wire up by hand.'
    - name: 'Restart and verify'
      text: 'Run sudo nginx -t, then restart nginx, and confirm the module is live by checking for the X-Page-Speed response header.'
---

If you have tried to build ngx_pagespeed against nginx 1.23 or later, you have probably seen one of these:

```
error: request for member 'elts' in 'r->headers_out.cache_control', which is of pointer type 'ngx_table_elt_t*'
cannot convert 'ngx_table_elt_t**' to 'ngx_array_t*'
```

```
undefined reference to `sys_siglist'
```

```
make: *** [build] Error 2
```

The first is typical compiler output on nginx 1.23 and later; the exact path, line and member name depend on your nginx and compiler version. The same `./configure --add-module=...` recipe that produced a clean nginx binary on Ubuntu 18.04 now stops partway through. The cause is in nginx and the toolchain under it, not in your config.

If the build did finish on another box and you copied the module over, nginx can still refuse it at startup. Typical output:

```
module "/usr/lib/nginx/modules/ngx_pagespeed.so" version 1022001 instead of 1024000
```

That means the module was compiled against nginx 1.22.1 and the nginx loading it is 1.24.0. A dynamic module only loads into the exact nginx version it was built for.

## What the errors mean

ngx_pagespeed is a thin nginx module. The optimization work lives in [PSOL, the PageSpeed Optimization Libraries](/psol/): a large precompiled C++ artifact the build downloads and links against. The module's own source is compiled against your nginx. PSOL was compiled years ago against the toolchain and glibc of its day. Each half breaks in its own way.

### nginx 1.23 changed how response headers are stored

nginx 1.23.0 (June 2022) changed an internal API. Header lines that can appear more than once, such as `Cache-Control` in `r->headers_out.cache_control`, used to be an `ngx_array_t` of header pointers. Since 1.23.0 the field is a pointer to an `ngx_table_elt_t`, and repeated headers form a linked list through each element's `next` field. Request headers such as `Cookie` and `X-Forwarded-For` moved the same way.

The last ngx_pagespeed release still treats `cache_control` as an array: it reads and grows the field as an `ngx_array_t`. On 1.23 and later that code does not compile. The compiler reports a member that does not exist on a pointer, or a pointer type it cannot convert to `ngx_array_t *`. This is a source change, so no compiler flag gets around it. The module code has to be ported to the linked-list API.

### The prebuilt PSOL no longer fits the system

- **`sys_siglist` removed from glibc.** glibc 2.32 (2020) dropped the long-deprecated `sys_siglist` symbol from what new programs can link against, in favor of `strsignal()`. The precompiled PSOL references it. On a distro with glibc 2.32 or newer (Ubuntu 22.04 and later, Debian 12 and later, RHEL 9 and its rebuilds) the link step fails with `undefined reference to 'sys_siglist'`. This is a common report.
- **Toolchain drift.** PSOL was built with an older GCC and libstdc++, before OpenSSL 3.0 (September 2021). Current distros ship GCC 11 to 15 and OpenSSL 3, so a from-source PSOL rebuild has to be patched for both.
- **No ARM build.** The prebuilt PSOL was published for x86 Linux only. On an arm64 server there is no PSOL to download, so the build cannot start, whatever your nginx version.

You can check the version gap yourself. As of late 2026, nginx.org publishes 1.30 as the stable branch. The last PSOL build predates that by a wide margin.

## Why upstream stopped tracking nginx

ngx_pagespeed was solid, open-source infrastructure, built and contributed to throughout the Google era. The project moved to the Apache Incubator in 2017 and the podling retired in 2023, and the upstream `apache/incubator-pagespeed-ngx` repository is no longer actively developed. PSOL has not been rebuilt for new glibc, new compilers, OpenSSL 3 or arm64.

So when you `git clone` upstream and point `--add-module` at it on a 2026 box, you compile module code written for the pre-1.23 header API and link a years-old binary into a current toolchain. `./configure` flags cannot fix either.

## Two paths from here

**Path one: keep patching the from-source build.** You can keep it alive for a while. The recipe is roughly: port the header handling to the 1.23 linked-list API, rebuild PSOL from source with its bundled APR patched to use `strsignal()` instead of `sys_siglist`, and pin an older GCC. On arm64 there is no prebuilt PSOL, and the source build was never set up for arm64. It can be made to work on a given box on a given day. Every nginx upgrade, glibc bump or base-image change can break it again, on production servers you own. You end up maintaining a fork of a build system upstream no longer updates.

**Path two: stop compiling.** The optimization work mod_pagespeed does still works: image recompression, WebP, CSS and JS minification, cache extension with [content-hashed URLs](/blog/content-hash-urls/), critical CSS. The part that broke is the from-source build. We maintain the module and ship it prebuilt and signed from a package repository. There is nothing to download or compile.

## Installing the prebuilt module

mod_pagespeed is the maintained continuation of the open-source module: the same native, in-process nginx module, built for current distros and pinned to each distro's stock nginx. It is open source under the Apache License 2.0, free to run in production, and serves from a signed apt and yum repository at `packages.modpagespeed.com`.

One line adds the repo. It detects the distribution, installs the GPG signing key, and writes the source file:

```sh
curl -fsSL https://packages.modpagespeed.com/install.sh | sudo sh
```

Then install the nginx module:

```sh
sudo apt-get install nginx-module-pagespeed   # Debian/Ubuntu
sudo dnf install nginx-module-pagespeed       # AlmaLinux/RHEL/Rocky
```

The package loads the module itself (through `/etc/nginx/modules-enabled/` on Debian and Ubuntu, `/usr/share/nginx/modules/` on the RHEL family), so add no `load_module` line. Most `pagespeed` directives carry over unchanged; check [Migrate from ngx_pagespeed](/docs/migrate-from-ngx-pagespeed/) for the seven deprecated names: the current module accepts them with a warning and they do nothing, so delete them. Enable it in your `http {}` block the same way you always did:

```nginx
pagespeed on;
pagespeed FileCachePath /var/cache/ngx_pagespeed;
```

Restart, then verify the module is live by checking the response header it adds. Run this on the server:

```sh
sudo nginx -t && sudo systemctl enable nginx && sudo systemctl restart nginx
curl -s -o /dev/null -D - -H 'Host: <your-domain>' http://127.0.0.1/ | grep -i '^x-page-speed'
# X-Page-Speed: on
```

The `enable` matters on the RHEL family, where an nginx that `dnf` just pulled in does not start at boot otherwise. The header reads `on` by default; it shows the version only with the [`ExposeVersionInHeaders`](/docs/configuration/#expose-version-in-headers) option. If the header is there, the module is loaded.

The [module install guide](/docs/installation-module/) also covers the admin console and the RHEL family's server-block layout.

## Which distros and architectures

Each prebuilt `.so` is pinned to its distro's stock nginx version, because nginx refuses to load a module built for a different version and `--with-compat` does not relax that check. The repository currently covers:

| Distro | Stock nginx | Architectures |
| --- | --- | --- |
| Debian 12 | 1.22.1 | amd64, arm64 |
| Debian 13 | 1.26.3 | amd64, arm64 |
| Ubuntu 22.04 | 1.18.0 | amd64, arm64 |
| Ubuntu 24.04 | 1.24.0 | amd64, arm64 |
| Ubuntu 26.04 | 1.28.3 | amd64, arm64 |
| AlmaLinux / RHEL / Rocky 9 | 1.20.1 | x86_64, aarch64 |
| AlmaLinux / RHEL / Rocky 10 | the distro's stock nginx | x86_64 |

So arm64 servers are covered on Debian, Ubuntu and the RHEL 9 family. If you run nginx.org's stable nginx instead of your distro's, a separate `nginx-module-pagespeed-nginxorg` package covers it on Debian 13, Ubuntu 24.04 and the RHEL 9 family, on amd64 (x86_64) only. A hand-rolled nginx outside those builds still needs a module compiled against its exact version; the [nginx compatibility table](/docs/installation-module/#nginx-compatibility) lists every packaged version. The [Apache module](/apache/) ships the same way (`mod-pagespeed` via apt or dnf), so a mixed Apache and nginx fleet stays on one repository.

## Adding the optimizer worker {#when-to-reach-for-20-instead}

The module on its own is the smallest change. If you are reworking this part of the stack anyway, the optimizer worker can sit beside it: it builds image, CSS and JavaScript variants off the request path, and the module serves the one that fits each client. The [install guide](/docs/installation-module/) covers the pairing.

## The short version

The from-source ngx_pagespeed build fails on modern nginx for two reasons. nginx 1.23 turned multi-value headers such as `cache_control` from arrays into linked lists, and the archived module code still treats them as arrays. The precompiled PSOL libraries reference symbols that current glibc and toolchains no longer provide (`sys_siglist` most often), and they were never built for arm64. The upstream repository is no longer actively developed, so neither will be fixed there. You can keep patching the from-source build, or install the signed, prebuilt module with apt or dnf and skip the compile entirely.

The [ngx_pagespeed alternatives](/alternatives/ngx-pagespeed/) page lays out the options side by side. Install and configuration steps are on [PageSpeed for nginx](/nginx/) and [apt + yum setup](/download/apt-yum/).
