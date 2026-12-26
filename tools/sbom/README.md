# Dependency verification

Three layers:

| Layer | Mechanism | Status | Blocks build? |
|---|---|---|---|
| **Curated SBOM gate** | `tools/generate-sbom.py` → grype on `sbom/mod_pagespeed-2.1.spdx.json` | shipped | **yes** (release + per-PR hygiene) — the published license SBOM |
| **Ground-truth blocking gate** | `tools/sbom/dep-scan.sh --fail-on medium --surfaces npm,cargo` | shipped | **yes** (per-PR + push, pinned DB) — npm + cargo |
| **Image blocking gate** | `tools/sbom/dep-scan.sh --images --fail-on medium --surfaces npm,cargo,image` | shipped | **yes** (daily + dispatch) — where built images exist |
| **Comprehensive scan + notify** | `tools/sbom/dep-scan.sh` (no `--fail-on`) + tracking issue | this dir | **no** on push/PR (live-DB sweep + files an issue on medium+) |

The two blocking gates are **not double-gating**, they cover different package
sets:

- The **curated gate** scans the hand-curated `generate-sbom.py` SPDX — the
  C++/Cyclone provenance rows plus the summarized `JS_DEPS`/`RUST_DEPS` rows.
  It is the **published, license-annotated** SBOM (customer security
  questionnaires, attestation). It can still drift from what ships.
- The **ground-truth blocking gate** scans the FULL transitive closure of the
  real committed lockfiles (workbench `pnpm-lock.yaml` + vtracer `Cargo.lock`)
  — the actual ground truth those curated rows summarize, with **zero drift**
  (re-derived each run). A medium+ CVE in any of those lockfiles fails the PR.

## `dep-scan.sh` — ground-truth scan (report-only + blocking)

Generates SBOMs from **committed, deterministic inputs** and scans with grype.
Per-surface ratchet status (blocking vs report-only):

| Surface | Input (deterministic) | Coverage | Gate status |
|---|---|---|---|
| **npm** | `tools/workbench/pnpm-lock.yaml` (committed) | covered | **BLOCKING** at medium+ (the per-PR blocking job) |
| **cargo** | `lib/image/vtracer_ffi/Cargo.lock` (committed; the Bazel build consumes it via `crate_universe` `from_cargo`, so build == scan — genuine zero-drift) | covered | **BLOCKING** at medium+ |
| **images** (`--images`) | the **built product images** from the local docker cache — `modpagespeed/worker`, `modpagespeed/nginx`, `pagespeed2-base-runtime`, `pagespeed2-dev` (apt + Chromium + `.so` layers) | covered, build-machine only | **BLOCKING** (the scheduled/dispatch dependency-scan run — where the images exist; cold cache degrades to non-gating "not built"): medium-band findings gate when **fixable**, High/Critical gate **always** — see "Image gate shape" below. Exception: `pagespeed2-dev*` is **report-only** (owner decision 2026-06-11) — it is the CI build toolchain, never shipped to customers; its rows/findings stay in the severity table (marked ⚠) and the daily issue but never bump the gate. |
| **.NET** | the shipped **`.nupkg`** (NOT a dev-time `dotnet restore` — that undercounts and the NativeAssets are injected by the release pipeline) | **deferred** to a post-build scan | report-only (when added) |
| **transitive C/C++** | Bazel external repos — Envoy's `cpe`+`release_date`+NVD model | **deferred**, lands in `mod_pagespeed` (the Envoy tree) | report-only (when added) |

The optimizer has no shipped Go or Python surface, so those ecosystems are intentionally absent.

### Image gate shape (2026-06-11)

