---
title: 'Install on IIS'
description: 'Install the mod_pagespeed IIS module on Windows Server: requirements, the signed MSI, IIS Express, the optional optimizer service and the first check.'
order: 7
group: 'Install'
menu: true
lastUpdated: 2026-12-27
datePublished: 2026-10-08
faq:
  - q: 'Can the IIS module and IISpeed run on the same host?'
    a: 'Do not run them together: that is not supported. Save your IISpeed configuration files first: uninstalling IISpeed deletes the server-level one. Then uninstall it, follow the steps in [Migrate from IISpeed](/docs/migrate-from-iispeed/), and test the module in an acceptance (staging) environment before production.'
  - q: 'Does the IIS installer include the optimizer worker?'
    a: 'Yes, from the 2.5.0 installer on, as the Windows service `WeAmpPageSpeedOptimizer`, installed disabled. Until you turn it on and point the module at it with `DaemonSocketPath` and `DaemonVolumePath`, the module optimizes on its own exactly as before.'
---

mod_pagespeed runs on IIS as a native, in-process module: the successor to
IISpeed. Download the signed MSI, run it, `iisreset`, and the module optimizes
every site that has a `pagespeed.config`. The IIS package ships as a signed
installer on the mod_pagespeed GitHub release. For the summary, with the
IISpeed move and the optimizer service, see [PageSpeed for IIS](/iis/).

