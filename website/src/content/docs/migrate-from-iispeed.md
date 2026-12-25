---
title: 'Migrate from IISpeed'
description: 'Move from IISpeed to the mod_pagespeed IIS module: save the configuration, uninstall IISpeed, put the server file back, run the MSI, verify, roll back.'
order: 14
group: 'Upgrade and migrate'
lastUpdated: 2026-12-25
datePublished: 2026-10-08
faq:
  - q: 'What happens to my IISpeed subscription?'
    a: 'You can renew it until 1 December 2027, at your current rate. If your paid term runs past that date, it still includes help by email, but we promise no critical fixes after 1 December 2027. A running IISpeed subscription includes help by email with the move and with mod_pagespeed, at no extra cost, for as long as it runs. You carry out the move yourself. IISpeed customers can also transfer their subscription or license to mod_pagespeed at no cost, and keep the paid term they have left: request the transfer through the form at https://modpagespeed.com/contact/?topic=iispeed-transfer. A license without a paid term left does not include support. No new license is needed. Other questions go to info@we-amp.com.'
  - q: 'Do I have to rewrite my IISpeed configuration?'
    a: 'No, the directives stay the same: the module accepts the `iispeed` directive prefix and reads `iiswebspeed.config` files where no `pagespeed.config` exists. Uninstalling IISpeed deletes its server-level `iiswebspeed.config`. Save that file first and put it back before you run the MSI. The per-site files stay in place.'
---

IISpeed is a separate, paid product that has reached end of life. There will be
no new IISpeed builds. Critical fixes until 1 December 2027 are delivered as the current
mod_pagespeed IIS module, a pre-built, signed installer that takes the place of IISpeed,
starting with 2.14.0. "Critical" means security issues rated critical or high, data loss,
and server crashes. The old IISpeed installer, from September 2022, does not contain the
fix for CVE-2023-4863 and will not get it; the module does contain it. The
[end-of-life advisory](/docs/end-of-life-releases/) says what is known and what to do.

:::warning[Test before production]
The module comes from the same code lineage, but it has diverged a lot from IISpeed. Do
the whole move in an acceptance (staging) environment first, and check your own pages
there, before you change a production server.
:::

The move is an uninstall, an install and a check. Uninstalling IISpeed deletes its
server-level `iiswebspeed.config`. Save that file first and put it back before you run
the MSI (step 2). The per-site files stay in place. The IIS package ships as a signed installer on the
mod_pagespeed GitHub release. [The IIS module page](/iis/) has the requirements
and the first-run check.

## Help with the move

A running IISpeed subscription includes help by email with the move and with
mod_pagespeed, at no extra cost, for as long as it runs. You carry out the move yourself.

No running IISpeed subscription? For paid help with the move, write to
[info@modpagespeed.com](mailto:info@modpagespeed.com).

## Before you start

