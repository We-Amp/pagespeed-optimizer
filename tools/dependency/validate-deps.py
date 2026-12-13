#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
"""Completeness gate for the bundled C/C++ CVE matcher (offline, fast).

The dependency list is the one tools/sbom/check-cpe-coverage.py enumerates
from MODULE.bazel and bazel/*.bzl (every declared repository that is not in
its NOT_BUNDLED list), so a new http_archive or bazel_dep cannot land
unscanned, and the parser is not duplicated here. The check fails when:

  * that list and tools/generate-sbom.py's cpp_dep_pins() (the pins the scan
    uses) name different dependencies, or the declarations cannot be parsed;
  * a bundled dependency has no cpe-map.yaml entry, or its entry is malformed:
    cpe (a CPE the SBOM also carries, or "N/A" with a justification),
    release_date, and osv_git (+ osv_ref) or osv_none; a cpe "N/A" dependency
    needs osv_git; osv_git must name the repository the SBOM names;
  * cpe-map.yaml has an entry for a dependency that is not bundled (stale);
  * a cve-ignore.yaml entry names an unannotated dependency, its
    pinned_version is not the pin, its fixed_in is above the pin, or it
    suppresses no finding in the snapshot (stale);
  * an osv-ignore.yaml entry names a dependency without osv_git, its
    pinned_version is not the pin, or it suppresses no record (stale).

The cve-ignore.yaml and osv-ignore.yaml rules are mod_pagespeed's, so the two
repositories triage the same way; tools/dependency/cve_scan.py is shared with
mod_pagespeed byte for byte (see tools/dependency/engine-pin.json).

Usage:
    tools/dependency/validate-deps.py
    tools/dependency/validate-deps.py --snapshot FILE   # e.g. a rebuilt one
"""

import argparse
import importlib.util
import os
import re
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOLS_DIR = os.path.join(REPO_ROOT, "tools")
DEP_DIR = os.path.join(TOOLS_DIR, "dependency")
CPE_MAP_PATH = os.path.join(DEP_DIR, "cpe-map.yaml")

sys.path.insert(0, DEP_DIR)

from cve_scan import (  # noqa: E402  (shared parsers + matcher)
    SNAPSHOT_PATH,
    _gen,
    load_cpe_map,
    load_cpp_deps,
    load_ignores,
    load_osv_ignores,
    load_snapshot_doc,
    load_snapshot_osv,
    osv_ref_for,
    parse_version,
    scan,
)


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


coverage = _load(
    "check_cpe_coverage", os.path.join(TOOLS_DIR, "sbom", "check-cpe-coverage.py"))

# A `cpe:2.3:a:vendor:product` prefix (version part intentionally omitted).
CPE_RE = re.compile(r"^cpe:2\.3:[aoh]:[^:]+:[^:]+$")
ISO_DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")


def err(msg):
    print(f"::error::{msg}", file=sys.stderr)


def sbom_repo(name):
    """The GitHub owner/name tools/generate-sbom.py gives a dependency."""
    return (getattr(_gen, "GITHUB_OWNERS", {}).get(name)
            or getattr(_gen, "BCR_GITHUB_OWNERS", {}).get(name))


def check_dep_list(bundled, parse_errors, pins):
    ok = True
    for msg in parse_errors:
        err(f"tools/sbom/check-cpe-coverage.py cannot read the build files: {msg}")
        ok = False
    for name in sorted(bundled - set(pins)):
        err(f"dependency '{name}' is declared and bundled, but "
            f"tools/generate-sbom.py's cpp_dep_pins() does not list it, so "
            f"the CVE scan would not cover it. Add it to the generator.")
        ok = False
    for name in sorted(set(pins) - bundled):
        err(f"cpp_dep_pins() lists '{name}', which the build does not declare "
            f"as a bundled dependency (tools/sbom/check-cpe-coverage.py).")
        ok = False
    return ok


