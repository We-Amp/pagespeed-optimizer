# perf-ab: browser A/B for one optimizer option

Measures one worker option **ON vs OFF** on a corpus of pages in a real
Chrome, then decides PASS/FAIL against a gate spec.

- Both arms are served by the **same worker build**; the option is toggled
  by configuration only (two worker instances, or hot reload through
  `PATCH /v1/config`), never by a rebuild.
- Arms alternate per run (ON, OFF, ON, OFF, ...), so slow drift on the host
  or the network lands on both arms alike. `--order abba` also alternates
  which arm goes first.
- Each run is a fresh browser with a fresh profile (empty HTTP cache), with
  network and CPU throttling applied through CDP
  (`Network.emulateNetworkConditions`, `Emulation.setCPUThrottlingRate`),
  on a mobile and a desktop profile. `--warm-cache` measures a repeat view
  instead.
- LCP, FCP and CLS come from `PerformanceObserver` in the page (CLS uses the
  session-window definition web-vitals uses).
- The CDP Network log gives the request count per URL; any URL fetched from
  the network more than once in a run is a **double fetch**. Chrome's
  "preloaded but not used" and "preload ... is found, but is not used"
  console warnings are collected per run. Both can feed hard gate rules.
- Statistics are paired: per page the median paired difference (ON - OFF)
  with a bootstrap CI over the runs; corpus-wide a pooled two-level paired
  bootstrap (resample pages, then runs within each page) with 95% CIs.
- Output: `runs.jsonl` (one record per run), `meta.json`, `report.json` and
  `report.md`.

Nothing here talks to a third-party host: the browser only loads the pages
you list, and the tests use loopback servers.

## Setup

Python 3.12+.

```bash
cd tools/perf-ab
python3 -m venv .venv && . .venv/bin/activate
pip install -r requirements.txt
python -m playwright install chromium
```

## Arms

An arms file says how the browser reaches each arm and how each arm's worker
is configured. Examples (loopback only) are in `examples/`.

**Two instances** (`examples/arms.instances.json`): run two front ends with
their own worker and cache, from the same build. `config` is PATCHed into
each worker at start (leave it out when each instance was started with the
setting already). This is the cleanest mode: each arm keeps a warm,
consistent cache.

**Hot reload** (`examples/arms.reload.json`): one front end and one worker.
Before each measurement the harness PATCHes the arm's `config` into the
worker and purges the page (`POST /v1/cache/purge`), then warms it again, so
every run sees HTML built under its own arm's setting. The setting must be
hot-reloadable (accepted by `PATCH /v1/config`); a rejected or ignored key is
a setup error, not a silent no-op.

How the browser reaches an arm:

- `base_url` replaces scheme, host and port of each corpus entry (paths in
  the corpus are resolved against it);
- `host_resolver_rules` keeps the corpus URL and its `Host` header and only
  redirects the connection (Chrome `--host-resolver-rules`), with
  `ignore_https_errors` for a test certificate
  (`examples/arms.host-rules.json`). Corpus entries must then be full URLs.

`html_regex` / `html_no_regex` per arm check the raw HTML each arm serves
before it is measured. Warm-up repeats until the check passes (up to
`warm.max_attempts`), and a check that never passes stops the run. Use them:
they are what proves the two arms really differ.

The management API token is read from the environment variable named by
`api_token_env` (default `PAGESPEED_API_TOKEN`).

## Corpus

A text file, one URL or path per line, `#` comments, an optional note after
the URL (`examples/corpus.example.txt`).

**Do not commit a real corpus or arms file to this repository.** Corpus URLs
and host names are deployment-specific; keep them outside the tree, or name
them `*.local.txt` / `*.local.json` here (git-ignored). The same goes for
`results/`.

## Running

```bash
python3 perf_ab.py run \
  --arms /path/to/arms.json \
  --corpus /path/to/corpus.txt \
  --out results/font-preload-1 \
  --gate gates/font-preload.json
```

Options: `--runs` (default 15 per arm per page), `--profiles`
(default `mobile,desktop`), `--profiles-file` (JSON that overrides or adds
profiles), `--order abab|abba`, `--warm-cache`, `--settle-ms` (wait after the
load event, default 4500: Chrome emits the unused-preload warning about 3 s
after load), `--timeout-ms`, `--channel chromium|chrome`, `--chrome PATH`,
`--headed`, `--append`, `--bootstrap` (default 2000), `--seed`,
`--min-pairs` (default 3; pages with fewer valid pairs are reported and left
out of the statistics).

Re-analyze (for example with another gate) without measuring again:

```bash
python3 perf_ab.py analyze results/font-preload-1/runs.jsonl --gate gates/font-preload.json
```

Exit status: 0 PASS (or no gate), 1 FAIL, 2 setup or usage error.

Runtime: each run is one page load plus `--settle-ms`. With the defaults, a
20-page corpus is 20 x 15 x 2 arms x 2 profiles = 1,200 runs; at about 8 s a
run on the mobile profile that is a few hours. Run it on a quiet machine, not
on one that is building.

### Profiles

| Profile | Viewport | Latency | Down / up | CPU |
|---|---|---|---|---|
| mobile | 412x823 @1.75, touch, mobile UA | 562.5 ms | 1.4 / 0.7 Mbit/s | 4x |
| desktop | 1350x940 @1 | 40 ms | 10 / 10 Mbit/s | 1x |

They follow the Lighthouse mobile ("Slow 4G", 4x CPU) and desktop presets.
Each run records the CDP-timed response of the document request;
when it is far below the emulated latency the run is flagged
`throttle_suspect` and `analyze` warns.

## Gate specs

A gate spec lists rules, checked per profile. Lower is better for all three
metrics; differences are ON - OFF, in percent of the OFF median for LCP and
FCP and absolute for CLS (unless a rule sets `unit`). A rule without data
fails: the gate never passes on missing evidence. The rule types are
documented at the top of `perfab/gate.py`.

`gates/font-preload.json`, the gate for turning font preload hints on by
default:

- no double fetch and no unused-preload warning in the ON arm (hard);
- pooled LCP and FCP do not regress: CI upper bound <= +1%;
- at least one of LCP, FCP or CLS improves, with a CI that excludes 0
  (in each profile);
- no page has an LCP regression whose CI lies entirely above +5%.

`no_double_fetch` counts network fetches by default; `"count": "requests"`
also counts repeat requests answered from the browser cache,
`ignore_url_regex` skips URLs such as beacons, and `"new_only": true`
counts only URLs that the OFF arm does not double-fetch on the same page.

## Tests

```bash
cd tools/perf-ab
python -m pytest -q tests/test_stats.py tests/test_gate.py   # no browser
python -m pytest -q tests/test_smoke.py                       # headless Chromium, loopback only
```

The smoke test serves a page whose ON arm has a font preload without
`crossorigin` (fetched twice) and an unused image preload, and checks the
whole run, analyze and gate path in both modes. It is skipped when
Playwright's Chromium is not installed.
