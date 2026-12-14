#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
"""Check that the SBOM's vulnerability scan can see every bundled C/C++ library.

grype and osv-scanner find a C/C++ library in an SPDX SBOM only through a
cpe23Type reference (matched against NVD) or a purl of an ecosystem with an
advisory feed. A pkg:github purl matches nothing, so a library with only that
is invisible to the scan: its advisories are never reported.

The check enumerates every external repository the build declares, straight
from every tracked MODULE.bazel and .bzl file (comments and strings masked):
each bazel_dep, each call of a repository rule (http_archive,
new_git_repository, any *_archive / *_repository rule, http_file, http_jar,
with or without native. or maybe()) and each repository a use_repo()
imports from a module extension. The parser fails closed (see
declared_repos()): a rule used other than as a named call (an alias, a
tuple, a comprehension), **kwargs, a renamed load(), an external load() or
an unknown name-taking call in a file the module extension loads, an
unacknowledged MODULE.bazel extension, repository rule, include or override,
an override fetching from an unacknowledged source, and an unacknowledged
repository-rule download/execute are all errors. So is an unacknowledged
--registry, --override_repository, --override_module, --vendor_dir or
--distdir flag in a tracked .bazelrc. It fails when:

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
import subprocess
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
# maybe(), which calls the rule given as its first argument. A native. prefix
# is read too.
RULE_NAME = r"(?:bazel_dep|http_file|http_jar|\w*_archive|\w*_repository)"
CALL_RE = re.compile(r"(?<![\w.])(?:native\.)?(" + RULE_NAME + r"|maybe)\s*\(")
TOKEN_RE = re.compile(r"(?<![\w.])(?:native\.)?(" + RULE_NAME + r")\b")
BINDING_RE = re.compile(r"^[ \t]*(\w+)\s*=\s*(?:use_repo_rule|repository_rule)\s*\(", re.M)
LOAD_RE = re.compile(r"\bload\s*\(")
USE_REPO_RE = re.compile(r"\buse_repo\s*\(")
ANY_CALL_RE = re.compile(r"(?<![\w.])([A-Za-z_][\w.]*)\s*\(")
# The only load() from another repository allowed in a file the module
# extension loads: Bazel's own repository rules.
BAZEL_TOOLS_REPO_RULES = "@bazel_tools//tools/build_defs/repo:"

# Top-level MODULE.bazel statements that change where code comes from. Each
# must be acknowledged here, with the reason, so a new extension, repository
# rule, include or override fails this check until someone looks at what it
# brings in. Keys: "use_extension <file> <name>", "use_repo_rule <file>
# <rule>", "include <label>", "<kind>_override <module>".
MODULE_ACKNOWLEDGED = {
    "use_extension @rules_rust//rust:extensions.bzl rust":
        "the Rust toolchain; its standard library is listed in THIRD-PARTY-NOTICES",
    "use_extension @rules_rust//crate_universe:extensions.bzl crate":
        "Rust crates from lib/image/vtracer_ffi/Cargo.lock; in the SBOM as pkg:cargo packages",
    "use_extension //bazel:extensions.bzl nginx":
        "our own extension; the files it loads are parsed by this check",
    "use_repo_rule @bazel_tools//tools/build_defs/repo:http.bzl http_archive":
        "Bazel's own http_archive; its calls are parsed by this check",
    "use_repo_rule @bazel_tools//tools/build_defs/repo:git.bzl new_git_repository":
        "Bazel's own new_git_repository; its calls are parsed by this check",
    "git_override hedron_compile_commands":
        "dev-only compile_commands.json generator, pinned to a commit; ships no code",
}
# Top-level MODULE.bazel calls that declare nothing by themselves.
MODULE_PLAIN_CALLS = {"module", "bazel_dep", "use_repo", "override_repo",
                      "register_toolchains", "register_execution_platforms"}
OVERRIDE_RE = re.compile(r"\w+_override")
# Override arguments that change where a module's source comes from, and the
# acknowledged source of each override that has them: the remote it must
# fetch from, at a full commit. A different remote, or a tag or branch, fails.
OVERRIDE_SOURCE_KWARGS = ("url", "urls", "remote", "commit", "tag", "branch",
                          "registry", "strip_prefix")
OVERRIDE_REMOTES = {
    "git_override hedron_compile_commands":
        "https://github.com/hedronvision/bazel-compile-commands-extractor.git",
}

# Repository-rule context calls that fetch or run something, in a scanned .bzl
# file. Each must be acknowledged here with the reason: "<path> <method>
# <first word>" (the first word is the first string of the command list for
# execute, else empty).
CTX_FETCH_RE = re.compile(r"\.(download|download_and_extract|execute|extract)\s*\(")
CTX_ACKNOWLEDGED = {
    "bazel/nginx.bzl execute test":
        "test -d probes of the local nginx source tree; fetches nothing",
}

# Bazel flags in a tracked .bazelrc that change where sources come from. Each
# "<command[:config]> --<flag>=<value>" must be acknowledged with the reason.
BAZELRC_SOURCE_FLAGS = ("registry", "override_repository", "override_module",
                        "vendor_dir", "distdir")
BAZELRC_ACKNOWLEDGED = {
    "build:ci-asan --vendor_dir=vendor": "the vendored copy of the same pinned repositories",
    "build:ci-tsan --vendor_dir=vendor": "the vendored copy of the same pinned repositories",
    "build:ci-build --vendor_dir=vendor": "the vendored copy of the same pinned repositories",
}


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


def _literal_args(text, masked, span):
    """The positional string-literal arguments of a call, in order (None for
    a positional argument that is not one literal)."""
    out, depth, arg_start = [], 0, span[0]
    for k in range(span[0], span[1] + 1):
        ch = masked[k] if k < span[1] else ","
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        elif ch == "," and depth == 0:
            arg = text[arg_start:k].strip()
            if arg and not re.match(r"\w+\s*=(?!=)", arg):
                out.append(string_literal(arg))
            arg_start = k + 1
    return out


def _line(text, pos):
    return text.count("\n", 0, pos) + 1


def _load_closure(texts, roots):
    """The .bzl files reachable through load() from `roots` (paths)."""
    seen, todo = set(), [r for r in roots if r in texts]
    while todo:
        path = todo.pop()
        if path in seen:
            continue
        seen.add(path)
        text, masked = texts[path], mask(texts[path])
        for m in LOAD_RE.finditer(masked):  # real load() calls, not comments
            label = re.match(r'\s*"(//|:)([^"]+)"', text[m.end():])
            if not label:
                continue
            if label.group(1) == "//":
                pkg, _, f = label.group(2).partition(":")
                target = os.path.join(pkg, f)
            else:
                target = os.path.join(os.path.dirname(path), label.group(2))
            target = os.path.normpath(target)
            if target in texts and target not in seen:
                todo.append(target)
    return seen


def _module_statements(text, masked, errors):
    """Check every top-level MODULE.bazel statement against the allow-list,
    and every override that changes a module's source against its
    acknowledged remote. Returns the acknowledgement keys seen."""
    acks, bound_ext, pos = set(), set(), 0
    for m in re.finditer(r"(?m)^(?=\S)", masked):
        if m.start() < pos:
            continue
        where = f"MODULE.bazel:{_line(text, m.start())}"
        stmt = re.match(r"(?:(\w+)\s*=\s*)?([\w.]+)\s*\(", masked[m.start():])
        if not stmt:
            errors.append(f"{where}: unrecognised top-level statement "
                          f"{text[m.start():m.start() + 40]!r}")
            pos = masked.find("\n", m.start()) + 1 or len(masked)
            continue
        target, func = stmt.group(1), stmt.group(2)
        span = call_span(masked, m.start() + stmt.end() - 1)
        if span is None:
            errors.append(f"{where}: unbalanced {func}(")
            return acks
        pos = span[1] + 1
        args = _literal_args(text, masked, span)
        kwargs = top_level_kwargs(text, masked, *span)
        key = None
        if func in ("use_extension", "use_repo_rule"):
            if not target or len(args) < 2 or None in args[:2]:
                errors.append(f"{where}: {func}() must be assigned and name its "
                              "file and symbol as string literals")
                continue
            key = f"{func} {args[0]} {args[1]}"
            if func == "use_extension":
                bound_ext.add(target)
        elif target:
            errors.append(f"{where}: unrecognised top-level assignment "
                          f"'{target} = {func}(...)'")
            continue
        elif func == "include":
            key = f"include {args[0] if args else kwargs.get('label')}"
        elif OVERRIDE_RE.fullmatch(func):
            module = string_literal(kwargs.get("module_name", ""))
            if module is None:
                errors.append(f"{where}: {func}() module_name is not a string literal")
                continue
            key = f"{func} {module}"
            _check_override(key, kwargs, where, errors)
        elif func in MODULE_PLAIN_CALLS or re.fullmatch(RULE_NAME, func):
            continue
        elif "." in func and func.split(".", 1)[0] in bound_ext:
            continue
        else:
            errors.append(f"{where}: unrecognised top-level call {func}()")
            continue
        acks.add(key)
        if key not in MODULE_ACKNOWLEDGED:
            errors.append(
                f"{where}: '{key}' is not acknowledged: a new extension, "
                "repository rule, include or override can bring in code this "
                "check does not see. Review it, then add it to "
                "MODULE_ACKNOWLEDGED in tools/sbom/check-cpe-coverage.py with "
                "the reason.")
    return acks


def _check_override(key, kwargs, where, errors):
    """An override that changes a module's source must fetch the acknowledged
    remote at a full commit; a local_path_override must stay in the tree."""
    if key.startswith("local_path_override "):
        path = string_literal(kwargs.get("path", ""))
        if path is None or os.path.isabs(path) or ".." in path.replace("\\", "/").split("/"):
            errors.append(f"{where}: {key} path must be a literal path inside the source tree")
        return
    sources = sorted(k for k in OVERRIDE_SOURCE_KWARGS if k in kwargs)
    if not sources:
        return
    remote = OVERRIDE_REMOTES.get(key)
    if remote is None:
        errors.append(
            f"{where}: '{key}' changes where the module comes from "
            f"({', '.join(sources)}), but has no acknowledged source in "
            "OVERRIDE_REMOTES in tools/sbom/check-cpe-coverage.py. Review it, "
            "then add it there.")
        return
    extra = [k for k in sources if k not in ("remote", "commit")]
    if string_literal(kwargs.get("remote", "")) != remote:
        errors.append(f"{where}: '{key}' remote must be {remote}")
    if not re.fullmatch(r"[0-9a-f]{40}", string_literal(kwargs.get("commit", "")) or ""):
        errors.append(f"{where}: '{key}' must pin a full commit")
    if extra:
        errors.append(f"{where}: '{key}' may not set {', '.join(extra)}")


def _ctx_fetches(path, text, masked, errors, seen):
    """Repository-rule context calls that download, extract or run something
    must be acknowledged in CTX_ACKNOWLEDGED."""
    for m in CTX_FETCH_RE.finditer(masked):
        method = m.group(1)
        where = f"{path}:{_line(text, m.start())}"
        span = call_span(masked, m.end() - 1)
        if span is None:
            errors.append(f"{where}: unbalanced .{method}(")
            continue
        word = ""
        if method == "execute":
            first = re.match(r"\s*\[\s*(\"[^\"]*\"|'[^']*')", text[span[0]:span[1]])
            if not first:
                errors.append(f"{where}: .execute() whose command is not a list "
                              "starting with a string literal; the check cannot "
                              "tell what it runs")
                continue
            word = string_literal(first.group(1))
        key = f"{path} {method} {word}".rstrip()
        seen.add(key)
        if key not in CTX_ACKNOWLEDGED:
            errors.append(
                f"{where}: '{key}' is not acknowledged: a repository rule that "
                "downloads, extracts or runs something can bring in code this "
                "check does not see. Review it, then add it to CTX_ACKNOWLEDGED "
                "in tools/sbom/check-cpe-coverage.py with the reason.")


def declared_repos(texts):
    """(names, errors) for {path: text} of MODULE.bazel and .bzl files: every
    external repository they declare, and every construct the parser could
    not read. The parser fails closed; it is an error when:
      * a rule call's name is missing or not a string literal, it passes
        **kwargs, or its parentheses do not balance;
      * a repository-rule token appears anywhere other than a parsed call,
        maybe()'s first argument or a def (an alias, a tuple, a
        comprehension, a reference passed elsewhere);
      * a repository rule is bound to a name that is not *_archive or
        *_repository, or a load() renames a rule;
      * in a file the module extension loads, a load() comes from another
        repository than Bazel's own repository rules, or a call with a name
        argument is not a recognised repository rule;
      * a repository-rule download / download_and_extract / extract /
        execute is not in CTX_ACKNOWLEDGED;
      * a top-level MODULE.bazel statement is not allow-listed, a
        use_extension / use_repo_rule / include / *_override is not in
        MODULE_ACKNOWLEDGED (or an acknowledged one is gone), or an override
        fetches from a source OVERRIDE_REMOTES does not acknowledge.
    """
    names, errors = set(), []
    masked_all = {path: mask(text) for path, text in texts.items()}
    ext_files = _load_closure(texts, [p for p in texts if p.endswith("/extensions.bzl")
                                      or p == "extensions.bzl"])
    ctx_seen = set()
    for path, text in sorted(texts.items()):
        masked = masked_all[path]
        accounted = set()

        def where(pos, path=path, text=text):
            return f"{path}:{_line(text, pos)}"

        for m in BINDING_RE.finditer(masked):
            accounted.add(m.start(1))
            if not re.fullmatch(RULE_NAME, m.group(1)):
                errors.append(
                    f"{where(m.start())}: repository rule bound to '{m.group(1)}'; "
                    "name it *_archive or *_repository so its calls are checked"
                )
        for m in re.finditer(r"\bdef\s+(\w+)", masked):
            accounted.add(m.start(1))
        for m in CALL_RE.finditer(masked):
            func = m.group(1)
            line_start = masked.rfind("\n", 0, m.start()) + 1
            if re.match(r"\s*def\s", masked[line_start : m.start()] + " "):
                continue  # a function definition, not a call
            accounted.add(m.start(1))
            span = call_span(masked, m.end() - 1)
            if span is None:
                errors.append(f"{where(m.start())}: unbalanced {func}(")
                continue
            if func == "maybe":
                first = re.match(r"\s*(?:native\.)?(\w+)", masked[span[0] : span[1]])
                if not first or not re.fullmatch(RULE_NAME, first.group(1)):
                    errors.append(f"{where(m.start())}: maybe() whose first argument "
                                  "is not a known repository rule")
                    continue
                accounted.add(span[0] + first.start(1))
            if "**" in masked[span[0] : span[1]]:
                errors.append(f"{where(m.start())}: {func}() with **kwargs; the "
                              "check cannot tell what it declares")
                continue
            kwargs = top_level_kwargs(text, masked, *span)
            if "name" not in kwargs:
                errors.append(f"{where(m.start())}: {func}() with no name = argument")
                continue
            value = string_literal(kwargs["name"])
            if value is None:
                errors.append(
                    f"{where(m.start())}: {func}() name is not a string literal "
                    f"({kwargs['name']}); the check cannot tell what it declares"
                )
                continue
            names.add(value)
        # Every rule token must be one of the occurrences read above.
        for m in TOKEN_RE.finditer(masked):
            if re.match(r"\s*=(?!=)", masked[m.end():]) and \
                    re.search(r"[(,]\s*$", masked[: m.start()]):
                continue  # a keyword-argument name: f(..., rule = "x")
            if m.start(1) not in accounted:
                errors.append(
                    f"{where(m.start())}: '{m.group(1)}' used other than as a call "
                    "with a literal name (an alias, a tuple, a comprehension, a "
                    "reference passed elsewhere); the check cannot tell what it "
                    "declares")
        for m in LOAD_RE.finditer(masked):
            span = call_span(masked, m.end() - 1)
            if span is None:
                errors.append(f"{where(m.start())}: unbalanced load(")
                continue
            label = (_literal_args(text, masked, span) or [None])[0]
            if path in ext_files and label is not None and label.startswith("@") \
                    and not label.startswith(BAZEL_TOOLS_REPO_RULES):
                errors.append(
                    f"{where(m.start())}: load(\"{label}\") in {path}, which the "
                    f"module extension loads: only the {BAZEL_TOOLS_REPO_RULES} "
                    "repository rules may come from another repository, because "
                    "rules from elsewhere are not checked here")
            for key, value in top_level_kwargs(text, masked, *span).items():
                target = string_literal(value) or ""
                if re.fullmatch(RULE_NAME + "|maybe", target) and key != target:
                    errors.append(
                        f"{where(m.start())}: load() renames {target} to '{key}'; "
                        "its calls would not be checked"
                    )
        if path in ext_files:
            for m in ANY_CALL_RE.finditer(masked):
                func = m.group(1)
                if func in ("def", "load", "maybe") or \
                        re.fullmatch(r"(?:native\.)?" + RULE_NAME, func):
                    continue
                line_start = masked.rfind("\n", 0, m.start()) + 1
                if re.match(r"\s*def\s", masked[line_start : m.start()] + " "):
                    continue
                span = call_span(masked, m.end() - 1)
                if span is None:
                    continue
                if "**" in masked[span[0] : span[1]] or \
                        "name" in top_level_kwargs(text, masked, *span):
                    errors.append(
                        f"{where(m.start())}: {func}() with a name argument in "
                        f"{path}, which the module extension loads, is not a "
                        "recognised repository rule (bazel_dep, http_file, "
                        "http_jar, *_archive, *_repository, maybe)")
        _ctx_fetches(path, text, masked, errors, ctx_seen)
        for m in USE_REPO_RE.finditer(masked):
            span = call_span(masked, m.end() - 1)
            if span is None:
                errors.append(f"{where(m.start())}: unbalanced use_repo(")
                continue
            # use_repo(ext, "a", "b", alias = "c"): the string arguments.
            for dq, sq in re.findall(r'"([^"]*)"|\'([^\']*)\'', text[span[0] : span[1]]):
                names.add(dq or sq)
    for key in sorted(set(CTX_ACKNOWLEDGED) - ctx_seen):
        errors.append(f"CTX_ACKNOWLEDGED entry '{key}' matches nothing in the "
                      "scanned .bzl files (stale). Prune it.")
    if "MODULE.bazel" in texts:
        acks = _module_statements(texts["MODULE.bazel"], masked_all["MODULE.bazel"], errors)
        for key in sorted(set(MODULE_ACKNOWLEDGED) - acks):
            errors.append(f"MODULE_ACKNOWLEDGED entry '{key}' matches nothing in "
                          "MODULE.bazel (stale). Prune it.")
    else:
        errors.append("MODULE.bazel is not among the scanned build files")
    return names, errors


def check_bazelrc(texts):
    """Errors for .bazelrc flags that change where sources come from
    (BAZELRC_SOURCE_FLAGS) and are not in BAZELRC_ACKNOWLEDGED, and for stale
    acknowledgements. `texts` is {path: text}."""
    errors, seen = [], set()
    flag_re = re.compile(r"^--(?:experimental_)?(" + "|".join(BAZELRC_SOURCE_FLAGS)
                         + r")(?:=(.*))?$")
    for path, text in sorted(texts.items()):
        # A backslash continues a line; join it so a flag cannot hide on the
        # next line (reported at the line the statement starts on).
        logical, start, buf = [], 1, ""
        for n, raw in enumerate(text.splitlines(), 1):
            if not buf:
                start = n
            if raw.rstrip().endswith("\\"):
                buf += raw.rstrip()[:-1] + " "
                continue
            logical.append((start, buf + raw))
            buf = ""
        if buf:
            logical.append((start, buf))
        for n, raw in logical:
            words = raw.split("#", 1)[0].split()
            i = 1
            while i < len(words):
                m = flag_re.match(words[i])
                if m:
                    value = m.group(2)
                    if value is None and i + 1 < len(words) and \
                            not words[i + 1].startswith("--"):
                        value = words[i + 1]
                        i += 1
                    key = f"{words[0]} --{m.group(1)}={value or ''}"
                    seen.add(key)
                    if key not in BAZELRC_ACKNOWLEDGED:
                        errors.append(
                            f"{path}:{n}: '{key}' is not acknowledged: a registry, "
                            "repository override or vendor directory changes where "
                            "sources come from. Review it, then add it to "
                            "BAZELRC_ACKNOWLEDGED in tools/sbom/check-cpe-coverage.py "
                            "with the reason.")
                i += 1
    for key in sorted(set(BAZELRC_ACKNOWLEDGED) - seen):
        errors.append(f"BAZELRC_ACKNOWLEDGED entry '{key}' matches nothing in the "
                      "tracked .bazelrc files (stale). Prune it.")
    return errors


def _tracked(root, patterns, fallback):
    try:
        out = subprocess.run(["git", "-C", root, "ls-files", *patterns],
                             capture_output=True, text=True, check=True).stdout.split()
    except (OSError, subprocess.CalledProcessError):
        out = fallback()
    return sorted(set(out))


def _read_all(root, rels):
    texts = {}
    for rel in rels:
        with open(os.path.join(root, rel)) as f:
            texts[rel] = f.read()
    return texts


def build_texts(root):
    """{path: text} of every tracked MODULE.bazel and .bzl file."""
    def walk():
        out = []
        for d, dirs, files in os.walk(root):
            dirs[:] = [x for x in dirs if not x.startswith((".", "bazel-"))
                       and x not in ("node_modules", "vendor")]
            out += [os.path.relpath(os.path.join(d, f), root) for f in files
                    if f.endswith(".bzl") or f == "MODULE.bazel"]
        return out
    return _read_all(root, _tracked(root, ["*.bzl", "MODULE.bazel", "*/MODULE.bazel"], walk))


def bazelrc_texts(root):
    """{path: text} of every tracked .bazelrc file."""
    return _read_all(root, _tracked(
        root, [".bazelrc", "*.bazelrc"],
        lambda: [f for f in os.listdir(root) if f.endswith(".bazelrc")]))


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


def plus(texts, snippet, path="bazel/selftest_probe.bzl"):
    """A copy of {path: text} with `snippet` appended to `path`."""
    out = dict(texts)
    out[path] = out.get(path, "") + "\n" + snippet
    return out


def self_test(doc, texts, exempt, rc_texts=None):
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

    fake_archive = plus(texts, 
        'http_archive(\n    name = "fakelib",\n    urls = ["https://example.com/f.tgz"],\n)\n'
    )
    expect_fail("a new http_archive not in the SBOM", decl=declared_repos(fake_archive))
    fake_dep = plus(texts, 'bazel_dep(name = "fake_cc_dep", version = "1.0")\n')
    expect_fail("a new bazel_dep not in the SBOM", decl=declared_repos(fake_dep))
    fake_repo = plus(texts, 'new_git_repository(name = "fakegit", remote = "x")\n')
    expect_fail("a new new_git_repository not in the SBOM", decl=declared_repos(fake_repo))
    if "fake_commented" in declared_repos(plus(texts, '# http_archive(name = "fake_commented")\n'))[0]:
        failures.append("a commented-out http_archive was counted as declared")
    if "fake_in_string" in declared_repos(
        plus(texts, 'x = ["bazel_dep(name = \\"fake_in_string\\")"]\n')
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
        d = declared_repos(plus(texts, snippet))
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
        d = declared_repos(plus(texts, snippet))
        if not d[1]:
            failures.append(f"parser did not report: {label}")
        expect_fail(f"a build file with {label}", decl=d)

    # Evasions of a named call: each must be reported, not skipped.
    for label, snippet in (
        ("an alias", 'def _x():\n    ha = http_archive\n    ha(name = "fake_alias", urls = ["x"])\n'),
        ("a tuple of rules", 'RULES = (http_archive,)\n'),
        ("a list comprehension",
         'def _x():\n    [http_archive(name = n, urls = ["x"]) for n in ["fake_comp"]]\n'),
        ("**kwargs", 'def _x():\n    http_archive(**{"name": "fake_kw", "urls": ["x"]})\n'),
        # A listed name, so only the **kwargs rule can catch it.
        ("**kwargs next to a listed name", 'def _x():\n    http_archive(name = "brotli", **EXTRA)\n'),
        ("a rule passed elsewhere", 'def _x():\n    wrap(http_archive, "fake_wrap")\n'),
        ("maybe() of an unknown rule", 'def _x():\n    maybe(fetch, name = "fake_m")\n'),
    ):
        d = declared_repos(plus(texts, snippet))
        if not d[1]:
            failures.append(f"parser did not report: {label}")
        expect_fail(f"a build file with {label}", decl=d)
    d = declared_repos(plus(texts, 'def _x():\n    native.http_archive(name = "fake_native", urls = ["x"])\n'))
    if "fake_native" not in d[0]:
        failures.append("parser did not read a native.http_archive call")
    expect_fail("a new repository declared with native.", decl=d)

    # A file the module extension loads may only load Bazel's repository rules
    # from another repository, and may only call recognised repository rules.
    for label, snippet in (
        ("an external load() in a file the extension loads",
         'load("@rules_evil//:fetch.bzl", "fetch")\n'),
        ("a custom name-taking rule in a file the extension loads",
         'def _x():\n    evil_fetch(name = "fake_custom", url = "x")\n'),
    ):
        expect_fail(label, decl=declared_repos(plus(texts, snippet, "bazel/nginx.bzl")))

    # MODULE.bazel: every extension, repository rule, include and override is
    # acknowledged, and an override fetches only from its acknowledged source.
    for label, snippet in (
        ("a new module extension",
         'evil = use_extension("@rules_evil//:ext.bzl", "deps")\nuse_repo(evil, "nginx")\n'),
        ("a new use_repo_rule",
         'http_jar = use_repo_rule("@bazel_tools//tools/build_defs/repo:http.bzl", "http_jar")\n'),
        ("an include()", 'include("//bazel:more.MODULE.bazel")\n'),
        ("a new override",
         'single_version_override(module_name = "rules_cc", registry = "https://x")\n'),
        ("an unknown top-level call", 'evil(name = "fake_top")\n'),
    ):
        expect_fail(label, decl=declared_repos(plus(texts, snippet, "MODULE.bazel")))
    module = texts["MODULE.bazel"]
    remote = OVERRIDE_REMOTES["git_override hedron_compile_commands"]
    for label, old_text, new_text in (
        ("the hedron override on another remote", remote, "https://example.com/fork.git"),
        ("the hedron override on a branch", f'remote = "{remote}"',
         f'remote = "{remote}",\n    branch = "main"'),
        ("a stale acknowledgement", 'module_name = "hedron_compile_commands"',
         'module_name = "hedron_renamed"'),
    ):
        if old_text not in module:
            failures.append(f"self-test fixture missing for {label}")
            continue
        changed = dict(texts)
        changed["MODULE.bazel"] = module.replace(old_text, new_text, 1)
        expect_fail(label, decl=declared_repos(changed))

    # Repository rules that download or run something must be acknowledged.
    for label, snippet in (
        ("a download_and_extract()", 'def _i(rctx):\n    rctx.download_and_extract(url = "x")\n'),
        ("a download()", 'def _i(rctx):\n    rctx.download("x", "y")\n'),
        ("an execute() of a new command", 'def _i(rctx):\n    rctx.execute(["curl", "x"])\n'),
        ("an execute() of a non-literal command", 'def _i(rctx):\n    rctx.execute(CMD)\n'),
    ):
        expect_fail(label, decl=declared_repos(plus(texts, snippet, "bazel/nginx.bzl")))

    # .bazelrc flags that change where sources come from.
    if rc_texts is not None:
        if check_bazelrc(rc_texts):
            failures.append("the committed .bazelrc files do not pass")
        for label, line in (
            ("a new registry", "common --registry=https://example.com\n"),
            ("a repository override", "build --override_repository=zlib=/tmp/z\n"),
            ("a space-separated module override", "build --override_module foo=/tmp/f\n"),
            ("a distdir", "build --distdir=/d\n"),
            ("a flag on a continued line", "build --jobs=4 \\\n    --registry=https://example.com\n"),
        ):
            changed = dict(rc_texts)
            changed[".bazelrc"] = changed.get(".bazelrc", "") + "\n" + line
            if not check_bazelrc(changed):
                failures.append(f"passed when it should fail: .bazelrc with {label}")
        changed = dict(rc_texts)
        changed[".bazelrc"] = changed.get(".bazelrc", "") + "\n# common --registry=https://example.com\n"
        if check_bazelrc(changed):
            failures.append("a commented-out .bazelrc flag was reported")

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
    rc_texts = bazelrc_texts(REPO_ROOT)
    exempt = dict(gen.CPE_EXEMPT)

    if args.self_test:
        failures = self_test(doc, texts, exempt, rc_texts)
        for msg in failures:
            print(f"SELF-TEST FAIL: {msg}", file=sys.stderr)
        if failures:
            sys.exit(1)
        print("check-cpe-coverage self-test: OK")
        return

    names, parse_errors = declared_repos(texts)
    decl = (names, parse_errors + check_bazelrc(rc_texts))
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
