#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
"""Check that the SBOM's vulnerability scan can see every bundled C/C++ library.

grype and osv-scanner find a C/C++ library in an SPDX SBOM only through a
cpe23Type reference (matched against NVD) or a purl of an ecosystem with an
advisory feed. A pkg:github purl matches nothing, so a library with only that
is invisible to the scan: its advisories are never reported.

The check enumerates every external repository the build declares, straight
from MODULE.bazel and bazel/*.bzl (comments removed): each bazel_dep, each
call of a repository rule (http_archive, new_git_repository, any
*_archive / *_repository rule, http_file) and each repository a use_repo()
imports from a module extension. It fails when:

  * a declared repository is neither a package in the SBOM nor listed in
    NOT_BUNDLED below (with the reason it is not a bundled C/C++ library);
  * a bundled library has neither a well-formed cpe23Type reference nor a
    matchable purl, and is not listed in CPE_EXEMPT (tools/generate-sbom.py)
    with a reason;
  * a cpe23Type reference of a bundled library is malformed: it must read
    cpe:2.3:a:<vendor>:<product>:<version>:*:*:*:*:*:*:* with <version> equal
    to the package's versionInfo;
  * a CPE_EXEMPT or NOT_BUNDLED entry is stale (names nothing declared, or a
    library that does have a CPE) or has an empty reason.

Usage:
    tools/sbom/check-cpe-coverage.py               # check the committed SBOM
    tools/sbom/check-cpe-coverage.py --sbom FILE   # check another copy
    tools/sbom/check-cpe-coverage.py --self-test   # prove it fails on broken copies
"""

import argparse
import copy
import glob
import importlib.util
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(os.path.dirname(HERE))
GENERATOR = os.path.join(REPO_ROOT, "tools", "generate-sbom.py")

# purl types with an advisory feed grype or OSV matches C/C++ code against.
# pkg:github and pkg:generic are deliberately absent.
MATCHABLE_PURL_TYPES = ("pkg:conan/", "pkg:deb/", "pkg:rpm/", "pkg:apk/")

# Declared repositories that are not bundled C/C++ libraries, each with the
# reason. Anything declared and not listed here must be in the SBOM.
NOT_BUNDLED = {
    "rules_cc": "Bazel rule set for C/C++ builds; ships no code",
    "platforms": "Bazel platform constraint definitions; ships no code",
    "rules_rust": "Bazel rule set for Rust builds; ships no code",
    "bazel_skylib": "Starlark helper library for BUILD files; ships no code",
    "googletest": "test-only framework; linked into tests, never shipped",
    "hedron_compile_commands": "dev-only compile_commands.json generator",
    "rust_toolchains": "Rust compiler toolchain; its standard library is listed in THIRD-PARTY-NOTICES",
    "crates": "Rust crates from lib/image/vtracer_ffi/Cargo.lock; in the SBOM as pkg:cargo packages",
    "nginx": "headers of the host nginx the dynamic module builds against; nginx is not bundled",
}

DECL_RE = re.compile(
    r'\b(bazel_dep|http_file|\w*_archive|\w*_repository)\(\s*name\s*=\s*"([^"]+)"'
)
USE_REPO_RE = re.compile(r"\buse_repo\(([^)]*)\)")


def load_generator():
    spec = importlib.util.spec_from_file_location("generate_sbom", GENERATOR)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def strip_comments(text):
    """Remove Starlark # comments, leaving # inside string literals alone."""
    out = []
    for line in text.splitlines():
        quote = None
        i = 0
        while i < len(line):
            c = line[i]
            if quote:
                if c == "\\":
                    i += 1
                elif c == quote:
                    quote = None
            elif c in "\"'":
                quote = c
            elif c == "#":
                line = line[:i]
                break
            i += 1
        out.append(line)
    return "\n".join(out)


def declared_repos(texts):
    """Names of every external repository the given build files declare."""
    names = set()
    for text in texts:
        text = strip_comments(text)
        names.update(m.group(2) for m in DECL_RE.finditer(text))
        for m in USE_REPO_RE.finditer(text):
            # use_repo(ext, "a", "b", alias = "c"): the quoted names after the
            # extension argument.
            names.update(re.findall(r'"([^"]+)"', m.group(1)))
    return names


def build_texts(root):
    paths = [os.path.join(root, "MODULE.bazel")]
    paths += sorted(glob.glob(os.path.join(root, "bazel", "*.bzl")))
    texts = []
    for p in paths:
        with open(p) as f:
            texts.append(f.read())
    return texts


def refs(pkg, ref_type):
    return [
        r.get("referenceLocator", "")
        for r in pkg.get("externalRefs", [])
        if r.get("referenceType") == ref_type
    ]


def cpe_ok(cpe, version):
    pattern = (
        r"cpe:2\.3:a:[^:]+:[^:]+:" + re.escape(version) + r":\*(:\*){6}"
    )
    return re.fullmatch(pattern, cpe or "") is not None


