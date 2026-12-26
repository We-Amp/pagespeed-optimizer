---
title: 'Check a server with pagespeed-doctor'
description: 'Run pagespeed-doctor on an Apache or nginx server: what each check means, the options and exit codes, and the JSON output for scripts and monitoring.'
order: 57.5
group: 'Operate'
menu: true
lastUpdated: 2026-12-26
datePublished: 2026-12-26
---

`pagespeed-doctor` tells you whether mod_pagespeed works on a server and, if
not, why. The Apache package (`mod-pagespeed`) and the nginx package
(`nginx-module-pagespeed`) install it from 2.9.0. It changes nothing on the
server, with one exception: with `--allow-cache-writes`, the config test can
create files in the cache.

IIS, ASP.NET Core and the optimizer's Docker images do not have it. On IIS, use
the [admin console](/docs/admin-console/).

## Run it

Name your site:

```bash
sudo pagespeed-doctor --host www.example.com
```

The doctor does not follow redirects. If your site redirects HTTP to HTTPS, give
the full address instead:

```bash
sudo pagespeed-doctor --url https://www.example.com/
```

<a id="without-host"></a>**Without `--host` or `--url`** it requests
`http://127.0.0.1/`, which is the default server of nginx or Apache, and that can be
another site than yours. After the
[nginx install steps](/docs/installation-module/#native-nginx-module) the module is
in standby there, so the report says `NOT WORKING` and D04 says
`pagespeed is in standby`. That is normal. Leave `pagespeed standby;` as it is, and
name your site.

The report has one line per check, and the lines you need to repair a problem:

```text
pagespeed-doctor 2.14.0 -- nginx 1.24.0 (ubuntu-24.04), nginx-module-pagespeed 2.14.0-r1~noble, pagespeed-optimizer 2.14.0

  PASS  D02 Module loaded     ngx_pagespeed_module.so loaded once via /etc/nginx/modules-enabled/50-mod-pagespeed.conf:4 (package 2.14.0-r1~noble)
  FAIL  D03 Config test       config test fails: unknown pagespeed option EnableFilterss; did you mean EnableFilters? (/etc/nginx/conf.d/pagespeed.conf:5)
        fix: Correct the option name to EnableFilters, then run the config test again.
        see: sed -n '5p' '/etc/nginx/conf.d/pagespeed.conf'
        docs: https://modpagespeed.com/docs/configuration/
  SKIP  D04 Module answering  skipped: depends on D03
  ...

Verdict: NOT WORKING -- 1 failure(s), 0 warning(s). Fix D03 first.
```

The checks run in order, and a check is skipped when one it depends on has
failed. So fix the first `FAIL`, run the doctor again, and repeat.

Run it with `sudo`. Without root it skips the config test and does some
ownership checks only in part, and the verdict says so.

To test another page than the home page, add `--path /products/` to `--host`, or
put the path in the `--url` address. With `--url`, the options `--path` and
`--port` have no effect.

## What it checks

| Check | Fails or warns when |
| --- | --- |
| D02 Module loaded | The module is not loaded, is loaded twice, its file is missing, or it was built for another nginx version. |
| D03 Config test | The server's own config test fails. For a mod_pagespeed option, the report says whether it was removed, misspelled, in the wrong block or given wrong arguments. If the test passes, options and filters that are deprecated give a warning. |
| D04 Module answering | The server does not answer, or the test page has no `X-Page-Speed` (nginx) or `X-Mod-Pagespeed` (Apache) header. The report names the likely reason, such as `pagespeed off` or a page that is not HTML. `HTTP 301` means a redirect: use `--url`. Standby on the default server is normal: [name your site](#without-host). |
| D05 Optimizing | The page has no optimized URLs compared with its `?PageSpeed=off` copy. This can be a warning only, because optimization happens after the first requests: load the page again and repeat the check. |
| D11 Cache directory | The web server user cannot write to a cache directory, the directory holds files owned by root, or its disk is more than 90% full. Also when the module's list of integrity hashes there belongs to the wrong user; the report then gives the `rm` command for that list. |
| D12 Optimizer worker | `DaemonSocketPath` is set, but the worker is not running, the web server user cannot reach its socket, or the worker reports `DEGRADED`. |

Six more checks run only when you serve pages to AI agents, that is with
`AgentOptimize on` or a serve mode of the [HTML cache](/docs/html-cache/):

| Check | Fails or warns when |
| --- | --- |
| D13 Optimizer library | The optimizer library is missing or too old to serve from the HTML cache. |
| D14 Worker agents | The worker's shared configuration cannot be read, or the worker runs without `--agent-optimize`. |
| D15 Worker markdown | The worker does not make Markdown copies of stored pages. |
| D16 Module directives | `DaemonHtmlCache` is set to a serve mode, but `AgentOptimize` is not on for that server. Or a `DaemonHtmlCachePolicy` line is refused or needs attention. |
| D17 Decision log | `LogDir` is not set, does not exist, or the web server user cannot write to it. A warning: serving works without it. |
| D18 Restart order | The optimizer was upgraded, but the web server or the worker still runs the replaced files. A warning. |

The report leaves these six out when agent serving is not configured, except D16
when there are `DaemonHtmlCachePolicy` lines. With `AgentOptimize on` but no serve
mode, only D16 runs.

## Options

| Option | Meaning |
| --- | --- |
| `--host NAME` | Send this host name with the test request. |
| `--path /page` | The page to test. Default `/`. |
| `--port N` | The local port. Default 80. |
| `--url URL` | Test this URL instead of `http://127.0.0.1/`. Statistics are read only if the URL names `127.0.0.1` or `localhost`. |
| `--server nginx` or `--server apache` | Pick one when both are installed. |
| `--config FILE` | The server's main configuration file, if it is not the default. |
| `--no-configtest` | Skip the config test. |
| `--allow-cache-writes` | Run the config test where it cannot be kept away from the cache; see [below](#the-config-test-is-skipped). |
| `--verbose` | Show the file and line for passing checks too. |
| `--json` | Print one JSON document instead of the report. |
| `--html-cache-path PATH` | Print which [`DaemonHtmlCachePolicy`](/docs/configuration/#daemonhtmlcachepolicy) rule applies to this path in each virtual host, with the resulting HTML cache settings. No other check runs. |

## Use it in scripts and monitoring

The exit code gives the result:

| Exit code | Meaning |
| --- | --- |
| 0 | No check failed or gave a warning. Skipped checks do not count, so in monitoring also test that D04 has the status `pass`. |
| 1 | Warnings only, or the config test did not run. |
| 2 | At least one check failed. |
| 3 | The doctor could not run: a wrong option, no supported server found, or both nginx and Apache installed and no `--server`. |

`--json` prints the same result as data:

```json
{
  "schema": "pagespeed-doctor/1",
  "doctor_version": "2.14.0",
  "verdict": "not_working",
  "exit_code": 2,
  "summary": { "pass": 2, "warn": 0, "fail": 1, "skip": 9 },
  "checks": [
    {
      "id": "D03",
      "title": "Config test",
      "status": "fail",
      "code": "directive_typo",
      "message": "config test fails: unknown pagespeed option EnableFilterss; did you mean EnableFilters? (/etc/nginx/conf.d/pagespeed.conf:5)",
      "fix": {
        "hint": "Correct the option name to EnableFilters, then run the config test again.",
        "commands": [
          { "command": "sed -n '5p' '/etc/nginx/conf.d/pagespeed.conf'", "mutates": false }
        ],
        "doc": "https://modpagespeed.com/docs/configuration/"
      }
    }
  ]
}
```

This example is shortened. `verdict` is `working`, `working_with_warnings` or
`not_working`. With exit code 3 it is `doctor_error`, and `error` says why.

In a script, test `id`, `status` and `code`, not the text of `message`. The
check ids and codes keep their meaning as long as `schema` stays the same. A
later release can add new ones, so ignore an id or code you do not know.

One check can have several findings, such as D16 when more than one
`DaemonHtmlCachePolicy` line needs attention. `code` then names one of them, and
`evidence` lists them all.

The doctor never runs the commands under `fix`. A command that would change the
system has `"mutates": true`.

## What it reads and writes

- It does not edit your configuration, reload a service, purge a cache or
  change file ownership. It writes only to its own temporary directory, which it
  deletes at the end.
- It connects to the server itself, to local sockets, and to the URL you give
  with `--url`. It sends no data to anyone else.
- It shows the values of paths, on/off settings and filter names. Any other
  value appears as `***`. Read a report before you share it: file paths are in
  it.

## The config test is skipped

A config test run as root can leave files in the cache that the web server user
cannot replace. The doctor therefore hides the cache directories from the test,
and skips D03 when it cannot do that:

- **In most containers**, because it needs a private mount namespace.
- **When a cache directory does not exist yet.** The report names it. If it is
  the module's own cache, create it with the web server user as owner. If it is
  under `/var/cache/pagespeed-optimizer`, do not create it: check that the
  optimizer runs and that `DaemonVolumePath` is right.
- **When an `include` path contains a variable** that it cannot resolve.
- **When mod_pagespeed is configured without a `FileCachePath`.**

The verdict is then at least a warning, because the configuration was not
tested. You can run `nginx -t` or `apachectl -t` yourself, or use
`--allow-cache-writes`. If the test leaves files owned by root in the cache, D11
reports how many, with the command that repairs them.

## Known limits

- nginx started with a different prefix (`nginx -p`) is not detected. Name the
  main file with `--config`.
- The doctor reads both sides of Apache's `<IfModule>` and `<IfDefine>`.
- An nginx value with braces, such as `/var/${name}/x`, must be in quotes to be
  read correctly.
- Agent settings are read without regard to the block they are in. An
  `AgentOptimize on` in one virtual host counts as on.

## Next steps

- [Is it working?](/docs/is-it-working/) has the checks you can do by hand.
- [Troubleshoot common issues](/docs/troubleshooting/) goes by symptom.