def check_entry(name, meta, pin):
    """Field rules for one cpe-map.yaml entry. Returns True if it passes."""
    ok = True
    cpe = meta.get("cpe")
    rel = meta.get("release_date")
    if not rel or not ISO_DATE_RE.match(rel):
        err(f"dependency '{name}' has missing/invalid release_date "
            f"(got {rel!r}; expected YYYY-MM-DD).")
        ok = False
    if not cpe:
        err(f"dependency '{name}' has no cpe field.")
        ok = False
    elif cpe == "N/A":
        if not meta.get("justification"):
            err(f"dependency '{name}' has cpe: \"N/A\" but NO justification.")
            ok = False
    elif not CPE_RE.match(cpe):
        err(f"dependency '{name}' has malformed cpe {cpe!r}: expected "
            f"`cpe:2.3:a:vendor:product` (no version part) or \"N/A\".")
        ok = False
    else:
        products = _gen.CPE_PRODUCTS.get(name, [])
        if cpe.split(":", 3)[3] not in products:
            err(f"dependency '{name}' has cpe {cpe!r}, which is not one of "
                f"the names tools/generate-sbom.py CPE_PRODUCTS gives it "
                f"({products}): the SBOM and the NVD query must agree.")
            ok = False

    osv_git = meta.get("osv_git")
    osv_none = meta.get("osv_none")
    if osv_git is not None:
        repo = sbom_repo(name)
        if repo and osv_git.rstrip("/").lower() != f"https://github.com/{repo}".lower():
            err(f"dependency '{name}' has osv_git {osv_git!r}, but "
                f"tools/generate-sbom.py names its repository {repo!r}: the "
                f"SBOM and the OSV query must name the same source.")
            ok = False
        if not osv_git.startswith("https://"):
            err(f"dependency '{name}' has osv_git {osv_git!r}: expected the "
                f"https:// URL of the upstream git repository.")
            ok = False
        if osv_ref_for(meta, pin) is None:
            err(f"dependency '{name}': cannot form a git ref for pin {pin!r} "
                f"from osv_ref {meta.get('osv_ref')!r}. Set osv_ref to the "
                f"tag template, or omit it when the pin is a full commit.")
            ok = False
        if osv_none is not None:
            err(f"dependency '{name}' has both osv_git and osv_none.")
            ok = False
    elif cpe == "N/A":
        err(f"dependency '{name}' has cpe: \"N/A\" and no osv_git, so nothing "
            f"scans it. Add osv_git (and osv_ref).")
        ok = False
    elif not osv_none:
        err(f"dependency '{name}' has neither osv_git nor osv_none.")
        ok = False
    feed = meta.get("osv_feed")
    if feed is not None and not feed.startswith("https://"):
        err(f"dependency '{name}' has osv_feed {feed!r}: expected an https:// "
            f"URL of the upstream project's OSV feed.")
        ok = False
    return ok


def _scan_snapshot(deps, snapshot_path, what):
    try:
        cpes, feeds = load_snapshot_doc(snapshot_path)
        osv = load_snapshot_osv(snapshot_path)
    except Exception as exc:  # noqa: BLE001
        err(f"cannot load snapshot {snapshot_path} to check {what} entries "
            f"for staleness: {exc}")
        return None
    results, _ = scan(deps_subset=deps, snapshot=cpes, snapshot_feeds=feeds,
                      snapshot_osv=osv)
    return results


def check_ignores(ignores, pins, cpe_map, snapshot_path):
    """cve-ignore.yaml: annotated dep, pinned_version / fixed_in agree with the
    pin, and every entry still suppresses a finding in the snapshot."""
    ok = True
    candidates = {}
    for (cve, dep), entry in sorted(ignores.items()):
        pin = pins.get(dep)
        if dep not in cpe_map or pin is None:
            err(f"cve-ignore.yaml: {cve} names dep '{dep}', which is not an "
                f"annotated C/C++ dep. Fix the dep name or prune the entry.")
            ok = False
            continue
        pinned = entry.get("pinned_version")
        if pinned and pinned != pin:
            err(f"cve-ignore.yaml: {cve} ({dep}) is INCONSISTENT: it holds only "
                f"for pinned_version {pinned}, but the pin is now {pin}. "
                f"Re-triage the CVE at the new pin and update or prune it.")
            ok = False
            continue
        fixed_in = entry.get("fixed_in")
        if fixed_in:
            fv, pv = parse_version(fixed_in), parse_version(pin)
            if fv is None or pv is None or pv < fv:
                err(f"cve-ignore.yaml: {cve} ({dep}) is INCONSISTENT: fixed_in "
                    f"{fixed_in} is above (or not comparable with) the pinned "
                    f"{pin}, so the entry is not applied.")
                ok = False
                continue
        candidates[(cve, dep)] = entry
    if not candidates:
        return ok
    results = _scan_snapshot({d for _, d in candidates}, snapshot_path, "cve-ignore.yaml")
    if results is None:
        return False
    used = {(cve, r["dep"]) for r in results for cve in r.get("ignores_used", [])}
    errors = {r["dep"]: r["error"] for r in results if r.get("error")}
    skipped = {r["dep"] for r in results if r.get("skipped")}
    for (cve, dep) in sorted(candidates):
        if dep in errors:
            err(f"cve-ignore.yaml: {cve} ({dep}): cannot check for staleness, "
                f"the snapshot scan could not evaluate {dep}: {errors[dep]}")
            ok = False
        elif dep in skipped or (cve, dep) not in used:
            err(f"cve-ignore.yaml: {cve} ({dep}) is STALE: it suppresses no "
                f"finding in the snapshot. Prune it; the justification stays "
                f"in git history, and the scan reports the CVE again if NVD "
                f"re-lists it.")
            ok = False
    return ok