For **image** surfaces only, the blocking path counts medium-band findings only
when `fix.state == "fixed"` — ones a rebuild (`dist-upgrade` picks up the patched
deb) or a base bump actually resolves — while **High/Critical findings gate
regardless of fixability** (a Critical in a shipped image never rides silently;
the out is an evidence-backed VEX statement or structural removal, like the
2026-06-11 trixie→noble nginx re-base). Rationale: after the 2026-06 remediation
pass, 100% of the **shipped** images' remaining mediums are `wont-fix`/`not-fixed`
upstream — nothing we ship can act on them — and "suppressing" them with
`not_affected` VEX claims would be dishonest (the analysis Chromium genuinely
links the codec libraries, and it runs `--no-sandbox` in containers, so neither
`vulnerable_code_not_present` nor a sandbox-mitigation justification holds).
The **npm/cargo gates are unchanged**: any medium+ finding blocks, fixable or
not. The full population always appears in every report and the daily tracking
issue, and evidence-backed VEX suppression remains available.

The report-only `pagespeed2-dev` toolchain image is the one surface that does
carry fixable findings (including Highs — e.g. netty/openjdk in its 2.6k-package
population); they are visible in every summary (⚠ row) and the daily issue, and
a periodic dev-image rebuild sweep is the cheap way to keep that pile down.

### Packages that are not from Ubuntu

The images are Ubuntu with Chromium, and the few libraries it needs, from Debian 12
(`docker/install-chromium.sh`). A scanner takes the distribution from the image, so the
script sorts the packages by maintainer and version and matches the Debian ones against
Debian's data. The result is part of the image's row and gates like the rest; when this
step fails, the row says **scan failed**.

Packages from neither of the two (nginx from nginx.org, the LLVM libraries from
apt.llvm.org) have a row "image, other origin". No distribution's data covers them, so
a clean result says nothing about them. A new name in that row needs a look.

### Published images (nightly)

The nightly also scans the images customers actually pull, so a CVE disclosed after a
release surfaces within a day. The `dep-scan-published` job resolves the newest published
(non-draft, non-prerelease) `v*` release, then runs
`dep-scan.sh --published-images <version> --fail-on medium --surfaces image` over
`ghcr.io/we-amp/pagespeed-worker`, `pagespeed-nginx` and `pagespeed-combined` at that
version, for both `linux/amd64` and `linux/arm64`. It uses the pinned grype database, the
same VEX files and the image gate shape above, and fails when the gate trips. Findings are
tracked in one issue titled "Published images: dependency findings", separate from the
nightly image scan issue.

### Two modes

```sh
# Report-only (default) — daily posture, always exits 0:
bash tools/sbom/dep-scan.sh             # npm + cargo (committed lockfiles)
bash tools/sbom/dep-scan.sh --images    # + built product images (build machine)

# Blocking — exits NON-ZERO on any finding at/above <sev> (after VEX
# suppression) on the requested surfaces:
bash tools/sbom/dep-scan.sh --fail-on medium --surfaces npm,cargo        # per-PR gate
bash tools/sbom/dep-scan.sh --images --fail-on medium --surfaces npm,cargo,image  # +images (the scheduled gate)
# outputs: sbom/scan/<source>.spdx.json, <source>.grype.json, SUMMARY.md
```

`--surfaces` restricts the scanned set (csv of `npm`,`cargo`,`image`); images
gate only when both `--images` is passed AND `image` is in `--surfaces`, so the
per-PR gate (`npm,cargo`) can't fail on images and a cold image cache degrades
to a non-gating "not built" row. Both flags accept
`--flag value` and `--flag=value`. The script is bash-3.2-safe (no associative
arrays / `${var,,}`) so it runs unchanged on macOS and the Linux CI runners.

### Grype DB: pinned for the blocking path, live for report-only

The **blocking** gate pins the grype DB so a newly-published CVE can't
non-deterministically break an in-flight PR/release:

- `tools/sbom/grype-db-pin.json` records the exact dated DB archive (`path` +
  `checksum` + `built`).
- `tools/sbom/provision-grype-db.sh` imports it (`grype db import <url>?checksum=…`)
  into an isolated `GRYPE_DB_CACHE_DIR`, and the gate runs with
  `GRYPE_DB_AUTO_UPDATE=false`. Bumping the pin is a deliberate, reviewed change
  (get the current archive from `grype db list -o raw`, update the JSON, re-run
  the gate).

