#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
"""Check that the SBOM's vulnerability scan can see every bundled C/C++ library.

grype and osv-scanner find a C/C++ library in an SPDX SBOM only through a
cpe23Type reference (matched against NVD) or a purl of an ecosystem with an
advisory feed. A pkg:github purl matches nothing, so a library with only that
is invisible to the scan: its advisories are never reported.

The check reads the C/C++ dependencies tools/generate-sbom.py takes from
MODULE.bazel, plus Cyclone, and fails when:

  * one of them is missing from the SBOM;
  * one of them has neither a cpe23Type reference nor a matchable purl, and
    is not listed in CPE_EXEMPT (tools/generate-sbom.py) with a reason;
  * a CPE_EXEMPT entry names a library that is not bundled, has an empty
    reason, or names a library that does have a CPE (a stale exemption).

Usage:
    tools/sbom/check-cpe-coverage.py               # check the committed SBOM
    tools/sbom/check-cpe-coverage.py --sbom FILE   # check another copy
    tools/sbom/check-cpe-coverage.py --self-test   # prove it fails on broken copies
"""

import argparse
import copy
import importlib.util
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GENERATOR = os.path.join(os.path.dirname(HERE), "generate-sbom.py")

# purl types with an advisory feed grype or OSV matches C/C++ code against.
# pkg:github and pkg:generic are deliberately absent.
MATCHABLE_PURL_TYPES = ("pkg:conan/", "pkg:deb/", "pkg:rpm/", "pkg:apk/")


def load_generator():
    spec = importlib.util.spec_from_file_location("generate_sbom", GENERATOR)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def refs(pkg, ref_type):
    return [
        r["referenceLocator"]
        for r in pkg.get("externalRefs", [])
        if r.get("referenceType") == ref_type
    ]


def check(doc, bundled, exempt):
    errors = []
    by_name = {p["name"]: p for p in doc.get("packages", [])}
    for name in sorted(bundled):
        pkg = by_name.get(name)
        if pkg is None:
            errors.append(f"{name}: bundled C/C++ library missing from the SBOM")
            continue
        cpes = refs(pkg, "cpe23Type")
        purls = [p for p in refs(pkg, "purl") if p.startswith(MATCHABLE_PURL_TYPES)]
        if cpes or purls:
            if name in exempt:
                errors.append(
                    f"{name}: has a CPE or matchable purl; drop its CPE_EXEMPT entry"
                )
            continue
        if name not in exempt:
            errors.append(
                f"{name}: no cpe23Type reference and no matchable purl, so the "
                "vulnerability scan cannot see it; add it to CPE_PRODUCTS (the "
                "NVD vendor:product) or CPE_EXEMPT (with the reason) in "
                "tools/generate-sbom.py"
            )
    for name, reason in sorted(exempt.items()):
        if name not in bundled:
            errors.append(f"{name}: CPE_EXEMPT entry for a library that is not bundled")
        if not str(reason).strip():
            errors.append(f"{name}: CPE_EXEMPT entry has no reason")
    return errors


def self_test(doc, bundled, exempt):
    failures = []
    if check(doc, bundled, exempt):
        failures.append("the committed SBOM does not pass, so the self-test cannot run")

    def expect_fail(label, d=doc, b=bundled, e=exempt):
        if not check(d, b, e):
            failures.append(f"passed when it should fail: {label}")

    victim = next(n for n in sorted(bundled) if n not in exempt)
    no_cpe = copy.deepcopy(doc)
    for p in no_cpe["packages"]:
        if p["name"] == victim:
            p["externalRefs"] = [
                r for r in p["externalRefs"] if r["referenceType"] != "cpe23Type"
            ]
    expect_fail(f"{victim} without its CPE", d=no_cpe)

    github_only = copy.deepcopy(no_cpe)
    for p in github_only["packages"]:
        if p["name"] == victim:
            p["externalRefs"] = [
                {
                    "referenceCategory": "PACKAGE-MANAGER",
                    "referenceType": "purl",
                    "referenceLocator": f"pkg:github/x/{victim}@1",
                }
            ]
    expect_fail(f"{victim} with only a pkg:github purl", d=github_only)

    dropped = copy.deepcopy(doc)
    dropped["packages"] = [p for p in dropped["packages"] if p["name"] != victim]
    expect_fail(f"{victim} missing from the SBOM", d=dropped)

    expect_fail("an exemption for a library that has a CPE", e={**exempt, victim: "x"})
    expect_fail("an exemption for a library that is not bundled", e={**exempt, "nope": "x"})
    if exempt:
        some = sorted(exempt)[0]
        expect_fail("an exemption with no reason", e={**exempt, some: " "})
    return failures


def main():
    gen = load_generator()
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--sbom", default=gen.SBOM_PATH)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()

    with open(args.sbom) as f:
        doc = json.load(f)
    bundled = {d["name"] for d in gen.parse_module_bazel()} | {"cyclone"}
    exempt = dict(gen.CPE_EXEMPT)

    if args.self_test:
        failures = self_test(doc, bundled, exempt)
        for msg in failures:
            print(f"SELF-TEST FAIL: {msg}", file=sys.stderr)
        if failures:
            sys.exit(1)
        print("check-cpe-coverage self-test: OK")
        return

    errors = check(doc, bundled, exempt)
    for msg in errors:
        print(f"ERROR: {msg}", file=sys.stderr)
    if errors:
        sys.exit(1)
    with_cpe = sum(
        1
        for p in doc["packages"]
        if p["name"] in bundled and refs(p, "cpe23Type")
    )
    print(
        f"check-cpe-coverage: {len(bundled)} bundled C/C++ libraries, "
        f"{with_cpe} with a CPE, {len(exempt)} exempted"
    )


if __name__ == "__main__":
    main()
