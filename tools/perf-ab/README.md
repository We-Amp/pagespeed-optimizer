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
pip install -r requirements.txt -r requirements-dev.txt
python -m playwright install chromium
```

## Arms

An arms file says how the browser reaches each arm and how each arm's worker
is configured. Examples (loopback only) are in `examples/`.

**Two instances** (`examples/arms.instances.json`): run two front ends with
their own worker and cache, from the same build. `config` is PATCHed into
each worker at start (leave it out when each instance was started with the
setting already). This is the cleanest mode: each arm keeps a warm,
consistent cache. Each arm is verified once per page and profile, before
that combination's first measured run; the result is logged and stored in
`meta.json` (`verification`). It is not re-checked during the session, so
an instance whose configuration changes mid-run is not detected. Without an
HTML check the entry reads `NOT VERIFIED`.

**Hot reload** (`examples/arms.reload.json`): one front end and one worker.
Before each measurement the harness PATCHes the arm's `config` into the
worker and purges the page (`POST /v1/cache/purge`), then warms it again, so
every run sees HTML built under its own arm's setting. The setting must be
hot-reloadable (accepted by `PATCH /v1/config`); a rejected or ignored key is
a setup error, not a silent no-op. Reload mode requires `html_regex` or
`html_no_regex` on both arms and checks it before every measurement.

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

### Browsers and time budget

Every measured run launches one browser (warm-cache mode loads the page
twice in that same browser). Warm-up and verification launch more:

| Mode | Extra browser launches |
|---|---|
| instances | `warm.requests` + 1 or more verification loads, once per arm, page and profile |
| reload | `warm.requests` + 1 or more verification loads before **every** measurement, plus a config PATCH and a purge |

So a measurement costs one browser in instances mode and at least two in
reload mode (three with the example's `warm.requests: 1`).

Budget per measurement: browser launch (about 0.5 s) + throttled page load +
`--settle-ms` (4.5 s) + the CPU throttling check (0.4 s, on profiles with a
CPU slowdown), plus in reload mode the unthrottled warm-up loads and
`warm.delay_ms` each. Total measurements = pages x runs x 2 arms x profiles:
a 20-page corpus with the defaults is 20 x 15 x 2 x 2 = 1,200 measurements.
At about 8 s each on the mobile profile and 6 s on desktop that is roughly
2.5 hours in instances mode; reload mode adds roughly 2 to 4 s per
measurement (about another hour). Run it on a quiet machine, not on one that
is building.

### Profiles

| Profile | Viewport | Latency | Down / up | CPU |
|---|---|---|---|---|
| mobile | 412x823 @1.75, touch, mobile UA | 562.5 ms | 1.4 / 0.7 Mbit/s | 4x |
| desktop | 1350x940 @1 | 40 ms | 10 / 10 Mbit/s | 1x |

They follow the Lighthouse mobile ("Slow 4G", 4x CPU) and desktop presets.

Network throttling is checked on every run: the run records the CDP-timed
response of the document request, and when that is far below the emulated
latency the run is flagged `throttle_suspect`. CPU throttling is checked
too, on every profile with a CPU slowdown: after the metrics are read, the
run times the same busy work on the loaded page throttled and then
unthrottled (0.2 s each) and records the measured slowdown as
`nav.cpu_slowdown_measured`. A slowdown below the midpoint between 1x and the
requested rate (2.5x for the mobile profile's 4x) also flags the run
`throttle_suspect`, with `cpu_throttle_suspect` set. Such runs count as
errors in the `data_complete` gate rule by default, so they fail the gate.

## Gate specs

A gate spec lists rules, checked per profile. Lower is better for all three
metrics; differences are ON - OFF, in percent of the OFF median for LCP and
FCP and absolute for CLS (unless a rule sets `unit`). A rule without data
fails: the gate never passes on missing evidence. The rule types are
documented at the top of `perfab/gate.py`.

`gates/font-preload.json`, the gate for turning font preload hints on by
default:

- at least 15 valid ON/OFF pairs for every page in both profiles, so a run
  with `--runs 3` cannot pass (hard);
- no page dropped from the statistics, and no errored or `throttle_suspect`
  run (hard);
- no double fetch and no unused-preload warning in the ON arm (hard);
- pooled LCP and FCP do not regress: CI upper bound <= +1%;
- at least one of LCP, FCP or CLS improves, with a CI that excludes 0
  (in each profile);
- no page has an LCP regression whose CI lies entirely above +5%.

Excluded pages, errored runs and `throttle_suspect` runs are listed in
`report.md` and in full in `report.json`. When a rule uses the relaxed
`"scope": "any_profile"`, the result's `relaxations` and the report say so.

`no_double_fetch` counts network fetches by default; `"count": "requests"`
also counts repeat requests answered from the browser cache,
`ignore_url_regex` skips URLs such as beacons, and `"new_only": true`
counts only URLs that the OFF arm does not double-fetch on the same page.

## Tests

```bash
cd tools/perf-ab
python -m pytest -q tests/test_stats.py tests/test_gate.py tests/test_arms.py   # no browser
python -m pytest -q tests/test_smoke.py                       # headless Chromium, loopback only
```

The smoke test serves a page whose ON arm has a font preload without
`crossorigin` (fetched twice) and an unused image preload, and checks the
whole run, analyze and gate path in both modes. It is skipped when
Playwright's Chromium is not installed.