The **report-only** scan (the daily scheduled run) uses the **live** DB so newly disclosed
CVEs surface promptly on the daily run; its results are therefore not byte-
reproducible run-to-run, which is fine for an alerting (non-gating) job.

### Determinism

It scans **only** each committed lockfile (copied into an isolated temp dir),
never a project tree — a `dir:` scan pulls in whatever `node_modules` / `obj` /
`bin` happen to be present (a .NET project dir was observed cataloging 744 npm
pkgs) — and it never generates a lockfile at scan time (a generated lockfile can
resolve differently than what the build pins). Images are scanned from the local
docker cache, so `--images` only produces results on the build machine where the
images exist; absent images show an explicit **not built** row. syft and grype
are **pinned** (`SYFT_PIN` / `GRYPE_PIN`). Any committed `sbom/*.vex.json`
suppressions are applied in both modes, so the report reflects the same triaged
reality as the gate.

## The ratchet

A raw scan surfaces a backlog, much of it not-applicable (vulnerable code not on
an execute path, dev/test-only deps). Failing on all of it immediately would
wall every PR. So each surface lands report-only, is triaged, then ratchets to
blocking:

1. Land report-only; the severity table appears on each run's Summary tab.
2. Triage findings into `sbom/*.vex.json` — `not_affected` + justification, or
   bump the real ones. A `not_affected` statement for a finding that has no
   fix yet should be time-boxed: put an `Expires: YYYY-MM-DD` marker at the
   start of its `impact_statement` (OpenVEX has no expiry field), and
   `tools/ci/validate-vex.py` — run before every grype invocation — fails the
   file once that date has passed, so the suppression gets re-evaluated
   instead of quietly outliving its evidence.
3. Once a surface is clean at medium+, add it to the blocking gate's
   `--surfaces` in the per-PR blocking job.

**Status:** **npm + cargo + images are now BLOCKING** at medium+.
- **npm + cargo** gate per-PR/push (the per-PR blocking job, pinned DB) and
  are clean at medium+ (only sub-threshold Low findings remain). A future
  medium+ CVE in those committed lockfiles fails the PR. `vitest` was bumped
  3.2.4 → 4.x to clear `CVE-2026-47429` (GHSA-5xrq-8626-4rwp, Critical) so npm
  is clean for the gate.
- **images** gate on the **scheduled / dispatch** dependency-scan run (the
  dedicated runner where the built `:latest` images live); a medium+ image CVE
  reddens that run and opens the `dependencies-cve` tracking issue. They are not
  gated per-PR because PRs never rebuild images.
- **.NET stays report-only** (when added) until triaged clean.

Every run on the default branch (push / schedule / dispatch on `main`) also
files-or-closes a single `dependencies-cve` tracking issue on medium+ findings,
so a newly disclosed CVE notifies immediately even on the non-blocking push
sweep. A pull_request run is a **dry run** of that step: it prints what the
live run would do (create / update / close / nothing, with the issue number)
to the log and the step summary and touches nothing — a PR's scan, clean only
because of a suppression the PR carries, must not close the tracker before it
   merges.

### Retiring the curated `generate-sbom.py` rows — deliberately deferred

The end-state is to retire the hand-maintained `JS_DEPS`/`RUST_DEPS` rows
in `tools/generate-sbom.py` for surfaces now covered by ground-truth scanning.
We verified the ground-truth scan **strictly supersedes** them for CVE-gating:
all 13 `JS_DEPS` are in the workbench `pnpm-lock.yaml` and all 34 `RUST_DEPS` are
in the vtracer `Cargo.lock` (which carries 50 crates total — 16 more than the
curated list). So the CVE-coverage redundancy is resolved by this PR's blocking
gate.

We **did not** delete those rows here, on purpose: `sbom/mod_pagespeed-2.1.spdx.json`
is the **published, license-annotated** SBOM (SPDX license expressions for
attestation / security questionnaires), and the ground-truth `dep-scan.sh` SBOMs
are gitignored (`sbom/scan/`), not published. Removing the rows would shrink the
customer SBOM and drop license provenance for those packages without a committed
replacement. Migrating the **published** SBOM to a ground-truth generator is the
larger "no drift" step — tracked below.

