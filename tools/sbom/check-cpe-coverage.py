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

# A call of a repository rule: bazel_dep, http_file, or any rule named
# *_archive / *_repository (http_archive, new_git_repository, ...), and
# maybe(), which calls the rule given as its first argument.
RULE_NAME = r"(?:bazel_dep|http_file|\w*_archive|\w*_repository)"
CALL_RE = re.compile(r"\b(" + RULE_NAME + r"|maybe)\s*\(")
BINDING_RE = re.compile(r"^[ \t]*(\w+)\s*=\s*(?:use_repo_rule|repository_rule)\s*\(", re.M)
LOAD_RE = re.compile(r"\bload\s*\(")
USE_REPO_RE = re.compile(r"\buse_repo\s*\(")


def load_generator():
    spec = importlib.util.spec_from_file_location("generate_sbom", GENERATOR)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def mask(text):
    """Blank out comments and the contents of string literals (quotes kept),
    so offsets still line up with `text` and nothing inside a string or a
    comment is read as code. Handles ' " and triple-quoted strings."""
    out = list(text)
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == "#":
            while i < n and text[i] != "\n":
                out[i] = " "
                i += 1
            continue
        if c in "\"'":
            q = text[i : i + 3] if text[i : i + 3] in ('"""', "'''") else c
            i += len(q)
            while i < n and not text.startswith(q, i):
                if text[i] == "\\":
                    out[i] = " "
                    i += 1
                if i < n and text[i] != "\n":
                    out[i] = " "
                i += 1
            i += len(q)
            continue
        i += 1
    return "".join(out)


def call_span(masked, open_paren):
    """(start, end) of the argument text of the call whose "(" is at
    open_paren, or None when the parentheses do not balance."""
    depth = 0
    for k in range(open_paren, len(masked)):
        if masked[k] in "([{":
            depth += 1
        elif masked[k] in ")]}":
            depth -= 1
            if depth == 0:
                return open_paren + 1, k
    return None


def top_level_kwargs(text, masked, start, end):
    """{keyword: value text} of the call arguments in [start, end)."""
    kwargs = {}
    depth = 0
    arg_start = start
    for k in range(start, end + 1):
        ch = masked[k] if k < end else ","
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        elif ch == "," and depth == 0:
            m = re.match(r"\s*(\w+)\s*=(?!=)", masked[arg_start:k])
            if m:
                kwargs[m.group(1)] = text[arg_start + m.end() : k].strip()
            arg_start = k + 1
    return kwargs


def string_literal(value):
    """The string a value text holds, or None when it is not one literal."""
    m = re.fullmatch(r"(\"|')([^\"'\\]*)\1", value)
    return m.group(2) if m else None


def declared_repos(texts):
    """(names, errors): every external repository the given build files
    declare, and every construct the parser could not read. The parser fails
    closed: a rule call whose name it cannot read is an error, not a skip."""
    names = set()
    errors = []
    for idx, text in enumerate(texts):
        masked = mask(text)
        where = f"build file {idx}"
        for m in CALL_RE.finditer(masked):
            line_start = masked.rfind("\n", 0, m.start()) + 1
            if re.match(r"\s*def\s", masked[line_start : m.start()] + " "):
                continue  # a function definition, not a call
            span = call_span(masked, m.end() - 1)
            line = text.count("\n", 0, m.start()) + 1
            if span is None:
                errors.append(f"{where}:{line}: unbalanced {m.group(1)}(")
                continue
            kwargs = top_level_kwargs(text, masked, *span)
            if "name" not in kwargs:
                errors.append(f"{where}:{line}: {m.group(1)}() with no name = argument")
                continue
            value = string_literal(kwargs["name"])
            if value is None:
                errors.append(
                    f"{where}:{line}: {m.group(1)}() name is not a string literal "
                    f"({kwargs['name']}); the check cannot tell what it declares"
                )
                continue
            names.add(value)
        for m in BINDING_RE.finditer(masked):
            if not re.fullmatch(RULE_NAME, m.group(1)):
                line = text.count("\n", 0, m.start()) + 1
                errors.append(
                    f"{where}:{line}: repository rule bound to '{m.group(1)}'; "
                    "name it *_archive or *_repository so its calls are checked"
                )
        for m in LOAD_RE.finditer(masked):
            span = call_span(masked, m.end() - 1)
            if span is None:
                continue
            for key, value in top_level_kwargs(text, masked, *span).items():
                target = string_literal(value) or ""
                if re.fullmatch(RULE_NAME + "|maybe", target) and key != target:
                    line = text.count("\n", 0, m.start()) + 1
                    errors.append(
                        f"{where}:{line}: load() renames {target} to '{key}'; "
                        "its calls would not be checked"
                    )
        for m in USE_REPO_RE.finditer(masked):
            span = call_span(masked, m.end() - 1)
            if span is None:
                continue
            # use_repo(ext, "a", "b", alias = "c"): the string arguments.
            for dq, sq in re.findall(r'"([^"]*)"|\'([^\']*)\'', text[span[0] : span[1]]):
                names.add(dq or sq)
    return names, errors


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