1. **Save your configuration.** Copy the `iiswebspeed.config` files (the
   server-level one under `%ProgramData%\We-Amp\IISWebSpeed\` and any
   per-site file in a site's physical root) somewhere safe. If your
   server-level file is `%ProgramData%\We-Amp\PageSpeed\pagespeed.config`, save
   that one too. Do not skip this:
   uninstalling IISpeed deletes the server-level file. You put the copy back in
   step 2, and again if you roll back.
2. **Keep the IISpeed installer** you installed from. It is your rollback.
3. **Plan for an empty cache.** Uninstalling IISpeed deletes its cache and log
   directories. The module optimizes your resources again on the first requests
   after the move, also in your acceptance test.

## Steps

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

1. **Uninstall IISpeed.** _Apps & features_ (or _Programs and Features_) →
   remove "IISpeed", then run `iisreset` so no worker process still holds the
   old module. Don't run the two modules on one server: that is not supported.
2. **Put the server-level file back** at
   `%ProgramData%\We-Amp\IISWebSpeed\iiswebspeed.config`; create the folder if
   it is gone. Copy the file as an administrator, for example from a Command
   Prompt that you opened with "Run as administrator"; don't move it, because a
   moved file keeps its old owner. On a first install, setup
   renames a server-level file that neither SYSTEM nor an administrator owns and
   uses the default configuration, so your settings would not be read. Do this
   before you run the MSI: the installer (2.13.0 and later) then leaves out its own default
   files, which would hide your settings. If a `FileCachePath` in your files names
   a folder outside `%ProgramData%\We-Amp\IISWebSpeed\cache\` and
   `%ProgramData%\We-Amp\PageSpeed\cache\`, check that the folder exists and
   that the account IIS uses can write to it. If it is missing, create it now:
   without it, the site shows an error text.
3. **Install the module.** Download the signed MSI from the
   [download page](/download/) and run it, then `iisreset`. The installer
   registers the module as a native HTTP module and creates the default cache
   directory at `%ProgramData%\We-Amp\PageSpeed\Cache`.
   [Install on IIS](/docs/install-iis/) has the requirements.
4. **Check that the configuration is read.** The module reads the server-level
   file you put back and the per-site IISpeed files. In each place it looks, it
   prefers `pagespeed.config` over `iiswebspeed.config`. At the server level it
   uses the first of the `PageSpeed\` and `IISWebSpeed\` directories under
   `%ProgramData%\We-Amp\` that has a config file. The module only optimizes a
   site that has its own `pagespeed.config` or `iiswebspeed.config` in its root.
   Directives with the `iispeed` prefix are accepted alongside `pagespeed` and `ModPagespeed`. A
   `FileCachePath` under `%ProgramData%\We-Amp\IISWebSpeed\cache\` keeps
   working: the module makes the directory again on the first request. Better is
   to change it to `C:\ProgramData\We-Amp\PageSpeed\cache`: setup sets the
   rights of that folder, but not of a cache under `IISWebSpeed`. [IIS configuration](/docs/iis-configuration/) has the lookup
   order.
5. **Verify.** On IIS the module emits `X-Page-Speed`. Use the address of an
   optimized site, one that has its own configuration file. Often
   `http://localhost/` is not one: the Default Web Site counts only when it has
   such a file too.

   ```powershell
   (Invoke-WebRequest http://your-site/ -UseBasicParsing).Headers["X-Page-Speed"]
   ```

   Then open `/pagespeed_global_admin` on the server itself: the Configuration
   page lists the active filters, so you can confirm your directives loaded.
   [Is it working?](/docs/is-it-working/) has the other checks.
6. **Rename the rest when convenient.** `pagespeed.config` takes priority when
   both files exist in a directory. For a site whose own `iiswebspeed.config`
   is still in use, rename it to `pagespeed.config` at your own pace; no
   content changes are needed.

If your server-level file is
`%ProgramData%\We-Amp\PageSpeed\pagespeed.config`, check that it is still there.
The installer then adds a `pagespeed.config` to the IIS default web root, which
turns optimization on for the Default Web Site. Remove it if that site had no
such file before.

## Already installed the module without putting the file back? {#file-not-put-back}

Put your saved file back at
`%ProgramData%\We-Amp\IISWebSpeed\iiswebspeed.config`. Remove
`%ProgramData%\We-Amp\PageSpeed\pagespeed.config` and the `pagespeed.config` in
the IIS default web root, normally `C:\inetpub\wwwroot`, but only if the
installer made them and you have not changed them. If you put your settings in
them, keep them: the module reads them. Run `iisreset`. If you later use Repair on the module, remove both files again. No saved
copy? Restore the file from a backup of the server.

## Common stumbles

- **"Module DLL could not be registered"** is almost always an IISpeed
  remnant: the old native module is still registered in
  `applicationHost.config` although its files are gone. Remove the
  `IISWebSpeed` entry, run `iisreset`, and run the MSI again.
- **Pages load but nothing is optimized.** Check the rewrite level in your
  configuration (`PassThrough` optimizes nothing), a `Disallow` that excludes
  the site root, or an application pool identity that cannot write to the
  cache directory. The admin console's Statistics page shows which: no image
  rewrites means the rewrite never ran; `resource_url_domain_rejections`
  points at a `Disallow` or domain mismatch.
- **Combined resources return 404.11.** `combine_css` and
  `combine_javascript` produce URLs with a `+`; allow double escaping in the
  site's `web.config`. See [IIS tuning](/docs/iis-configuration/#iis-tuning).

## Roll back

Uninstall the module from _Apps & features_, run `iisreset`, reinstall the
IISpeed installer you kept, put your saved server-level file back, rename
any per-site files you renamed back to `iiswebspeed.config`, and run `iisreset`
again. Nothing on our side needs undoing. Uninstalling the module takes
every IIS site on the server down for the duration, as installing it did.

Going back to IISpeed also brings back the libraries in its installer, without the fix
for CVE-2023-4863. If you do not need optimization in the meantime, leave IISpeed
uninstalled; see the [end-of-life advisory](/docs/end-of-life-releases/#what-to-do).