## Roadmap

- **Done (this PR):** npm + cargo ratcheted to **blocking** at medium+ with a
  pinned grype DB; `anchore/scan-action` SHA-pinned.
- **Next:** scan the shipped **`.nupkg`** for the .NET surface (report-only, then
  ratchet); port this scan to **`mod_pagespeed`** (whose dominant surface
  is the vendored Envoy C++ tree).
- **Then:** the Envoy-style C/C++ matcher (per-dep `cpe`+`release_date`, cached
  NVD feed, `validate.py` completeness gate) in `mod_pagespeed`.
- **Then:** migrate the **published** `generate-sbom.py` SBOM off its hand-curated
  `JS_DEPS`/`RUST_DEPS` rows onto a ground-truth generator (the load-bearing "no
  drift" step — see "Retiring the curated rows" above for why it's deferred).

## Image components outside the Bazel build (`check-image-components.py`)

The curated SBOM also lists what the images ship that the Bazel build does
not declare (`IMAGE_COMPONENTS` in `tools/generate-sbom.py`):

- the nginx dynamic modules the Dockerfiles build from source: `ngx_brotli`
  (nginx and combined images) and `ngx_http_geoip2_module` (the from-source
  nginx image, `docker/Dockerfile.nginx`);
- the brotli copy `ngx_brotli` builds them with (its `deps/brotli`
  submodule; v1.2.1 at the pinned `ngx_brotli` commit), with the
  `google:brotli` CPE, separate from the brotli the Bazel build declares.
  Its purl carries a `download_url` qualifier pointing into `ngx_brotli`, so
  the two copies have different purls and a VEX statement names exactly one;
- the Rust standard library (`rust-std`, the `rust-lang:rust` CPE at the
  rustc release), which rustc links into the daemon through the VTracer FFI.

They stay out of `cpp_dep_pins()`, because `tools/dependency/validate-deps.py`
checks that list against the Bazel declarations. `check-image-components.py`
ties the hand-written entries to their sources instead: every `git clone` in
a tracked Dockerfile must be of a listed component, checked out at the listed
commit in the same `RUN`; every listed component must still be cloned; the
brotli copy's version must still belong to the `ngx_brotli` commit it was
verified for (`pin_of`); and THIRD-PARTY-NOTICES must name the same rustc
release. The rustc release is the `rules_rust` default toolchain, so the
check also fails when the `rules_rust` version moves (`toolchain_of`) or
`rust.toolchain()` sets explicit versions. Moving a pin means moving the
entry with it.

The check also fails when two SBOM packages share a purl, and on any archive
a Dockerfile downloads that is not a component: a `curl` or `wget` of a
`.tar.*`, `.tgz` or `.zip` URL, a `curl` or `wget` piped into `tar` or
`unzip`, and every `ADD` of a URL. Such a download must become an
`IMAGE_COMPONENTS` entry or be acknowledged in `ARCHIVE_FETCHES` in the
check, keyed by file and URL with the reason; today that is the nginx source
the modules are compiled against (the image runs the distribution's nginx)
and the same source in the end-to-end test image. Installer scripts, signing
keys and data files (the GeoIP database) are not archives of code and are
not checked; neither are packages from the distribution's repositories.

`ngx_brotli` and `ngx_http_geoip2_module` have no NVD CPE, so the curated
grype scan cannot match them; their upstream changes are reviewed when the pin
moves, and the brotli library inside `ngx_brotli` is scanned by its CPE.

## The ada pin record (`ada-pin.json`, `check-ada-pin.py`)

The ada URL library is built from a pinned release archive with a
hand-written BUILD file, `third_party/ada.BUILD`. pagespeed-optimizer and
mod_pagespeed pin the same release with the same BUILD file, byte for byte.
`ada-pin.json` records the pin in one place (version, archive URL and
SHA-256, BUILD file SHA-256), so the two repositories can be compared with
each other, and `check-ada-pin.py` (a CI step next to the SBOM checks)
fails when the record and the tree disagree:

- the pin itself (pagespeed-optimizer: the `ada` `http_archive` in
  `MODULE.bazel`; mod_pagespeed: `ADA_VERSION` and `ADA_SHA` in
  `bazel/repositories.bzl`);
- the SHA-256 of `third_party/ada.BUILD` (a one-byte edit fails);
- the patches applied on top of the release, if any (see "Patches on top of
  the release" below);
- the archive `tools/url-corpus/generate.py` downloads, when that file is
  present.

A tree with neither an ada pin nor `ada-pin.json` passes; one with only one
of them fails, and so does one that keeps `third_party/ada.BUILD` or a
`third_party/ada-*.patch` without a pin the check can read. The name
`http_archive` must be bound once, to the rule from
`@bazel_tools//tools/build_defs/repo:http.bzl`, and the ada rule takes no
`*` or `**` argument and sets only `name`, `url` or `urls`, `sha256`,
`strip_prefix`, `build_file`, `patches` and `patch_args` (an allowlist: any
other attribute, such as `files` or `strip_components`, fails); `urls`, when
used, is a list of exactly one literal URL. Whenever `third_party/ada.BUILD`
exists, `ada-pin.json` must exist too. The corpus generator is parsed with
Python's `ast` module (a syntax error fails), and the check requires exactly
this of it: the name `ADA` is bound once, by one module-level `ADA = {...}`
dict literal whose keys are all string constants (no `**` unpack), and is
only ever read as the first positional argument of `fetch()`; `build_ada()`
calls `fetch()` at least once and always with `ADA` itself as that argument;
`fetch` is defined once, at module level, never rebound and only ever
called; no attribute is named `ADA` or `fetch`; and the file uses none of
`globals`, `locals`, `vars`, `getattr`, `setattr`, `delattr`, `exec`, `eval`,
`compile` (`re.compile` apart, while `re` is bound only by `import re`),
`__import__`, `__dict__`, `__builtins__`, `__setattr__`, `__delattr__` or
`__globals__` (as a name or an attribute), no attribute named `modules`, no
`from sys import modules`, and no import of `builtins`, `importlib` or
`__main__`. What
`fetch()`'s own body does with its argument is left to review.
`--self-test` runs the check against broken copies of the tree and fails
unless each one is caught.

To bump ada: change the pin (and `third_party/ada.BUILD` if needed) and the
corpus generator, regenerate the record with
`tools/sbom/check-ada-pin.py --print > tools/sbom/ada-pin.json`, regenerate the
SBOM, notices and the URL corpus, and make the same change in both
repositories. The SBOM lists ada with the CPE
`cpe:2.3:a:ada-url:ada:<version>:*:*:*:*:*:*:*`, which is what grype matches
C and C++ advisories against.

### Patches on top of the release

A change we need before ada releases it is carried as a patch file in
`third_party/`, named in the `ada` `http_archive`'s `patches` with
`patch_args = ["-p1"]` (no other patch attribute is accepted). The record
lists each patch with four fields:

- `path` and `sha256`: checked against the file, so a one-byte edit fails;
- `upstream`: a link to the change the patch carries;
- `drop_when`: when to remove it, normally the first ada release that
  contains the change.

`--print` derives `path` and `sha256` from the tree and copies `upstream` and
`drop_when` from the committed record; write those two by hand for a new
patch. The corpus generator builds the release without the patches, on
purpose: the corpus is then an answer key from unpatched ada, and the corpus
tests check the patched build against it. Both repositories carry the same
patch files and the same record. To drop a patch: remove the file, its
`patches` entry and its record entry together, in both repositories.

Carried now:

- `ada-4.1.1-idna-long-label-perf.patch` (`src/ada_idna.cpp` only): punycode
  encoding and the canonical ordering of combining marks take O(n log n) in
  the label length instead of O(n^2), with the same output. It is the idna
  library change 8085c16, merged upstream as ff0825083
  ([ada-url/idna#112](https://github.com/ada-url/idna/pull/112)), applied
  to ada's copy of idna. Drop it at the first ada release that
  contains that change or its upstream equivalent.