def check_osv_ignores(osv_ignores, pins, cpe_map, snapshot_path):
    """osv-ignore.yaml: dep with osv_git, exact pinned_version, not stale."""
    ok = True
    candidates = {}
    for (oid, dep), entry in sorted(osv_ignores.items()):
        pin = pins.get(dep)
        if pin is None or not (cpe_map.get(dep) or {}).get("osv_git"):
            err(f"osv-ignore.yaml: {oid} names dep '{dep}', which is not an "
                f"annotated C/C++ dep with an osv_git.")
            ok = False
            continue
        if entry.get("pinned_version") != pin:
            err(f"osv-ignore.yaml: {oid} ({dep}) is INCONSISTENT: it holds "
                f"only for pinned_version {entry.get('pinned_version')}, but "
                f"the pin is now {pin}. Re-triage it at the new pin.")
            ok = False
            continue
        candidates[(oid, dep)] = entry
    if not candidates:
        return ok
    results = _scan_snapshot({d for _, d in candidates}, snapshot_path, "osv-ignore.yaml")
    if results is None:
        return False
    used = {(oid, r["dep"]) for r in results for oid in r.get("osv_ignores_used", [])}
    errors = {r["dep"]: r["error"] for r in results if r.get("error")}
    for (oid, dep) in sorted(candidates):
        if dep in errors:
            err(f"osv-ignore.yaml: {oid} ({dep}): cannot check for staleness: "
                f"{errors[dep]}")
            ok = False
        elif (oid, dep) not in used:
            err(f"osv-ignore.yaml: {oid} ({dep}) is STALE: it suppresses no "
                f"record in the snapshot. Prune it.")
            ok = False
    return ok


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--snapshot", default=SNAPSHOT_PATH,
                    help=f"snapshot the staleness checks scan (default: {SNAPSHOT_PATH})")
    args = ap.parse_args()

    declared, parse_errors = coverage.declared_repos(coverage.build_texts(REPO_ROOT))
    bundled = declared - set(coverage.NOT_BUNDLED)
    pins = dict(load_cpp_deps())
    cpe_map = load_cpe_map(CPE_MAP_PATH)

    ok = check_dep_list(bundled, parse_errors, pins)
    for name in sorted(bundled):
        meta = cpe_map.get(name)
        if meta is None:
            err(f"dependency '{name}' (declared in the build) has NO "
                f"cpe-map.yaml entry: a new C/C++ dependency cannot land "
                f"unscanned. Add cpe + release_date (or cpe: \"N/A\" + "
                f"justification) and osv_git or osv_none.")
            ok = False
        elif name in pins and not check_entry(name, meta, pins[name]):
            ok = False
    extra = sorted(set(cpe_map) - bundled)
    if extra:
        err(f"cpe-map.yaml has entries for dependencies that are not bundled "
            f"(stale): {extra}")
        ok = False

    ignores = load_ignores()
    if not check_ignores(ignores, pins, cpe_map, args.snapshot):
        ok = False
    osv_ignores = load_osv_ignores()
    if not check_osv_ignores(osv_ignores, pins, cpe_map, args.snapshot):
        ok = False

    if not ok:
        return 1
    real = sum(1 for n in bundled if cpe_map[n].get("cpe") != "N/A")
    osv = sum(1 for n in bundled if cpe_map[n].get("osv_git"))
    print(f"OK: all {len(bundled)} bundled C/C++ deps annotated ({real} with "
          f"CPE, {len(bundled) - real} N/A + justification; {osv} queried in "
          f"OSV by commit); {len(ignores)} cve-ignore.yaml and "
          f"{len(osv_ignores)} osv-ignore.yaml entries consistent and live.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