def check(doc, decl, exempt, not_bundled=NOT_BUNDLED):
    """decl is declared_repos()'s (names, parse errors)."""
    declared, parse_errors = decl
    errors = list(parse_errors)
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
    decl = declared_repos(texts)
    declared = decl[0]
    if check(doc, decl, exempt):
        failures.append("the committed SBOM does not pass, so the self-test cannot run")

    def expect_fail(label, d=doc, decl=decl, e=exempt, nb=NOT_BUNDLED):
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
    if "fake_commented" in declared_repos(texts + ['# http_archive(name = "fake_commented")\n'])[0]:
        failures.append("a commented-out http_archive was counted as declared")
    if "fake_in_string" in declared_repos(
        texts + ['x = ["bazel_dep(name = \\"fake_in_string\\")"]\n']
    )[0]:
        failures.append("a bazel_dep( inside a string literal was counted as declared")

    # Forms the parser must read (the fake name is then missing from the SBOM).
    for label, snippet, fake in (
        ("name not the first argument",
         'http_archive(\n    urls = ["x"],\n    name = "fake_late",\n)\n', "fake_late"),
        ("a single-quoted name", "bazel_dep(name = 'fake_sq', version = '1')\n", "fake_sq"),
        ("maybe(http_archive, name = ...)",
         'maybe(\n    http_archive,\n    name = "fake_maybe",\n    urls = ["x"],\n)\n',
         "fake_maybe"),
    ):
        d = declared_repos(texts + [snippet])
        if fake not in d[0]:
            failures.append(f"parser did not read the name: {label}")
        expect_fail(f"a new repository declared with {label}", decl=d)

    # Forms the parser cannot read must fail loudly, not be skipped.
    for label, snippet in (
        ("name = VARIABLE", 'http_archive(name = LIB_NAME, urls = ["x"])\n'),
        ("a rule call with no name", 'http_archive(urls = ["x"])\n'),
        ("maybe() with name = VARIABLE", "maybe(http_archive, name = LIB_NAME)\n"),
        ("a repository rule bound to another name",
         'fetch = use_repo_rule("@bazel_tools//tools/build_defs/repo:http.bzl", "http_archive")\n'),
        ("a load() that renames http_archive",
         'load("@bazel_tools//tools/build_defs/repo:http.bzl", fetch = "http_archive")\n'),
        ("unbalanced parentheses", 'http_archive(name = "fake_open",\n'),
    ):
        d = declared_repos(texts + [snippet])
        if not d[1]:
            failures.append(f"parser did not report: {label}")
        expect_fail(f"a build file with {label}", decl=d)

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

    decl = declared_repos(texts)
    declared = decl[0]
    errors = check(doc, decl, exempt)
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
