---
title: 'Install the module on Apache and nginx'
seoTitle: 'Install mod_pagespeed on Apache and nginx: signed packages'
description: 'Install the native mod_pagespeed module for Apache and nginx from the signed package repository: distributions, nginx compatibility, worker pairing.'
order: 3
group: 'Install'
menu: true
navLabel: 'Install on Apache and nginx'
lastUpdated: 2026-12-26
faq:
  - q: 'Is there a native nginx module for mod_pagespeed?'
    a: 'Yes. The native Apache and nginx module ships from the signed packages.modpagespeed.com repository — the same channel mod_pagespeed 1.15 uses.'
  - q: 'How do I run mod_pagespeed on nginx today?'
    a: 'Two options. Install the native nginx module — a dynamic module from the signed packages.modpagespeed.com repository, built for Debian and Ubuntu on amd64 and arm64 and pinned to each distribution stock nginx (1.18 to 1.28). Or put the Docker / nginx reverse proxy in front of your origin. Install the optimizer worker (pagespeed-optimizer) and the module, in either order, and set pagespeed DaemonSocketPath and pagespeed DaemonVolumePath in the server block so the module hands in-place optimization to the worker; the module also runs without the worker, on its own filters only.'
---

mod_pagespeed ships a native module for Apache and nginx. You have three
working options:

- **Native Apache module** — install from the signed
  [packages.modpagespeed.com repository](/download/apt-yum/), or the
  [cPanel / EasyApache 4 guide](/docs/cpanel/) on cPanel hosts.
- **Native nginx module** — install from the signed
  [packages.modpagespeed.com repository](/download/apt-yum/).
- **Docker / nginx reverse proxy** — run the
  [Docker / nginx reverse proxy](/docs/installation-docker/) in front of your
  origin.

