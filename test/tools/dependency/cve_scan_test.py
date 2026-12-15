#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
"""Tests for the bundled C/C++ CVE matcher as this repository uses it.

The matcher itself (tools/dependency/cve_scan.py) is shared byte for byte with
mod_pagespeed, where its unit tests live; these tests cover this repository's
data and the negative controls that prove the gate can fail:

  * the committed tree: validate-deps passes and the offline snapshot scan
    reports no finding;
  * brotli at 1.1.0 reports CVE-2026-111497 (NVD's affected range includes
    1.1.0) and fails --fail-on;
  * the OSV-by-commit source reports records for a commit it has them for;
  * a pin bump without a snapshot rebuild fails closed;
  * removing an ignore entry brings its finding back.

Run: python3 test/tools/dependency/cve_scan_test.py
"""

import contextlib
import importlib.util
import io
import json
import os
import subprocess
import sys
import unittest
from unittest import mock

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
DEP_DIR = os.path.join(REPO_ROOT, "tools", "dependency")
sys.path.insert(0, DEP_DIR)

import cve_scan  # noqa: E402

SNAPSHOT = os.path.join(DEP_DIR, "nvd-snapshot.json")
OSV_LIBPNG = os.path.join(os.path.dirname(__file__), "testdata",
                          "osv-libpng-1.6.43.json")
LIBPNG_1_6_43_COMMIT = "ed217e3e601d8e462f7fd1e04bed43ac42212429"


def run_tool(*args):
    return subprocess.run([sys.executable, *args], cwd=REPO_ROOT,
                          capture_output=True, text=True)


def scan_with(deps, cpe_map=None, ignores=None, snapshot_osv=None):
    """Run the offline scan on the committed snapshot with `deps` as the pins."""
    snapshot = cve_scan.load_snapshot(SNAPSHOT)
    if snapshot_osv is None:
        snapshot_osv = cve_scan.load_snapshot_osv(SNAPSHOT)
    patches = [mock.patch.object(cve_scan, "load_cpp_deps", lambda: list(deps))]
    if cpe_map is not None:
        patches.append(mock.patch.object(cve_scan, "load_cpe_map",
                                         lambda *a, **k: cpe_map))
    if ignores is not None:
        patches.append(mock.patch.object(cve_scan, "load_ignores",
                                         lambda *a, **k: ignores))
    with contextlib.ExitStack() as stack:
        for p in patches:
            stack.enter_context(p)
        results, _ = cve_scan.scan(snapshot=snapshot, snapshot_osv=snapshot_osv)
    return {r["dep"]: r for r in results}


def main_with(deps):
    """cve_scan.main() on the committed snapshot with --fail-on medium."""
    argv = ["cve_scan.py", "--snapshot", SNAPSHOT, "--severity", "medium",
            "--fail-on", "medium"]
    out = io.StringIO()
    with mock.patch.object(sys, "argv", argv), \
            mock.patch.object(cve_scan, "load_cpp_deps", lambda: list(deps)), \
            contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
        rc = cve_scan.main()
    return rc, out.getvalue()


class CommittedTreeTest(unittest.TestCase):

    def test_validate_deps_passes(self):
        p = run_tool("tools/dependency/validate-deps.py")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)

    def test_snapshot_scan_is_clean(self):
        results = scan_with(cve_scan.load_cpp_deps())
        self.assertEqual({d: r["error"] for d, r in results.items()
                          if r.get("error")}, {})
        self.assertEqual({d: [f["cve"] for f in r["findings"]]
                          for d, r in results.items() if r["findings"]}, {})

    def test_engine_pin(self):
        p = run_tool("tools/dependency/check-engine-pin.py", "--self-test")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)

    def test_product_hooks(self):
        self.assertEqual(cve_scan.PRODUCT, "pagespeed-optimizer")
        self.assertEqual(cve_scan.USER_AGENT, "pagespeed-optimizer-cve-scan")
        self.assertEqual(cve_scan.load_cpp_deps(), cve_scan._gen.cpp_dep_pins())


class NegativeControlTest(unittest.TestCase):

    def test_brotli_1_1_0_reports_the_cve(self):
        cpe_map = cve_scan.load_cpe_map()
        # brotli 1.1.0's release date; no OSV source, so only the NVD range
        # logic decides.
        cpe_map["brotli"] = {"cpe": "cpe:2.3:a:google:brotli",
                             "release_date": "2023-08-31"}
        r = scan_with([("brotli", "1.1.0")], cpe_map=cpe_map)["brotli"]
        self.assertNotIn("error", r)
        self.assertIn("CVE-2026-111497", [f["cve"] for f in r["findings"]])
        self.assertNotIn("CVE-2026-111497",
                         [f["cve"] for f in r.get("outside_nvd_range", [])])
        # ...and at the current pin the same record is outside the range.
        cur = scan_with([("brotli", "1.2.1")])["brotli"]
        self.assertEqual(cur["findings"], [])
        self.assertIn("CVE-2026-111497",
                      [f["cve"] for f in cur["outside_nvd_range"]])

    def test_brotli_1_1_0_fails_the_gate(self):
        cpe_map = cve_scan.load_cpe_map()
        cpe_map["brotli"] = {"cpe": "cpe:2.3:a:google:brotli",
                             "release_date": "2023-08-31"}
        with mock.patch.object(cve_scan, "load_cpe_map", lambda *a, **k: cpe_map):
            rc, out = main_with([("brotli", "1.1.0")])
        self.assertNotEqual(rc, 0, out)
        self.assertIn("CVE-2026-111497", out)

    def test_osv_source_reports_records(self):
        with open(OSV_LIBPNG) as f:
            records = json.load(f)
        cpe_map = cve_scan.load_cpe_map()
        cpe_map["libpng"] = dict(cpe_map["libpng"], release_date="2024-02-23")
        osv = {"pins": {"libpng": {
                   "pin": "1.6.43", "ref": "v1.6.43",
                   "repo": cpe_map["libpng"]["osv_git"],
                   "commit": LIBPNG_1_6_43_COMMIT}},
               "commits": {LIBPNG_1_6_43_COMMIT: records}}
        r = scan_with([("libpng", "1.6.43")], cpe_map=cpe_map,
                      snapshot_osv=osv)["libpng"]
        self.assertNotIn("error", r)
        self.assertEqual(r["osv_records"], len(records))
        self.assertTrue(r["findings"])
        # Every OSV record is reported, by the OSV source or deduped against
        # the same CVE from NVD.
        reported = {f["cve"] for f in r["findings"]}
        for rec in records:
            self.assertIn(rec["id"], reported | set(r["osv_deduped"]))

    def test_pin_bump_without_rebuild_fails_closed(self):
        r = scan_with([("brotli", "1.2.2")])["brotli"]
        self.assertIn("the pin or its osv_git/osv_ref changed", r["error"])
        rc, out = main_with([("brotli", "1.2.2")])
        self.assertNotEqual(rc, 0, out)
        self.assertIn("fail-closed", out)

    def test_removing_an_ignore_entry_reports_the_finding(self):
        ignores = cve_scan.load_ignores()
        self.assertIn(("CVE-2023-2804", "libjpeg_turbo"), ignores)
        del ignores[("CVE-2023-2804", "libjpeg_turbo")]
        r = scan_with([("libjpeg_turbo", "2.1.5.1")],
                      ignores=ignores)["libjpeg_turbo"]
        self.assertEqual([f["cve"] for f in r["findings"]], ["CVE-2023-2804"])


if __name__ == "__main__":
    unittest.main()