def check(doc, declared, exempt, not_bundled=NOT_BUNDLED):
    errors = []
    by_name = {p["name"]: p for p in doc.get("packages", [])}
    bundled = declared - set(not_bundled)
    for name in sorted(bundled):
        pkg = by_name.get(name)
        if pkg is None:
            errors.append(
                f"{name}: declared in the build but not in the SBOM; add it to "
                "tools/generate-sbom.py (LICENSE_MAP) or, if it is not a bundled "
                "C/C++ library, to NOT_BUNDLED in tools/sbom/check-cpe-coverage.py"
            )
            continue
        version = pkg.get("versionInfo", "")
        cpes = refs(pkg, "cpe23Type")
        bad = [c for c in cpes if not cpe_ok(c, version)]
        for c in bad:
            errors.append(
                f"{name}: malformed cpe23Type {c!r}; expected "
                f"cpe:2.3:a:<vendor>:<product>:{version}:*:*:*:*:*:*:*"
            )
        good_cpes = [c for c in cpes if cpe_ok(c, version)]
        purls = [p for p in refs(pkg, "purl") if p.startswith(MATCHABLE_PURL_TYPES)]
        if good_cpes or purls:
            if name in exempt:
                errors.append(
                    f"{name}: has a CPE or matchable purl; drop its CPE_EXEMPT entry"
                )
            continue
        if name not in exempt and not bad:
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
    for name, reason in sorted(not_bundled.items()):
        if name not in declared:
            errors.append(f"{name}: NOT_BUNDLED entry for a repository the build does not declare")
        if not str(reason).strip():
            errors.append(f"{name}: NOT_BUNDLED entry has no reason")
    return errors


def self_test(doc, texts, exempt):
    failures = []
    declared = declared_repos(texts)
    if check(doc, declared, exempt):
        failures.append("the committed SBOM does not pass, so the self-test cannot run")

    def expect_fail(label, d=doc, decl=declared, e=exempt, nb=NOT_BUNDLED):
        if not check(d, decl, e, nb):
            failures.append(f"passed when it should fail: {label}")

    def with_refs(name, new_refs):
        d = copy.deepcopy(doc)
        for p in d["packages"]:
            if p["name"] == name:
                p["externalRefs"] = new_refs
        return d

    def cpe_ref(locator):
        return {
            "referenceCategory": "SECURITY",
            "referenceType": "cpe23Type",
            "referenceLocator": locator,
        }

    victim = "brotli"
    if victim not in declared or victim in exempt:
        failures.append(f"self-test needs a bundled library with a CPE ({victim})")
        return failures
    version = next(p["versionInfo"] for p in doc["packages"] if p["name"] == victim)
    github = {
        "referenceCategory": "PACKAGE-MANAGER",
        "referenceType": "purl",
        "referenceLocator": f"pkg:github/google/{victim}@{version}",
    }

    expect_fail(f"{victim} without its CPE", d=with_refs(victim, [github]))
    expect_fail(f"{victim} with no references at all", d=with_refs(victim, []))
    for label, bad in (
        ("CPE 'x'", "x"),
        ("empty CPE", ""),
        ("truncated CPE", f"cpe:2.3:a:google:{victim}"),
        ("wrong-version CPE", f"cpe:2.3:a:google:{victim}:0.0.1:*:*:*:*:*:*:*"),
        ("CPE with a field too few", f"cpe:2.3:a:google:{victim}:{version}:*:*:*:*:*:*"),
        ("CPE for an OS part", f"cpe:2.3:o:google:{victim}:{version}:*:*:*:*:*:*:*"),
    ):
        expect_fail(f"{victim} with {label}", d=with_refs(victim, [github, cpe_ref(bad)]))

    dropped = copy.deepcopy(doc)
    dropped["packages"] = [p for p in dropped["packages"] if p["name"] != victim]
    expect_fail(f"{victim} missing from the SBOM", d=dropped)

    fake_archive = texts + [
        'http_archive(\n    name = "fakelib",\n    urls = ["https://example.com/f.tgz"],\n)\n'
    ]
    expect_fail("a new http_archive not in the SBOM", decl=declared_repos(fake_archive))
    fake_dep = texts + ['bazel_dep(name = "fake_cc_dep", version = "1.0")\n']
    expect_fail("a new bazel_dep not in the SBOM", decl=declared_repos(fake_dep))
    fake_repo = texts + ['new_git_repository(name = "fakegit", remote = "x")\n']
    expect_fail("a new new_git_repository not in the SBOM", decl=declared_repos(fake_repo))
    if "fake_commented" in declared_repos(texts + ['# http_archive(name = "fake_commented")\n']):
        failures.append("a commented-out http_archive was counted as declared")

    expect_fail("an exemption for a library that has a CPE", e={**exempt, victim: "x"})
    expect_fail("an exemption for a library that is not bundled", e={**exempt, "nope": "x"})
    if exempt:
        some = sorted(exempt)[0]
        expect_fail("an exemption with no reason", e={**exempt, some: " "})
    expect_fail("a NOT_BUNDLED entry for an undeclared repository", nb={**NOT_BUNDLED, "nope": "x"})
    expect_fail("a NOT_BUNDLED entry with no reason", nb={**NOT_BUNDLED, "rules_cc": ""})
    return failures


def main():
    gen = load_generator()
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--sbom", default=gen.SBOM_PATH)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()

    with open(args.sbom) as f:
        doc = json.load(f)
    texts = build_texts(REPO_ROOT)
    exempt = dict(gen.CPE_EXEMPT)

    if args.self_test:
        failures = self_test(doc, texts, exempt)
        for msg in failures:
            print(f"SELF-TEST FAIL: {msg}", file=sys.stderr)
        if failures:
            sys.exit(1)
        print("check-cpe-coverage self-test: OK")
        return

    declared = declared_repos(texts)
    errors = check(doc, declared, exempt)
    for msg in errors:
        print(f"ERROR: {msg}", file=sys.stderr)
    if errors:
        sys.exit(1)
    bundled = declared - set(NOT_BUNDLED)
    with_cpe = sum(
        1 for p in doc["packages"] if p["name"] in bundled and refs(p, "cpe23Type")
    )
    print(
        f"check-cpe-coverage: {len(declared)} declared repositories, "
        f"{len(NOT_BUNDLED)} not bundled, {len(bundled)} bundled C/C++ libraries "
        f"({with_cpe} with a CPE, {len(exempt)} exempted)"
    )


if __name__ == "__main__":
    main()