Machine-readable recipe for coding agents: [modpagespeed.com/recipes/iis.md](https://modpagespeed.com/recipes/iis.md) (see [Install with a coding agent](/docs/agent-install/)).

## Requirements

- Windows Server 2016 or later, with IIS 10 (the release is tested on Windows Server 2016)
- 64-bit only (the Visual C++ runtime is built in; no redistributable is needed)
- The IIS worker process identity needs write access to the cache directory;
  the installer grants it for the default directory
- 1 GiB of disk space per site for its cache, taken in full at the first visit,
  plus the optimizer's cache if you turn that service on. On a server with many
  sites, check that there is enough room before you install or upgrade. If the
  disk is full, a site whose application pool still has to start can answer with
  503. [`FileCacheSizeKb`](/docs/configuration/#filecachesizekb) in the
  server-level `pagespeed.config` sets another size, for example
  `pagespeed FileCacheSizeKb 524288` for 512 MiB

## Install the module {#install-the-module}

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

1. Download the [IIS MSI installer](/download/#direct-downloads) from the Download
   page's Windows installer link.
2. Check it. On Windows, the MSI's Authenticode signature is the check for
   the installer itself: its publisher must be "We-Amp B.V."
   (`Get-AuthenticodeSignature .\pagespeed-iis-<version>-win-x64.msi` reports
   `Valid`, with a signer certificate subject starting `CN=We-Amp B.V.`). The release also carries `SHA256SUMS` and
   `SHA256SUMS.asc`, a GPG signature of the checksum file made with the
   [release signing key](https://github.com/We-Amp/mod_pagespeed/blob/master/RELEASE-SIGNING-KEY.asc),
   fingerprint `411D EFDB 5713 51D2 B25A  EFCC 9C02 B5BD CCE7 5313`: the
   signature verifies `SHA256SUMS`, and `SHA256SUMS` then verifies the MSI.
   The steps are in
   [Verify a download](/docs/security/#verify-a-download).
   This key is not the one that signs the apt and dnf repositories.
3. Run it on the Windows Server host. The installer registers the module in
   IIS as a native HTTP module and creates the default cache directory at
   `%ProgramData%\We-Amp\PageSpeed\Cache`. If Windows asks to close the IIS
   Worker Process, choose Ignore or OK: the installer itself stops IIS and starts
   it again.
4. Run `iisreset`.

The module reads `pagespeed.config`. A site is optimized only when its own
physical root holds one; the server-level file at
`%ProgramData%\We-Amp\PageSpeed\pagespeed.config` supplies the defaults for
those sites and turns no site on by itself. The installer seeds a per-site copy
in the Default Web Site root. The minimal file is two lines:

```text
pagespeed on
pagespeed FileCachePath %ProgramData%\We-Amp\PageSpeed\Cache
```

[IIS configuration](/docs/iis-configuration/) documents the file format, the
lookup order and path matching.

The installer registers the module for the whole server. Do not add it again in
a site's `web.config`: IIS then answers with error 500.19.

### Coming from IISpeed {#migrating-from-iispeed}

If IISpeed is installed on this host, **uninstall it before running the MSI**.
Don't run the two modules on one server: that is not supported.

**Save your IISpeed configuration files before you uninstall it.** The uninstall
deletes the server-level file; the files in the sites' own folders stay. The
module has diverged a lot from IISpeed, so test it in an acceptance (staging)
environment before production. [Migrate from IISpeed](/docs/migrate-from-iispeed/)
has the steps in order, rollback included.

### The optimizer service {#the-optimizer-service}

From 2.5.0 on, the installer also installs the optimizer worker, as the Windows
service `WeAmpPageSpeedOptimizer` under its own virtual account, and leaves it
**disabled**: until you turn it on, the module behaves exactly as it does
without it. Turned on and pointed at with the `DaemonSocketPath` and
`DaemonVolumePath` directives, it takes over in-place optimization: the module
records each eligible resource, the optimizer builds optimized variants, and
the module serves the variant that fits each client. An upgrade or repair that
completes keeps a service you turned on running and keeps the cache size
you chose (`OPTIMIZERCACHESIZE`, 1 GiB by default).

To turn it on:

1. Set the service to start, and start it, from an elevated prompt:

   ```powershell
   sc.exe config WeAmpPageSpeedOptimizer start= auto
   sc.exe start WeAmpPageSpeedOptimizer
   ```

   Use `start= demand` instead of `start= auto` to start it only by hand. The
   service logs to `C:\ProgramData\We-Amp\PageSpeed\logs\optimizer.log`; once
   it is up, the log says it is listening on `\\.\pipe\pagespeed-optimizer`.

2. Point the module at it. Add these two lines to the server-level
   `C:\ProgramData\We-Amp\PageSpeed\pagespeed.config`:

   ```
   pagespeed DaemonSocketPath pagespeed-optimizer
   pagespeed DaemonVolumePath "C:\ProgramData\We-Amp\PageSpeed\optimizer\cache"
   ```

   `DaemonSocketPath` is the pipe name the service listens on, without the
   `\\.\pipe\` prefix; the module adds it. `DaemonVolumePath` is the cache
   volume's path stem, `…\optimizer\cache`: not the `optimizer` directory the
   service is given as its cache directory, and not the `cache-…` file the
   service creates there.

3. Run `iisreset`.

The application pools reach the pipe and the cache with the permissions the
installer sets; no extra access rules are needed. Start the service before the
application pools: the module attaches to the optimizer when a pool starts, so
if the service was stopped then, the module checks again every 30 seconds and
attaches once the service answers, so no `iisreset` is needed.

Set both directives or neither. With only one of them, or with an optimizer the
module cannot use, in-place optimization is off for the site: the module does
not go back to doing it on its own.

#### Check that it works {#optimizer-check}

Request a stylesheet, script or image of your site, wait a few seconds, and
request it again:

```powershell
(Invoke-WebRequest http://www.example.com/css/site.css -UseBasicParsing).Headers
```

An answer with optimized content from the optimizer's cache has an `ETag` that
starts with `W/"ps-`, and an `Age` header. On the Statistics page
(`/pagespeed_admin/#/statistics`, opened on the server itself),
`ipro_daemon_served` counts these answers. `ipro_daemon_served_original` counts
answers with the stored original, for example because there is no optimized copy, and
`ipro_daemon_fallthrough` counts requests that the optimizer's cache could not
answer.

If the module cannot use the optimizer, the site keeps working (for one exception
in 2.13.0, see [`daemon-volume-split`](/docs/iis-configuration/#init-status)), and
answers to requests from the server itself carry a header that says so:

| `X-Pagespeed-Init-Status`   | Meaning                                                                                                                                  |
| --------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------- |
| `daemon-unavailable`        | The service does not answer, only one of the two directives is set, or the module cannot use the service or its cache                    |
| `daemon-volume-unavailable` | From 2.14.0: the service answers, but this worker process has not been able to use its cache for two minutes. The admin console's Overview page gives the reason |

For `daemon-unavailable`, look in Event Viewer under **Windows Logs >
Application** for a warning from the source **PageSpeed**. It is written
whatever `UseEventLog` says, names the cause, and says whether the module checks
again by itself. If it does not, correct the cause and recycle the application
pool. Windows can put "The description for Event ID … cannot be found" above the
text. That is not a fault: read the text below it.

#### Files and folders {#optimizer-files}

| What                                    | Where                                                    |
| --------------------------------------- | -------------------------------------------------------- |
| The optimizer                           | `C:\Program Files\We-Amp\PageSpeed\factory_worker.exe`   |
| The library the module reaches it with  | `C:\Program Files\We-Amp\PageSpeed\pagespeed.dll`        |
| Its cache                               | `C:\ProgramData\We-Amp\PageSpeed\optimizer\`            |
| Its log, one JSON object per line       | `C:\ProgramData\We-Amp\PageSpeed\logs\optimizer.log`    |

- **The log is not rotated.** To start a new one, stop the service, rename or
  delete the file, and start the service again.
- **`.pagespeed-module-open.lock`** in the cache folder is a small hidden file
  that the IIS worker processes use to take turns when they open the cache.
  Leave it in place.
- **`optimizer.pre-install-<number>`** beside the cache folder is an earlier
  `optimizer` folder. The installer moves it aside when it installs the
  optimizer for the first time or again after an uninstall, and starts with an
  empty cache. The old folder keeps the old cache file at its full size, and the
  settings you saved (`pagespeed.json`): the new folder does not have them. Delete
  the old folder when you no longer need either.
- **Restarts.** If the service stops unexpectedly, Windows starts it again after
  one minute, the second time after another minute, and after that each time
  after five minutes. The count starts again after a day without a
  failure.

IIS compresses the optimized stylesheets and scripts by its own compression
settings. Sending the optimizer's stored gzip and Brotli copies
(`DaemonServeStoredEncodings`) is not available on IIS.

#### Change the cache size {#optimizer-cache-size}

The size belongs to the optimizer; the module reads it from there. Give it in
bytes when you run the installer. For a first install or an upgrade, for example
with 4 GiB:

```powershell
msiexec /i pagespeed-iis-<version>-win-x64.msi OPTIMIZERCACHESIZE=4294967296
```

To change it without an upgrade, run the MSI of the version that is installed,
as a repair. This takes every IIS site down for the duration, as above:

```powershell
msiexec /i pagespeed-iis-<version>-win-x64.msi REINSTALL=ALL REINSTALLMODE=vamus OPTIMIZERCACHESIZE=4294967296
sc.exe qc WeAmpPageSpeedOptimizer
```

The second command shows the service's command line; run it when the installer
is done. `--cache-size` must have the new value. The installer starts a service
that is set to `auto` again; start one that is set to `demand` yourself.

The optimizer makes a new, empty cache of the new size, so the first requests
are not optimized. The drive needs room for the old and the new cache together.
From 2.14.0 the optimizer deletes the cache file of the old size when it starts;
earlier versions leave it in the folder.

If you removed default `pagespeed.config` files after a move from IISpeed, a
repair can put them back:
[remove them again](/docs/migrate-from-iispeed/#file-not-put-back).

#### Turn it off {#optimizer-off}

Remove the two directives and run `iisreset`; the module goes back to optimizing
on its own. Then stop the service and keep it from starting with Windows:

```powershell
sc.exe stop WeAmpPageSpeedOptimizer
sc.exe config WeAmpPageSpeedOptimizer start= disabled
```

It stays disabled after an upgrade. An uninstall of the package removes the
service and its program files. It keeps the cache folder, the cache size you chose
and your `pagespeed.config` files. A later install uses that size, but not the old
cache, and installs the service disabled. If the two directives are still in a
`pagespeed.config`, remove them or turn the service on again: until then in-place
optimization is off.

### IIS Express

For local development with IIS Express, add the module to
`applicationhost.config` in `%userprofile%\Documents\IISExpress\config\`:

1. Copy the module DLL to a known location
2. Register the module twice under `<globalModules>` and `<modules>`: as
   `PageSpeedModule`, and as `PageSpeedFinalView` placed first in `<modules>`,
   as the installer does
3. Restart IIS Express

### Rights of the data folders {#folder-rights}

The installer sets the rights of the folders under `C:\ProgramData\We-Amp`.
Ordinary users can read the configuration but not add files; the cache and the
logs are for the web server and administrators.

An upgrade renames the old `cache` and `logs` folders once, to
`cache.pre-install-<number>` and `logs.pre-install-<number>`. Only administrators
can open them. Delete them when you no longer need them.

Black windows appear for up to a minute. Leave them open.

If setup stops during an upgrade, your sites usually keep running, but possibly
without the module. Solve the cause (see below) and run the installer again. If
you used the optimizer, turn it on again afterwards: see [The optimizer service](#the-optimizer-service).

**Setup stopped because of a configuration file.** The server-level
`pagespeed.config` and `iiswebspeed.config` count only when SYSTEM or an
administrator owns them and they have no second name (a hard link). An upgrade or
repair that finds another one stops before it changes anything. A first install
renames the file and uses the default configuration.

The message gives the general steps. To get the name of the file, its owner and
the exact commands, start the installer from an administrator Command Prompt.
They are then in the Application log, source "We-Amp PageSpeed Installer". To
start it there:

```bat
msiexec /i "C:\path\to\pagespeed-iis-<version>-win-x64.msi"
```

To accept the file, run the line from the event in a Command Prompt as
administrator. For `pagespeed.config`:

```bat
icacls "C:\ProgramData\We-Amp\PageSpeed" /inheritance:r /grant:r *S-1-5-18:(OI)(CI)F *S-1-5-32-544:(OI)(CI)F *S-1-5-32-545:(OI)(CI)RX && ren "C:\ProgramData\We-Amp\PageSpeed\pagespeed.config" pagespeed.config.old && copy "C:\ProgramData\We-Amp\PageSpeed\pagespeed.config.old" "C:\ProgramData\We-Amp\PageSpeed\pagespeed.config"
```

It closes the folder, renames the file to `.old` and makes a new copy. Then check
the new file, not the `.old` one, and remove it if it is not right. Run the
installer straight after: until then the web server may be unable to write its
cache. Delete the `.old` file when you have checked the new one.

If `ren` fails, another program has the file open, or there is already an `.old`
file. Close that program or restart the server, rename the older `.old` file, and
run the line again. You can also remove the configuration file and run the
installer again.

**Setup stopped because a folder is a link.** `We-Amp`, `PageSpeed` and
`IISWebSpeed` must be folders. Put the folder with your settings in the place of
the link and run the installer again. To keep the cache or the logs on another
disk, use `FileCachePath` and `LogDir`. A link at `cache` or `logs` does not stop
setup: it is renamed, a new folder takes its place, and a warning in the
Application log says so.

**Setup stopped because a folder is in use.** Close the program that has the
folder open, or restart the server, and run the installer again. When you start
the installer from an administrator Command Prompt, the Application log names
the folder. In an upgrade the old version may already be removed by then: your
sites keep running, but without the module, until the installer has run again. If
sites answer 503 after a failed upgrade, run the installer again as well.

**An application pool with its own account.** An account that is not in IIS_IUSRS
needs rights on both folders. Run this and recycle the pool:

```bat
icacls "C:\ProgramData\We-Amp\PageSpeed\cache" /grant "DOMAIN\account:(OI)(CI)M"
icacls "C:\ProgramData\We-Amp\PageSpeed\logs" /grant "DOMAIN\account:(OI)(CI)(RX,W)"
```

**PowerShell is blocked on the server.** Setup then works and logs a warning
(event ID 2), but does not check files that were already there and does not change
`IISWebSpeed`. Run a repair when PowerShell works again.

**Rights that you set yourself.** Rights for an account on `cache` or `logs` are
kept when SYSTEM or an administrator owns that folder. Rights for built-in groups,
other than the ones setup gives, and rights on a site's folder below `cache` are
not. Set those again after the upgrade.

**A server that came from IISpeed.** Setup does not close a cache that is still
under `IISWebSpeed`. When `iiswebspeed.config` has a `FileCachePath` there, change
it to `C:\ProgramData\We-Amp\PageSpeed\cache`.

Setup does not check a `FileCachePath` or `LogDir` in another place. Give such a
folder the rights that you want yourself.

**If you stay on 2.13.0 or earlier,** close the folders yourself. Run this in a
Command Prompt as administrator. It stops all sites on the server for a moment,
and the cache starts empty.

If you turned on the optimizer, run `net stop WeAmpPageSpeedOptimizer` first, and
`net start WeAmpPageSpeedOptimizer` after `iisreset /start`.

```bat
iisreset /stop
cd /d C:\ProgramData\We-Amp
icacls . /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F" "*S-1-5-32-545:(OI)(CI)RX"
icacls PageSpeed /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F" "*S-1-5-32-545:(OI)(CI)RX"
cd PageSpeed
ren cache cache.old
ren logs logs.old
icacls cache.old /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F"
icacls logs.old /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F"
md cache logs
icacls cache /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F" "*S-1-5-32-568:(OI)(CI)M" "*S-1-5-20:(OI)(CI)M" "*S-1-5-19:(OI)(CI)M" "*S-1-3-0:(OI)(CI)(IO)F"
icacls logs /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F" "*S-1-5-32-568:(OI)(CI)(RX,W)" "*S-1-5-20:(OI)(CI)(RX,W)" "*S-1-5-19:(OI)(CI)(RX,W)" "NT SERVICE\WeAmpPageSpeedOptimizer:(OI)(CI)(RX,W)" "*S-1-3-0:(OI)(CI)(IO)F"
```

Before 2.5.0 there is no optimizer service: leave the `NT SERVICE` entry out.
Only when the folder `IISWebSpeed` exists, on a server that came from IISpeed:

```bat
cd /d C:\ProgramData\We-Amp
icacls IISWebSpeed /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F" "*S-1-5-32-545:(OI)(CI)RX"
icacls IISWebSpeed /grant "*S-1-5-32-568:(AD)" "*S-1-5-20:(AD)" "*S-1-5-19:(AD)" "*S-1-5-32-545:(CI)(IO)(WD,AD)" "*S-1-3-0:(OI)(CI)(IO)F"
```

Then start IIS, load a page, and run `iisreset` once more, because 2.13.0 only
uses its disk cache from the second start:

```bat
iisreset /start
```

Also check with `dir /q` that SYSTEM or an administrator owns the
`pagespeed.config` and `iiswebspeed.config` files in `PageSpeed` and
`IISWebSpeed`.

## Verify it works

On IIS the module emits `X-Page-Speed`, the same header as the nginx module.
Check for it with PowerShell, at the address of your site. `http://localhost/`
normally reaches the Default Web Site:

```powershell
(Invoke-WebRequest "https://<your-domain>/" -UseBasicParsing).Headers["X-Page-Speed"]
```

If this fails on Windows Server 2016 because the site accepts only TLS 1.2, first run
`[Net.ServicePointManager]::SecurityProtocol = 'Tls12'` in the same window.

Then open `/pagespeed_global_admin` on the server itself.
[Is it working?](/docs/is-it-working/) has the other checks.

## Next steps

- [IIS configuration](/docs/iis-configuration/): `pagespeed.config`, lookup
  order, path matching and IIS tuning
- [Filter selection](/docs/filter-selection/): choosing and tuning filters
- [Admin console](/docs/admin-console/): restricting the admin pages
- [Migrate from IISpeed](/docs/migrate-from-iispeed/)