Machine-readable recipes for coding agents: [modpagespeed.com/recipes/nginx.md](https://modpagespeed.com/recipes/nginx.md) and [modpagespeed.com/recipes/apache.md](https://modpagespeed.com/recipes/apache.md) (see [Install with a coding agent](/docs/agent-install/)).

## Native Apache module

The signed repository at `packages.modpagespeed.com` ships the Apache module
(`mod-pagespeed`) — the same channel mod_pagespeed 1.15 uses — for Apache
2.4+:

```bash
curl -fsSL https://packages.modpagespeed.com/install.sh | sudo sh
sudo apt-get install mod-pagespeed   # Debian/Ubuntu
sudo dnf install mod-pagespeed       # AlmaLinux/RHEL/Rocky
sudo systemctl restart apache2       # Debian/Ubuntu
sudo systemctl restart httpd         # RHEL family
```

The module keeps the same directive surface and filter names, and most
directives of an existing mod_pagespeed configuration carry over. Replacing an
older module? The upgrade guide lists the
[settings to check](/docs/upgrade/#settings-to-check-after-upgrading), and
[your .htaccess files](/docs/migrate-from-google-mod-pagespeed/#htaccess) need a
check before you restart Apache. The
[configuration reference](/docs/configuration/) has the full directive set. The package also drops a default `pagespeed.conf` (in
`/etc/apache2/mods-available/` on Debian/Ubuntu, `/etc/httpd/conf.d/` on
RHEL) — edit that file to turn filters on. The admin console
(`/pagespeed_admin/` and `/pagespeed_global_admin/`) is on after install and
limited to localhost; see the [admin console](/docs/admin-console/). The Apache packages also install the
configuration that points the module at the `pagespeed-optimizer` worker, so the
module reaches the worker without further configuration;
[Use the optimizer worker with Apache](/docs/optimizer-worker-apache/) explains it.
[The Apache page](/apache/) has the short version, with the config file
locations and the move from mod-pagespeed-stable.

**SELinux (Enterprise Linux).** The RPM installs the SELinux policy for the
optimizer worker itself. On Enterprise Linux 10 this works from 2.14.0. One step
is yours: allow Apache to open network
connections, because the module fetches stylesheets, scripts and images over
HTTP, also from the server itself. Without it, those files are served
unoptimized:

```bash
sudo setsebool -P httpd_can_network_connect 1
```

Checks and other causes are under
[SELinux blocks mod_pagespeed](/docs/troubleshooting/#selinux-blocks-mod_pagespeed).

Running Apache under cPanel/WHM? Use the signed EasyApache 4 RPM instead —
see the [cPanel / EasyApache 4 guide](/docs/cpanel/). See
[Install from packages.modpagespeed.com](/download/apt-yum/) for the full
distribution matrix (including the yum packages) and the nginx module.

### Apache: error pages and internal redirects

A request that Apache answers with a local error page (`ErrorDocument`) gets
that error page, not an optimized resource, in-place optimized content or
proxied content. A request that a rewrite or an internal redirect sends to
another file or server is served as Apache serves it, without in-place
optimization. With `ModPagespeed off`, a request's `PageSpeed=on` does not
turn the module on; use `ModPagespeed standby` where requests should be able
to.

If your configuration refuses, or answers as not found, requests for files
that are not on disk before the module handles them, and sets a local
`ErrorDocument` for that status, URLs of optimized resources (names containing
`.pagespeed.`) under those locations get the error page. Exempt them from the
rule, for example with `RewriteCond %{REQUEST_URI} !\.pagespeed\.` before a
`RewriteCond %{REQUEST_FILENAME} !-f` rule that returns 403 or 404.

## Native nginx module

First [see which nginx you have](#which-nginx): your distribution's nginx and
nginx.org's nginx take different module packages.

The signed repository at `packages.modpagespeed.com` ships the native nginx
module (`nginx-module-pagespeed`) — the same channel mod_pagespeed 1.15 uses —
for Debian and Ubuntu on amd64 and arm64, and for AlmaLinux, RHEL and Rocky 9
and 10. It is the ngx_pagespeed port of mod_pagespeed, built from the
mod_pagespeed source, and it loads into the nginx your distribution ships.
Each build is pinned to that distribution's stock nginx (1.18 through 1.28),
so there is no version to match by hand.
Which nginx builds exist, and how to move from ngx_pagespeed, is on
[the nginx page](/nginx/).

:::note[Two nginx modules, one file name]
Two different nginx modules install a file named `ngx_pagespeed_module.so`.
The **native nginx module** on this page comes from the `nginx-module-pagespeed`
package, runs inside your own nginx, and takes the `pagespeed <Directive>`
surface from the [configuration reference](/docs/configuration/)
(`pagespeed FileCachePath`, `pagespeed EnableFilters`, …); it answers with an
`X-Page-Speed` header. The **thin nginx module** ships only inside the
`pagespeed-nginx` and `pagespeed-combined` container images of the
[Docker / nginx reverse proxy](#docker--nginx-reverse-proxy), runs in the nginx
bundled there, and takes the `pagespeed_…` directives from the
[worker and reverse-proxy configuration](/docs/worker-configuration/)
(`pagespeed_cache_path`, …); it answers with `X-PageSpeed: MISS`, then `HIT`.
Apart from `pagespeed on;`, the directives of one are not valid in the other.
:::

The steps below install the module the way the Apache packages install the
Apache module: with the `pagespeed-optimizer` worker beside it. With the worker
paired, the module records each eligible CSS, JavaScript and image response
into the worker's cache, the worker builds the optimized variants off the
request path, and the module serves the variant that fits each client. This is
[in-place optimization](/docs/getting-started/#terms). The
module's own filters also work without the worker: leave out step 2 and the
`DaemonSocketPath` and `DaemonVolumePath` lines in step 4 to run it alone. The
module package only recommends the worker, so also skip the recommended
package: in step 3, add `--no-install-recommends` after `apt-get install`, or
`--setopt=install_weak_deps=False` after `dnf install`.

1. <a id="add-the-repository"></a>**Add the repository.**

   ```bash
   curl -fsSL https://packages.modpagespeed.com/install.sh | sudo sh
   ```

2. **Install the optimizer worker.**

   ```bash
   sudo apt-get install pagespeed-optimizer   # Debian/Ubuntu
   sudo dnf install pagespeed-optimizer       # AlmaLinux/RHEL/Rocky
   ```

   The package creates the `pagespeed` user and group, and enables and starts
   `pagespeed-optimizer.service`. These steps are for a host that runs
   systemd; in a container, use the [Docker images](/docs/installation-docker/).

   The worker package adds the nginx user (`www-data`, `nginx` or `apache`,
   whichever exists) to the `pagespeed` group, so the install order does not
   matter. Restart nginx so the new group membership applies. If nginx runs as
   another user, add that user yourself:
   `sudo usermod -a -G pagespeed <user>`.

3. <a id="which-nginx"></a>**See which nginx you have, then install the module.**
   Your distribution's nginx and nginx.org's nginx take different module
   packages. This command prints one line for each nginx package you have, with
   its version and who packaged it:

   ```bash
   # Debian/Ubuntu
   dpkg-query -W -f '${db:Status-Status}  ${Package}  ${Version}  ${Maintainer}\n' \
     nginx nginx-core nginx-full nginx-light nginx-extras 2>/dev/null | grep '^installed'
   ```

   ```bash
   # AlmaLinux/RHEL/Rocky
   rpm -q --qf '%{VERSION}-%{RELEASE}  %{VENDOR}\n' nginx
   ```

   | The output names | You have |
   | --- | --- |
   | `NGINX Packaging` | nginx.org's nginx |
   | `Debian Nginx Maintainers`, `Ubuntu Developers`, `AlmaLinux`, `Red Hat, Inc.` or `Rocky Enterprise Software Foundation` | the distribution's own nginx |
   | nothing, or `package nginx is not installed` | no nginx package. Run `nginx -v`, `sudo nginx -v` and `pgrep -x nginx`. If either of the first two prints a version or the third prints any number, install neither package: see below the table. Otherwise follow the steps for the distribution's own nginx |

   With any other name, or an nginx from another vendor, install neither
   package: [contact us](/contact/) for a matching build. For an nginx you built yourself,
   [build the module from source](/docs/build-from-source/) or contact us.

   **With the distribution's own nginx**, the package is
   `nginx-module-pagespeed`. On Debian and Ubuntu, if nginx is not installed yet,
   install it first with `sudo apt-get install nginx`. Without nginx in place, the
   installation of the module fails.

   ```bash
   # Debian/Ubuntu
   sudo apt-get install nginx-module-pagespeed
   ```

   ```bash
   # AlmaLinux/RHEL/Rocky
   sudo dnf install nginx-module-pagespeed
   ```

   This package loads the module itself (through `/etc/nginx/modules-enabled/`
   on Debian and Ubuntu, `/usr/share/nginx/modules/` on Enterprise Linux), so
   add no `include` or `load_module` line.

   **With nginx.org's nginx**, the package is `nginx-module-pagespeed-nginxorg`.
   It is built for nginx.org's stable nginx, 1.30.9, on Debian 13, Ubuntu 24.04
   and Enterprise Linux 9, for amd64 (also called x86_64). There is no package
   for another nginx.org version (mainline included), another system or arm64
   (also called aarch64). In those
   cases install neither package:
   [build the module from source](/docs/build-from-source/) or
   [contact us](/contact/).

   ```bash
   # Debian 13, Ubuntu 24.04
   sudo apt-get install nginx-module-pagespeed-nginxorg
   ```

   ```bash
   # AlmaLinux/RHEL/Rocky 9
   sudo dnf install nginx-module-pagespeed-nginxorg
   ```

   nginx.org's `nginx.conf` does not load the module by itself. It needs one
   `include` line at the top of `/etc/nginx/nginx.conf`, once. This command
   prints the line if it is already there:

   ```bash
   # Debian 13, Ubuntu 24.04
   grep -n '^ *include /etc/nginx/modules-enabled/' /etc/nginx/nginx.conf
   ```

   ```bash
   # AlmaLinux/RHEL/Rocky 9
   grep -n '^ *include /usr/share/nginx/modules/' /etc/nginx/nginx.conf
   ```

   If it prints nothing, add the line:

   ```bash
   # Debian 13, Ubuntu 24.04
   sudo sed -i '1i include /etc/nginx/modules-enabled/*.conf;' /etc/nginx/nginx.conf
   ```

   ```bash
   # AlmaLinux/RHEL/Rocky 9
   sudo sed -i '1i include /usr/share/nginx/modules/*.conf;' /etc/nginx/nginx.conf
   ```

   If `apt-get` or `dnf` offers to downgrade or remove nginx, answer no.
   `apt-get` may also stop with a message that the package depends on another
   nginx version. In each of these cases the package does not match your nginx:
   go back to the check at the start of this step.

4. **Turn it on for your site.** The package brings the restriction for the admin
   pages, `/etc/nginx/snippets/pagespeed_admin_localhost.conf` (localhost only; add,
   for example, `allow 10.0.0.0/8;` before `deny all;` for your operations
   network). Your edits survive upgrades. nginx does not read the file by itself:
   each `server` block where the module is on or in standby needs one `include`
   line for it. If the file is not there,
   [create it first](#admin-restriction-file).
   Before you remove or purge the package, take these lines out again: see
   [Uninstall](/docs/uninstall/#nginx-package).

   Then add the `pagespeed` and `include` lines below to each existing
   `server` block that should be optimized (your site's own file or, with the
   distribution's own nginx on Debian and Ubuntu,
   `/etc/nginx/sites-available/default`), and keep
   that block's `root` and `location` lines. Skip the `include` line where a
   block already has it, also under the earlier name `pagespeed_admin_restrict.conf`:
   a block includes one of the two, never both. A `server` block without a `root`
   does not serve your site: the distribution's own nginx answers with its welcome
   page, nginx.org's nginx with a 404:

   ```nginx
   server {
       listen 80;
       server_name <your-domain>;
       # nginx's welcome page; use your site's own root here.
       root /usr/share/nginx/html;

       pagespeed on;
       # The optimizer worker: its notification socket and its cache volume.
       pagespeed DaemonSocketPath /run/pagespeed-optimizer/notify.sock;
       pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache;
       # The admin console restriction.
       include /etc/nginx/snippets/pagespeed_admin_localhost.conf;
   }

   # Another site on the same host, not optimized.
   server {
       listen 80;
       server_name <your-other-domain>;

       include /etc/nginx/snippets/pagespeed_admin_localhost.conf;
   }
   ```

   Every `server` block where the module is on or in standby includes the
   restriction file; a block with `pagespeed off;` needs none.

   This applies to the stock default server too. With the distribution's own
   nginx: on Debian and Ubuntu, add
   `include /etc/nginx/snippets/pagespeed_admin_localhost.conf;` inside the
   `server { }` block of `/etc/nginx/sites-available/default`; on Enterprise
   Linux, create
   `/etc/nginx/default.d/pagespeed.conf` containing that one line. With
   nginx.org's nginx, on any distribution: add the line inside the
   `server { }` block of `/etc/nginx/conf.d/default.conf`. Skip this for a
   stock server that already has the line, under either name.

   Stylesheets, scripts and SVG images are compressed without further
   settings, unless your configuration has its own `gzip_types` or a similar
   directive: see [Compression](#nginx-compression).

   With the distribution's own nginx on Enterprise Linux, the stock server in
   `/etc/nginx/nginx.conf` includes `/etc/nginx/default.d/*.conf`; to turn the module on there, put
   `pagespeed on;`, the `DaemonSocketPath` and `DaemonVolumePath` lines and the
   `include` line in `/etc/nginx/default.d/pagespeed.conf`. That stock server has no
   `default_server`, and `conf.d/*.conf` is included before it, so a server
   you add in `conf.d` that listens on the same port becomes the default
   server.

   Do not restart nginx until step 6: the configuration is not complete yet.
   Until you have done step 5, `nginx -t` reports that `FileCachePath` must be
   set.

5. **Set the shared settings.** Create `/etc/nginx/conf.d/pagespeed.conf`;
   the stock `nginx.conf` of every supported distribution includes
   `conf.d/*.conf` inside its `http` block:

   ```nginx
   # Off in every server block that does not turn it on.
   pagespeed standby;
   pagespeed FileCachePath /var/cache/ngx_pagespeed;
   # The admin console; step 4 restricts it.
   pagespeed GlobalAdminPath /pagespeed_global_admin;
   ```

   `GlobalAdminPath` can only be set in the `http` block, and a
   `FileCachePath` there covers every server block. Leave out
   `pagespeed standby;` and the module is on in every server block, including
   the default server.

6. **Restart nginx.**

   ```bash
   sudo nginx -t && sudo systemctl enable nginx && sudo systemctl restart nginx
   ```

   `enable` matters on Enterprise Linux, where the nginx that `dnf` pulled in
   does not start at boot otherwise. Restarting also applies the nginx user's
   new `pagespeed` group membership.

7. **Check it.**

   ```bash
   curl -s -o /dev/null -D - --resolve <your-domain>:80:127.0.0.1 http://<your-domain>/ | grep -iE '^(HTTP|x-page-speed)'
   curl -s -o /dev/null -w '%{http_code}\n' --resolve <your-domain>:80:127.0.0.1 http://<your-domain>/pagespeed_global_admin/
   ```

   Run them on the server; they also work before DNS points at it. If they
   print `301`, your site redirects to HTTPS: write `443` for `80` and
   `https://` for `http://` in both.

   The first prints `X-Page-Speed: on` (the generic
   default; the version appears only with the server-wide
   [`ExposeVersionInHeaders`](/docs/configuration/#expose-version-in-headers)
   option), the second `200`. The same admin URL requested from another machine answers
   `403`. To open the console from your workstation, tunnel to the server
   (`ssh -L 8080:127.0.0.1:80 <you>@<server>`), point `<your-domain>` at
   `127.0.0.1` in the workstation's hosts file for the session, and browse to
   `http://<your-domain>:8080/pagespeed_global_admin/`: the request reaches
   nginx from `127.0.0.1` and selects your server block by its name. For a site
   that redirects port 80 to HTTPS, tunnel port 443 instead
   (`ssh -L 8443:127.0.0.1:443 <you>@<server>`) and browse to
   `https://<your-domain>:8443/pagespeed_global_admin/`. Its
   Statistics page shows whether the worker is in use: see
   [Check that it works](#check-that-it-works). When your page itself changes is
   under [See it in your page](/docs/is-it-working/#first-effect).

<a id="admin-restriction-file"></a>

:::note[If the restriction file is not there]
Packages before 2.5.2 and a module you built
yourself do not bring the file of step 4. Create it under the name below, and use
that name in every `include` line of step 4:

```bash
sudo mkdir -p /etc/nginx/snippets
sudo tee /etc/nginx/snippets/pagespeed_admin_restrict.conf >/dev/null <<'EOF'
# PageSpeed admin pages, localhost only.
location =  /pagespeed_admin         { allow 127.0.0.1; allow ::1; deny all; }
location ^~ /pagespeed_admin/        { allow 127.0.0.1; allow ::1; deny all; }
location =  /pagespeed_global_admin  { allow 127.0.0.1; allow ::1; deny all; }
location ^~ /pagespeed_global_admin/ { allow 127.0.0.1; allow ::1; deny all; }
EOF
```

If you have both files, include one of the two in a block, never both: nginx rejects
the duplicate `location` blocks.
:::

The [admin console guide](/docs/admin-console/#setup) covers the other handler
paths (`AdminPath`, `StatisticsPath`, …) and their restrictions, and
[Using the optimizer worker with nginx](#using-the-optimizer-daemon-with-nginx)
the details of the pairing: other paths, start order, upgrades, and what happens
when the worker is not available.

See [Install from packages.modpagespeed.com](/download/apt-yum/) for the full
distribution matrix (including the yum packages) and the Apache module. The
signed packages also sidestep the
[ngx_pagespeed build failures on modern nginx](/blog/ngx-pagespeed-wont-build-modern-nginx/)
that come from compiling the old module from source.

### nginx.org's nginx and the nginx Docker image

On a Debian, Ubuntu or Enterprise Linux host, first
[add the package repository](#add-the-repository) (step 1 above) and
[see which nginx you have](#which-nginx) (step 3 above).

The `nginx-module-pagespeed-nginxorg` package is the same native module, built
for nginx.org's stable nginx on Debian 13 and Ubuntu 24.04 and on Enterprise
Linux 9, amd64 (x86_64) only. Each build is pinned to one nginx version, which
the package version names (`<version>+ngx1.30.9~trixie`; on Enterprise Linux
the package requires `nginx = 2:1.30.9`), so it must match the nginx you run,
and it cannot be installed alongside `nginx-module-pagespeed`. There is no
build for nginx.org's mainline, and none for Enterprise Linux 10.

nginx.org's `nginx.conf` does not read the module directory, so its include
must be at the top of `/etc/nginx/nginx.conf`, once:
`include /etc/nginx/modules-enabled/*.conf;` on Debian and Ubuntu (Enterprise
Linux below). [Step 3 above](#which-nginx) has the commands: one shows whether
the line is already there, the other adds it.
The package ships its `load_module` line in that directory and takes it away when removed,
so removing the package leaves nginx able to start once the `pagespeed` lines
are gone from your configuration too (otherwise nginx stops with
[unknown directive "pagespeed"](/docs/nginx-unknown-directive-pagespeed/)).

**On a Debian or Ubuntu host** that runs nginx.org's repository, install the
package as in [step 3 above](#which-nginx):
`sudo apt-get install nginx-module-pagespeed-nginxorg`. It takes the newest
build and, when nginx.org carries it, the nginx that build is for.

**On AlmaLinux, Rocky Linux or RHEL 9** with nginx.org's repository, install
the package with dnf:
`sudo dnf install nginx-module-pagespeed-nginxorg`. The line
`include /usr/share/nginx/modules/*.conf;` must be at the top of
`/etc/nginx/nginx.conf`, once: step 3 above has the commands. The package installs a dnf plugin that keeps a plain
`dnf update` working while nginx.org is ahead of the matching build: it holds
nginx back until that build is available, and `dnf check-update` still lists
the pending nginx. To take an nginx security fix first, run
`sudo dnf upgrade nginx --allowerasing`; that removes the module package, so
reinstall it when its build is available.

Not yet tested on Enterprise Linux:

- PackageKit and Cockpit updates likely bypass dnf plugins, so a plain update
  through them may still fail while nginx.org is ahead of the matching build.
  Use `dnf update` on the command line.
- dnf5 (Enterprise Linux 10) is untested; the package is for Enterprise
  Linux 9.
- Only AlmaLinux 9 has been exercised. Rocky Linux 9 and RHEL 9 are expected to
  behave the same but are untested.

**In the nginx Docker image**, install the build for the image's nginx by its
version: `apt-cache madison` lists the builds, the one whose version carries
`+ngx<nginx version>~` is the match, and the image build fails at `test -n`
rather than moving nginx when no package exists for that version yet.
`NGINX_VERSION` is set by the image. Pin the tag to the exact stable version:
`nginx:latest` follows mainline and the `alpine` variants use another package
format, so neither works with this package.

```dockerfile
FROM nginx:1.30.9
RUN apt-get update && apt-get install -y curl ca-certificates gnupg \
 && curl -fsSL https://packages.modpagespeed.com/install.sh | sh \
 && apt-get update \
 && v="$(apt-cache madison nginx-module-pagespeed-nginxorg \
        | awk -v n="+ngx${NGINX_VERSION}~" 'index($3, n) { print $3; exit }')" \
 && test -n "$v" \
 && apt-get install -y "nginx-module-pagespeed-nginxorg=$v" \
 && sed -i '1i include /etc/nginx/modules-enabled/*.conf;' /etc/nginx/nginx.conf \
 && mkdir -p /var/cache/ngx_pagespeed && chown nginx /var/cache/ngx_pagespeed
```

Then follow steps 4 and 5 above: turn the module on for your site with the
restriction file, and set the shared settings. Without the optimizer worker
running in the container, leave out the `DaemonSocketPath` and
`DaemonVolumePath` lines.

**When nginx moves.** A new nginx version needs a matching module package,
which follows nginx.org's stable releases. Until it is available, `apt upgrade`
holds nginx back, and `apt full-upgrade` removes the module. If nginx ships a
security fix first, take the fix: remove the module, upgrade nginx, and
reinstall the module when its package is available. On Enterprise Linux the
dnf plugin holds nginx back the same way (see above). In Docker, move the image
tag only once the package for that version exists.

### Compression {#nginx-compression}

nginx compresses only HTML unless `gzip_types` names more types. In blocks with
`pagespeed on;` the module adds more, with or without the optimizer worker. How
much it sets up depends on the `gzip` directives in the whole nginx
configuration. Since 2.14.0:

| Your configuration has | Blocks with `pagespeed on;` |
| --- | --- |
| no `gzip` directive (the stock `nginx.conf` of nginx.org and Enterprise Linux) | The module turns gzip on, for HTML, stylesheets, scripts, SVG images, JSON, XML, plain text, CSV and PDF, with `Vary: Accept-Encoding`. |
| `gzip on;` or `gzip off;` and none of the directives in the next row (the stock `nginx.conf` on Debian and Ubuntu) | Where gzip is on, stylesheets, scripts and SVG images are compressed too, with `Vary: Accept-Encoding`. HTML follows nginx's defaults. Where it is off, nothing is compressed. |
| `gzip_types`, `gzip_proxied`, `gzip_vary` or `gzip_http_version` in any block | The module sets up nothing. Your directives and nginx's defaults decide. |

So a stock configuration needs no `gzip` lines. In the last case, put these four
lines in each `server` block with `pagespeed on;`. In 2.14.0 they can go above or
below that line; in 2.13.0 and earlier, put them above it:

```nginx
gzip on;
gzip_types text/css application/javascript text/javascript image/svg+xml;
gzip_proxied any;
gzip_vary on;
```

- **Keep all four lines, `gzip on;` included.** Where nothing else turns gzip
  on, `gzip_types` alone turns the module's own setup off and nothing on: even
  HTML is then sent uncompressed.
- **You already have `gzip_types`.** A list in a `server` block replaces the one
  from the `http` block; the two are not added together. Add the missing types
  to your own list instead of adding a second one.
- **"directive is duplicate".** nginx refuses a second `gzip` or `gzip_vary` in
  the same block. Put the lines in the `server` block, not in
  `conf.d`, where they would meet the `gzip on;` of `nginx.conf`, and remove the
  ones the block already has.
- **To compress HTML only**, add `pagespeed gzip off;` to the block, next to your
  own `gzip on;`. Without a `gzip` directive in the configuration, put it below
  `pagespeed on;`; nothing is then compressed in that block.
- **Nothing is compressed twice.** nginx skips a response that already has a
  `Content-Encoding`: optimized files the module keeps compressed, the
  optimizer's stored copies (`DaemonServeStoredEncodings on`), and files your
  application compressed itself.
- **`ETag` and `Vary`.** nginx marks the `ETag` of a response it compresses as
  weak (`W/"..."`); browsers still get a `304` for an unchanged file. A cache or
  CDN in front needs `Vary: Accept-Encoding`. If you set `gzip_vary on` yourself
  and your application sends that header too, it can appear twice, which is
  harmless.

**2.13.0 and earlier: a stock Debian or Ubuntu configuration needs the four
lines, with or without the optimizer worker.** There, any `gzip` directive, also
a `gzip on;` alone, turned the module's setup off. Files the module only renames
(`.pagespeed.ce.`) were then sent uncompressed, and with the worker also the
files it optimized and files with a query, such as `style.css?ver=6.4`. If you
added the lines for that reason, they keep working after the upgrade and can
stay.

To check, ask for a stylesheet of your site; the answer must contain
`Content-Encoding: gzip`:

```bash
curl -s -o /dev/null -D - -H 'Accept-Encoding: gzip' 'http://<your-domain>/style.css?ver=1' | grep -i '^content-encoding'
```

#### The optimizer's stored copies {#nginx-stored-encodings}

The optimizer worker keeps a gzip and a brotli copy of each stylesheet, script
and SVG image it optimized. To send those instead of letting nginx compress each
response, add this to a `server` block that uses the worker:

```nginx
pagespeed DaemonServeStoredEncodings on;
```

A browser that lists `gzip` or `br` in `Accept-Encoding` then gets the stored
copy. Some of your nginx settings work differently on these responses:

- **Compression exclusions do not apply.** `gzip_disable` and `gzip_proxied` do
  not stop a stored copy from being sent.
- **Body filters do not see text.** `sub_filter` finds nothing to replace in a
  compressed copy, while a browser that accepts no compression does get the
  replaced text. Leave the directive off where you change stylesheets or scripts
  with `sub_filter`.
- **`gunzip on`** unpacks a stored gzip copy for a client that nginx's own gzip
  rules exclude. The content is correct; the `ETag` stays that of the gzip copy.

### Headers from `add_header` {#nginx-add-header}

What happens to a header that you add with `add_header` to stylesheets, scripts
and images depends on the optimizer worker.

**Without the worker**, the module stores a file it optimizes in place together
with its response headers, yours included. Later visitors get the stored values:

- Do not add a value that belongs to one visitor or one request to these files,
  such as `$remote_addr`, `$request_id`, `$cookie_...` or `$http_...`. Keep such
  an `add_header` in a `location` that serves only pages.
- After you change an `add_header` value,
  [flush the cache](/docs/cache-configuration/#flush-and-purge). Until then
  visitors can get the old value.

**With the worker**, from 2.14.0, nginx adds the headers again to every answer
from the cache, with the values of that request. Such an answer does not come
from your upstream, so a header made from an upstream variable, such as
`add_header X-Cache $upstream_cache_status;`, is missing on it. Which headers
keep a file from being optimized in place is under [Limits](#limits).

### Module URLs, internal redirects and off {#nginx-internal-redirects}

The module answers its own URLs (optimized resources with `.pagespeed.` in the
name, `MapProxyDomain` paths and cache purge requests) only for the request as
the client sent it. After nginx sends a request elsewhere with an internal
redirect (`error_page`, `try_files`, `index` or a named location), those URLs
get the response of the location nginx sent them to. Pages reached that way
are still optimized. Two configurations need care:

- **A rule that answers first.** If a `return` applies to URLs of optimized
  resources and an `error_page ... = @name` passes them on, they get the
  server's own response instead of the optimized resource. Exempt them from
  the rule, for example with a `location ~ "\.pagespeed\."` that does not
  return. Access rules on other locations then need
  [the same care](/docs/troubleshooting/#pagespeed-location-access).
- **An off location that falls back to the module.** If the location that
  URLs of optimized resources fall under has `pagespeed off;` and passes
  requests on (with `try_files`, or with `error_page` and a bare `=`) to a
  location where the module is on, pages lose their optimized stylesheets,
  scripts and images. Use `pagespeed standby;` in the first location instead:
  it serves optimized resources and rewrites nothing.

In a location with `pagespeed off;` or `pagespeed EnableRewriting off;`, a
request's `PageSpeed=on` (query parameter, header or cookie) does not turn the
module on, and a request's `PageSpeed=unplugged` acts as `off`. See
[Off and the request's PageSpeed=on](/docs/configuration/#off-and-request-on).

**realip.** With nginx's realip module, set `set_real_ip_from` and
`real_ip_header` at `http` or `server` level: the module takes the client
address from the server-level realip configuration.

### Rights of the cache and log folders {#nginx-folder-rights}

The module makes its files and folders writable for the server's own user only. A
cache or log folder that every account can write to is closed at a start or
reload, and the cache starts empty. To give another account access, use the
group: `chgrp` and `chmod 0775`.

**If you stay on 2.13.0 or earlier,** and people or programs have an account of
their own on the server, close and clean the folders once, as root. nginx in the
foreground, as is usual in containers, with the usual umask of 022 does not need
this.

The paths below are examples: use your own `FileCachePath` and `LogDir`. Check
them first, because step 2 deletes everything in the cache folder. Do not skip
that step, also not when you update later: a file that another account left there
would stay in use.

1. Stop nginx, and wait until `pgrep -x nginx` prints nothing:

   ```bash
   systemctl stop nginx
   ```

2. Empty the cache folder and delete the statistics logs:

   ```bash
   find /var/cache/ngx_pagespeed -mindepth 1 -delete
   rm -f /var/log/pagespeed/stats_log_*
   ```

3. Close the folders. If nginx also made the folder above one of them, use
   `chmod o-w` on that one too.

   ```bash
   chmod o-rwx /var/cache/ngx_pagespeed /var/log/pagespeed
   ```

4. Start nginx:

   ```bash
   systemctl start nginx
   ```

Then check with `ls -ld /var/cache/ngx_pagespeed /var/log/pagespeed` that both
folders belong to the user that nginx's workers run as, or to its group. That is
`www-data` on Debian and Ubuntu, `nginx` on most other systems. An nginx that
starts as root sees to this itself. If they do not, nginx cannot use them: give
them to that user with `chown`, and restart nginx.

Other files in the log folder stay, but other accounts can no longer reach them.
This includes a log collector that is not in the folder's group.

## nginx compatibility

Two shapes, two nginx stories. The native module runs inside the nginx your
distribution ships and is built for exactly that version; the Docker reverse
proxy brings its own nginx inside the image.

| Shape                                                                          | nginx version                   | Where it comes from                                |
| ------------------------------------------------------------------------------ | ------------------------------- | -------------------------------------------------- |
| Native module (`nginx-module-pagespeed`) on Debian 12 bookworm                 | 1.22.1                          | the distribution's stock nginx (amd64 + arm64)     |
| Native module on Debian 13 trixie                                              | 1.26.3                          | the distribution's stock nginx (amd64 + arm64)     |
| Native module on Ubuntu 22.04 jammy                                            | 1.18.0                          | the distribution's stock nginx (amd64 + arm64)     |
| Native module on Ubuntu 24.04 noble                                            | 1.24.0                          | the distribution's stock nginx (amd64 + arm64)     |
| Native module on Ubuntu 26.04 resolute                                         | 1.28.3                          | the distribution's stock nginx (amd64 + arm64)     |
| Native module on AlmaLinux / RHEL / Rocky 9                                    | 1.20.1                          | the distribution's stock nginx (x86_64 + aarch64)  |
| Native module on AlmaLinux / RHEL / Rocky 10                                   | the distribution's stock nginx  | the distribution's stock nginx (x86_64)            |
| Native module for nginx.org's stable nginx (`nginx-module-pagespeed-nginxorg`) on Debian 13, Ubuntu 24.04 and AlmaLinux / RHEL / Rocky 9 | 1.30.9 (nginx.org's stable; one nginx version per build) | nginx.org's repository (amd64 / x86_64) or the nginx Docker image (amd64) |
| Docker / nginx reverse proxy (`pagespeed-nginx` and `pagespeed-combined` images) | 1.30.9                        | bundled in the image                               |

nginx refuses to load a module built for a different version, and
`--with-compat` does not relax that check, so the native module follows your
distribution's nginx package, or nginx.org's stable with the
[separate package](#nginxorgs-nginx-and-the-nginx-docker-image). Running an
nginx we do not package? [Build the module from source](/docs/build-from-source/)
for your version, or [contact us](/contact/) for a matching pinned build. Debian 11
(bullseye) is end of life and no longer supported: upgrade to Debian 12 or later.

## Using the optimizer worker with nginx {#using-the-optimizer-daemon-with-nginx}

The native nginx module can hand in-place optimization to the optimizer
worker (the `pagespeed-optimizer` package), as the Apache module does. With two directives set in a `server` block, the
module records each eligible resource into the optimizer's cache, the
optimizer builds optimized variants of it, and the module serves the variant
that fits each client from that cache. With both directives unset, in-place
optimization works exactly as before.

### Before you start

- **Install the optimizer.** Install the `pagespeed-optimizer` package from
  the same repository (`sudo apt-get install pagespeed-optimizer` or
  `sudo dnf install pagespeed-optimizer`) and start it. The module and the
  optimizer are versioned separately, so their version numbers can differ:
  install the optimizer the repository currently offers, and upgrade or roll
  back the two together.
- **Let nginx reach the optimizer's files.** The optimizer runs as the
  unprivileged `pagespeed` user. Its cache directory, notification socket and
  shared configuration are open to members of the `pagespeed` group only. When
  `nginx-module-pagespeed` is installed or upgraded and that group exists, the
  package adds the nginx user to it (`www-data` on Debian and Ubuntu, `nginx`
  on the RHEL family), and the optimizer package does the same when it is
  installed. If nginx runs as another user, add that user yourself, for
  example `sudo usermod -a -G pagespeed www-data`, then restart nginx; the
  restart also applies the new group membership.
- **Find the two paths.** The packaged optimizer's defaults are
  `/run/pagespeed-optimizer/notify.sock` for the notification socket and
  `/var/cache/pagespeed-optimizer/v4/cache` for the cache volume. If you
  changed `SOCKET_PATH` or `CACHE_DIR` in `/etc/default/pagespeed-optimizer`,
  use those values instead: the volume path is the cache directory followed by
  `/cache`.

### Configuration

Add the `pagespeed` lines below to each existing `server` block that should
use the optimizer (on Debian and Ubuntu, `/etc/nginx/sites-available/default`
or your site's own file), and keep that block's `root` and `location` lines.
A `server` block without a `root` does not serve your site: the distribution's
own nginx answers with its welcome page, nginx.org's nginx with a 404:

```nginx
server {
    listen 80;
    server_name <your-domain>;

    pagespeed on;
    pagespeed FileCachePath /var/cache/ngx_pagespeed;

    # The optimizer worker: its notification socket and its cache volume.
    pagespeed DaemonSocketPath /run/pagespeed-optimizer/notify.sock;
    pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache;
}
```

- nginx compresses the worker's optimized files. If your configuration has its
  own `gzip_types`, it must name stylesheets, scripts and SVG images; see
  [Compression](#nginx-compression).
- `FileCachePath` works in either place: in the `server` block as above, or
  once in the `http` block as in [step 5](#native-nginx-module), which then
  covers every server block.
- Set the two together. With only one of them set, in-place optimization is
  off and the error log says that both are needed.
- Keep `DaemonVolumePath` on a different path from `FileCachePath`. The
  module's own cache and the optimizer's cache are separate.
- nginx connects to the optimizer when it starts. After you change either
  directive, restart nginx.

### Start order and upgrades

The packaged optimizer service is ordered ahead of `nginx.service` and waits
up to 30 seconds for its notification socket before it counts as started, so
at boot nginx starts after the optimizer. The ordering does not make nginx depend on the
optimizer: nginx still starts when the optimizer is absent. An nginx that
runs under another unit name is not ordered against the optimizer; give it an
ordering drop-in (`After=pagespeed-optimizer.service`).

When you upgrade, upgrade and start the optimizer first, let it create its
cache volume, then restart nginx. If nginx starts in between, in-place
optimization stays off, and nginx reports the reason when it starts: in the
error log, or in the journal (`sudo journalctl -u nginx`) with the nginx of
Debian and Ubuntu. From 2.14.0 in-place optimization turns on by itself once the
upgraded optimizer runs. In 2.13.0 and earlier it can stay
off until you restart nginx, and after an update that changes the cache format a
fresh start of nginx in that window can fail; starting the optimizer and then
restarting nginx clears both. When you upgrade from 2.13.0 or earlier, also
change `DaemonVolumePath` to `/var/cache/pagespeed-optimizer/v4/cache` and
restart nginx, and after that the optimizer: see [Upgrade](/docs/upgrade/).

### When the optimizer is not available

If the directives are set but the optimizer cannot be used — it is not
running, it is a release this module cannot work with, or nginx is not allowed
to reach its files — then for that server:

- in-place optimization is off, and nginx serves every request normally;
- nginx logs the reason. When nginx is not allowed to reach the optimizer's
  files, the log says "permission denied" and names the `pagespeed` group. Each
  attempt logs a warning, which nginx shows only with `error_log ... warn;`.
  After about six minutes of requests it stops retrying and logs an error,
  which the default log level does show. Releases up to 2.13.0 do not name the
  group: they say that the worker "does not publish the size of its cache
  volume". If the optimizer is running, add the nginx user to the `pagespeed`
  group (for example `sudo usermod -a -G pagespeed www-data`) and restart
  nginx;
- when nginx refuses the optimizer at startup, the same reason appears once in
  the admin console's [message history](/docs/admin-console/#message-history).

The module's own in-place path does not take over in that case. If the optimizer
was only not running, start it: while requests come in, each nginx worker process
looks for it again about every 30 seconds and turns in-place optimization back
on. For any other cause, fix it and restart nginx.

### Check that it works

1. Run `sudo nginx -t`, restart nginx, and read the nginx error log. A working
   pair logs no repeated warning about the optimizer; the one error line you
   may see is a note about left-over cache volume files after you change the
   optimizer's cache size.
2. Request a stylesheet or script of your site a few times.
3. Open the module's statistics (the admin console's Statistics page, or your
   `StatisticsPath`). `ipro_daemon_served` counts in-place requests answered
   with an optimized copy from the optimizer's cache, and `ipro_daemon_fallthrough` counts the ones
   passed to the ordinary path. Once the optimizer has built a variant,
   `ipro_daemon_served` rises. If only `ipro_daemon_fallthrough` rises, see
   [Limits](#limits). `ipro_daemon_served_original` counts requests answered
   with the stored original, because there is no optimized copy: not yet,
   or because the file could not be made smaller. If it rises while
   `ipro_daemon_served` stays the same, check that the optimizer is running:
   `systemctl status pagespeed-optimizer`.
4. If a response header keeps files from being optimized in place, the module
   logs a warning from 2.14.0 that names the header and a URL: "is not optimized
   in place: an answer from the cache cannot reproduce its response header". It
   does so once per header name, for at most eight names per nginx worker
   process. nginx shows warnings only with `error_log ... warn;`.

The admin console's [optimizer worker panels](/docs/admin-console/#optimizer-daemon-panels)
read the optimizer's management API through the separate
`DaemonApiSocketPath` directive.

### Limits

- A response with a header that the origin sent and that the module cannot repeat
  from the cache, such as a CORS header, a security header or a custom header, is
  served by the ordinary path: complete, but not optimized in place. The same
  goes for a `Set-Cookie`, and for a `Vary` on anything other than
  `Accept-Encoding`, also when your nginx configuration adds them.
- Other headers that your nginx configuration adds, for example an HSTS header
  with `add_header`, do not have this effect from 2.14.0. nginx adds them again
  to every answer from the cache. Do not give them the name of a header that the
  origin already sends, even if you hide that one with `proxy_hide_header`: the
  file then stays on the ordinary path.
- Module scripts, web fonts and files with a `crossorigin` attribute, which
  browsers can request with an `Origin` header, are optimized in place from
  2.14.0 when the page and the file have the same scheme, host and port, and the
  site uses HTTPS. Behind a proxy that ends TLS, turn on
  [`RespectXForwardedProto`](/docs/cdn-integration/#behind-a-tls-terminator-load-balancer-or-cdn).
  Requests from other origins are served by the ordinary path, and so were all
  requests with an `Origin` header in 2.10.0 through 2.13.0.
- A request that nginx redirects internally (`rewrite`, a `try_files`
  fallback, `index`, `error_page`) is not optimized in place.
- By default the module serves the uncompressed optimized copy and nginx
  compresses it as configured. `pagespeed DaemonServeStoredEncodings on;`
  sends the optimizer's stored gzip and brotli copies instead; it is off by
  default.

## Docker / nginx reverse proxy

The [Docker / nginx reverse proxy](/docs/installation-docker/) runs the same
optimization core in front of any HTTP origin. It uses the thin nginx module,
bundled in its own nginx inside the `pagespeed-nginx` and `pagespeed-combined`
images and paired with the optimizer worker. The thin module's file is also
named `ngx_pagespeed_module.so`, but it is a different module from the native
one above (see [Two nginx modules, one file name](#native-nginx-module)). The
pair provides
[image transcoding](/blog/viewport-aware-image-optimization/),
CSS/JS minification, critical CSS, and serving from the memory-mapped Cyclone
Cache.

Run your site through a [PageSpeed Insights test](/analyze/) to see which
failing audits mod_pagespeed will fix, and read the
[Core Web Vitals](/core-web-vitals/) guide for the LCP, CLS, and INP plan.
