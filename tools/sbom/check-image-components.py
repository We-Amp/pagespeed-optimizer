#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
"""Check that the SBOM's image components match what the images build.

tools/generate-sbom.py IMAGE_COMPONENTS lists what the product ships outside
the Bazel build: the nginx dynamic modules the Dockerfiles build from source,
the brotli copy ngx_brotli builds them with, and the Rust standard library.
Their versions are written down by hand, so this check ties each one to its
source of truth and fails when they disagree:

  * every `git clone` in a tracked Dockerfile is of a listed component's
    repository, and the `git checkout` in the same RUN instruction names
    exactly the listed version (a clone with no checkout fails: it would
    build whatever the default branch holds);
  * every archive a Dockerfile downloads (`curl`/`wget` of a .tar.*, .tgz or
    .zip URL, a `curl`/`wget` piped into `tar` or `unzip`, and every `ADD` of
    a URL) is acknowledged in ARCHIVE_FETCHES below, keyed by file and URL as
    written, with the reason it is not an image component; an entry that no
    longer matches a fetch is stale;
  * every listed component with a repository is cloned somewhere (else the
    entry is stale), unless its version follows another component's pin
    (`pin_of`), in which case that component's version must still be the pin
    the version was verified for;
  * no two packages of the committed SBOM share a purl: a VEX statement
    then names exactly one package (the image's brotli copy carries a
    download_url qualifier for that reason);
  * the rustc release THIRD-PARTY-NOTICES names (`rust-std X` and every
    `rustc X`) is the rust-std version, and the rules_rust bazel_dep in
    MODULE.bazel is still the one whose default toolchain that release was
    verified for (`toolchain_of`), with no explicit toolchain versions.

Usage:
    tools/sbom/check-image-components.py               # check the tree
    tools/sbom/check-image-components.py --self-test   # prove it fails on broken copies

Python standard library only.
"""

import argparse
import copy
import importlib.util
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(os.path.dirname(HERE))
GENERATOR = os.path.join(REPO_ROOT, "tools", "generate-sbom.py")
NOTICES = os.path.join(REPO_ROOT, "THIRD-PARTY-NOTICES")
MODULE_BAZEL = os.path.join(REPO_ROOT, "MODULE.bazel")
SBOM = os.path.join(REPO_ROOT, "sbom", "mod_pagespeed-2.1.spdx.json")

CLONE_RE = re.compile(r"\bgit\s+clone\b([^;&|]*)")
CHECKOUT_RE = re.compile(r"\bgit\s+checkout\s+(?:--\S+\s+)*([^\s;&|]+)")
GITHUB_RE = re.compile(r"https://github\.com/([\w.-]+/[\w.-]+?)(?:\.git)?/?$")
URL_RE = re.compile(r"""["']?((?:https?|ftp)://[^\s"';|&)]+)""")
ARCHIVE_RE = re.compile(r"\.(tar(\.(gz|xz|bz2|zst))?|tgz|zip)$")
FETCH_RE = re.compile(r"\b(curl|wget)\b")
EXTRACT_PIPE_RE = re.compile(r"\|\s*(tar|bsdtar|unzip)\b")
ADD_RE = re.compile(r"\s*ADD\s+(?:--\S+\s+)*(.+)$", re.I | re.S)

# Archive downloads in Dockerfiles that are not image components, keyed by
# (file, URL as written), each with the reason. A new download of source or a
# binary into an image must either become an IMAGE_COMPONENTS entry or be
# listed here.
ARCHIVE_FETCHES = {
    ("docker/Dockerfile.nginx", "https://nginx.org/download/nginx-1.30.9.tar.gz"):
        "nginx source the dynamic modules are compiled against (sha256-checked); "
        "the image runs the distribution's nginx, not this build",
    ("tools/e2e/Dockerfile.e2e", "https://nginx.org/download/nginx-${NGINX_VERSION}.tar.gz"):
        "test image: nginx source matching the runtime nginx, to build the "
        "modules under test against",
}


def load_generator():
    spec = importlib.util.spec_from_file_location("generate_sbom", GENERATOR)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def dockerfiles(root=REPO_ROOT):
    """{path: text} of every tracked file named Dockerfile or Dockerfile.*."""
    try:
        files = subprocess.run(
            ["git", "-C", root, "ls-files"], capture_output=True, text=True, check=True
        ).stdout.split()
    except (OSError, subprocess.CalledProcessError):
        files = [
            os.path.relpath(os.path.join(d, f), root)
            for d, _, fs in os.walk(root)
            for f in fs
        ]
    out = {}
    for rel in sorted(files):
        base = os.path.basename(rel)
        if base == "Dockerfile" or base.startswith("Dockerfile."):
            with open(os.path.join(root, rel)) as f:
                out[rel] = f.read()
    return out


def instructions(text):
    """[(line, instruction text)] with backslash continuations joined and
    comment lines dropped."""
    out, buf, start = [], "", 0
    for n, raw in enumerate(text.splitlines(), 1):
        if raw.lstrip().startswith("#"):
            continue
        if not buf:
            start = n
        if raw.rstrip().endswith("\\"):
            buf += raw.rstrip()[:-1] + " "
            continue
        out.append((start, buf + raw))
        buf = ""
    if buf:
        out.append((start, buf))
    return out


def clones(texts):
    """[(where, repo or the URL, checkout ref or None)] for every git clone."""
    found = []
    for path, text in sorted(texts.items()):
        for line, instr in instructions(text):
            # Split the instruction at each clone, so a checkout belongs to
            # the clone before it.
            matches = list(CLONE_RE.finditer(instr))
            for k, m in enumerate(matches):
                end = matches[k + 1].start() if k + 1 < len(matches) else len(instr)
                url = next((w for w in m.group(1).split() if "://" in w), None)
                gh = GITHUB_RE.match(url or "")
                checkout = CHECKOUT_RE.search(instr, m.end(), end)
                found.append(
                    (
                        f"{path}:{line}",
                        gh.group(1).lower() if gh else (url or "(no URL)"),
                        checkout.group(1) if checkout else None,
                    )
                )
    return found


def duplicate_purls(doc):
    """Errors for every purl more than one SBOM package carries."""
    owners = {}
    for pkg in doc.get("packages", []):
        for ref in pkg.get("externalRefs", []):
            if ref.get("referenceType") == "purl":
                owners.setdefault(ref.get("referenceLocator"), []).append(pkg.get("SPDXID"))
    return [
        f"purl {purl} is carried by {', '.join(ids)}: a VEX statement would cover "
        "all of them. Give each copy its own purl (a qualifier, see "
        "purl_qualifiers in tools/generate-sbom.py)."
        for purl, ids in sorted(owners.items()) if len(ids) > 1
    ]


def archive_fetches(texts):
    """[(path, line, URL)] for every archive download and ADD of a URL."""
    found = []
    for path, text in sorted(texts.items()):
        for line, instr in instructions(text):
            add = ADD_RE.match(instr)
            if add:
                for word in add.group(1).split()[:-1]:
                    if re.match(r"(https?|ftp|git)(://|@)", word.strip("\"'[],")):
                        found.append((path, line, word.strip("\"'[],")))
                continue
            # A command, then the next one: `&&`, `;`, `||` end a command, a
            # pipe does not (curl ... | tar).
            for cmd in re.split(r"&&|;|\|\|", instr):
                if not FETCH_RE.search(cmd):
                    continue
                piped = bool(EXTRACT_PIPE_RE.search(cmd))
                for url in URL_RE.findall(cmd):
                    if piped or ARCHIVE_RE.search(url):
                        found.append((path, line, url))
    return found


def check(components, docker_texts, notices_text, module_text,
          acknowledged=None):
    errors = []
    acknowledged = ARCHIVE_FETCHES if acknowledged is None else acknowledged
    seen_fetches = set()
    for path, line, url in archive_fetches(docker_texts):
        if (path, url) in acknowledged:
            seen_fetches.add((path, url))
            continue
        errors.append(
            f"{path}:{line}: downloads {url}, which is neither an IMAGE_COMPONENTS "
            "entry in tools/generate-sbom.py nor acknowledged in ARCHIVE_FETCHES in "
            "tools/sbom/check-image-components.py. List it as a component (pinned, "
            "with its license) or acknowledge it with the reason."
        )
    for key in sorted(set(acknowledged) - seen_fetches):
        errors.append(f"ARCHIVE_FETCHES entry {key} matches no download (stale). Prune it.")
    by_repo = {c["repo"].lower(): c for c in components if c.get("repo") and not c.get("pin_of")}
    by_name = {c["name"]: c for c in components}
    cloned = set()
    for where, repo, ref in clones(docker_texts):
        comp = by_repo.get(repo)
        if comp is None:
            errors.append(
                f"{where}: git clone of {repo}, which is not in IMAGE_COMPONENTS in "
                "tools/generate-sbom.py, so the SBOM does not list it. Add it there "
                "(name, pinned commit, license, repository)."
            )
            continue
        cloned.add(comp["name"])
        if ref is None:
            errors.append(
                f"{where}: git clone of {repo} with no git checkout of a pinned "
                f"commit; check out {comp['version']}"
            )
        elif ref != comp["version"]:
            errors.append(
                f"{where}: {repo} is checked out at {ref}, but IMAGE_COMPONENTS "
                f"lists {comp['name']} at {comp['version']}. Move both together."
            )
    for comp in components:
        if comp.get("pin_of"):
            other, pin = comp["pin_of"]
            if by_name.get(other, {}).get("version") != pin:
                errors.append(
                    f"{comp['name']} {comp['version']} was verified for {other} {pin}, "
                    f"but {other} is now {by_name.get(other, {}).get('version')}. "
                    f"Check which {comp['name']} release that {other} commit carries, "
                    "then update the version and pin_of together."
                )
        elif comp.get("repo") and comp["name"] not in cloned:
            errors.append(
                f"IMAGE_COMPONENTS entry {comp['name']} is not cloned by any "
                "tracked Dockerfile (stale). Prune it."
            )
    rust = by_name.get("rust-std")
    if rust is None:
        errors.append("IMAGE_COMPONENTS has no rust-std entry")
    else:
        flat = re.sub(r"\s+", " ", notices_text)
        named = re.findall(r"\brust-std (\S+)", flat) + re.findall(r"\brustc (\d[\w.]*\d)", flat)
        if not named:
            errors.append("THIRD-PARTY-NOTICES names no rust-std / rustc release")
        for v in sorted(set(named)):
            if v != rust["version"]:
                errors.append(
                    f"THIRD-PARTY-NOTICES names rustc/rust-std {v}, but "
                    f"IMAGE_COMPONENTS lists rust-std {rust['version']}. Move both together."
                )
        dep, want = rust.get("toolchain_of") or (None, None)
        m = re.search(
            r'bazel_dep\(\s*name\s*=\s*"%s"\s*,\s*version\s*=\s*"([^"]+)"' % re.escape(dep or ""),
            module_text,
        )
        if dep is None or m is None or m.group(1) != want:
            errors.append(
                f"rust-std {rust['version']} was verified as the default toolchain "
                f"of {dep} {want}, but MODULE.bazel has {dep} "
                f"{m.group(1) if m else '(not found)'}. Check the new default "
                "(DEFAULT_RUST_VERSION in rules_rust), then update rust-std, "
                "toolchain_of and THIRD-PARTY-NOTICES together."
            )
        if re.search(r"rust\.toolchain\([^)]*\bversions\s*=", module_text):
            errors.append(
                "MODULE.bazel's rust.toolchain() sets versions; rust-std must "
                "then follow that version instead of the rules_rust default."
            )
    return errors


def self_test(components, docker_texts, notices_text, module_text):
    failures = []
    if check(components, docker_texts, notices_text, module_text):
        failures.append("the committed tree does not pass, so the self-test cannot run")
        return failures

    def expect_fail(label, comps=components, texts=docker_texts, notices=notices_text,
                    module=module_text):
        if not check(comps, texts, notices, module):
            failures.append(f"passed when it should fail: {label}")

    ngx = next(c for c in components if c["name"] == "ngx_brotli")
    path = next(p for p, t in docker_texts.items() if ngx["version"] in t)

    def edit(old, new):
        texts = dict(docker_texts)
        if old not in texts[path]:
            failures.append(f"self-test fixture missing in {path}: {old!r}")
        texts[path] = texts[path].replace(old, new, 1)
        return texts

    expect_fail("ngx_brotli checked out at another commit", texts=edit(ngx["version"], "0" * 40))
    expect_fail(
        "ngx_brotli cloned without a checkout",
        texts=edit(f"git checkout {ngx['version']}", "true"),
    )
    expect_fail(
        "a clone of an unlisted repository",
        texts={**docker_texts, "docker/Dockerfile.probe":
               "RUN git clone https://github.com/example/mod.git /m \\\n"
               "    && cd /m && git checkout " + "1" * 40 + "\n"},
    )
    expect_fail(
        "a clone of a non-GitHub URL",
        texts={**docker_texts, "docker/Dockerfile.probe":
               "RUN git clone https://example.com/mod.git /m\n"},
    )
    moved = copy.deepcopy(components)
    next(c for c in moved if c["name"] == "ngx_brotli")["version"] = "2" * 40
    expect_fail("IMAGE_COMPONENTS moved without the Dockerfiles", comps=moved)
    stale = copy.deepcopy(components) + [
        {"name": "stale_mod", "version": "3" * 40, "repo": "example/stale_mod"}
    ]
    expect_fail("an IMAGE_COMPONENTS entry no Dockerfile clones", comps=stale)
    pinned = copy.deepcopy(components)
    for c in pinned:
        if c.get("pin_of"):
            c["pin_of"] = (c["pin_of"][0], "4" * 40)
    expect_fail("a pin_of that no longer matches its component", comps=pinned)
    rust = next(c for c in components if c["name"] == "rust-std")
    expect_fail(
        "THIRD-PARTY-NOTICES on another rustc release",
        notices=notices_text.replace(f"rustc {rust['version']}", "rustc 1.0.0", 1),
    )
    dep, ver = rust["toolchain_of"]
    expect_fail(
        "rules_rust moved without rust-std",
        module=re.sub(r'(name = "%s", version = ")[^"]+' % dep, r"\g<1>9.9.9", module_text),
    )
    expect_fail(
        "rust.toolchain() with explicit versions",
        module=module_text.replace("rust.toolchain(", 'rust.toolchain(versions = ["1.0.0"], ', 1),
    )
    no_rust = [c for c in components if c["name"] != "rust-std"]
    expect_fail("no rust-std entry", comps=no_rust)
    probe = "docker/Dockerfile.probe"
    expect_fail("an unlisted curl | tar", texts={**docker_texts, probe:
                "RUN curl -fsSL https://example.com/src | tar xz -C /src\n"})
    expect_fail("an unlisted wget of a tarball", texts={**docker_texts, probe:
                "RUN cd /s \\\n    && wget -q https://example.com/x-1.0.tar.gz\n"})
    expect_fail("an ADD of a URL", texts={**docker_texts, probe:
                "ADD https://example.com/x.tar.gz /src/\n"})
    expect_fail("an ADD of a git URL", texts={**docker_texts, probe:
                "ADD --keep-git-dir=true https://github.com/example/x.git#v1 /x\n"})
    if not check(components, docker_texts, notices_text, module_text,
                 acknowledged={**ARCHIVE_FETCHES,
                               ("docker/Dockerfile.gone", "https://example.com/x.tgz"): "x"}):
        failures.append("passed when it should fail: a stale ARCHIVE_FETCHES entry")
    # Not archive downloads: a script, a key, a data file into gunzip, a
    # COPY, and commented lines.
    if check(components, {**docker_texts, probe:
                          "RUN curl -fsSL https://example.com/install.sh -o /i.sh\n"
                          "RUN wget -qO /k.asc https://example.com/key.asc\n"
                          "RUN curl -fsSL https://example.com/db.mmdb.gz | gunzip > /db\n"
                          "COPY https.txt /x\n"
                          "# RUN curl https://example.com/a.tar.gz | tar xz\n"
                          "# ADD https://example.com/x.tar.gz /x\n"},
             notices_text, module_text):
        failures.append("a download that is not an archive was reported")
    one = {"SPDXID": "SPDXRef-a", "externalRefs": [
        {"referenceType": "purl", "referenceLocator": "pkg:github/google/brotli@1.2.1"}]}
    if not duplicate_purls({"packages": [one, dict(one, SPDXID="SPDXRef-b")]}):
        failures.append("passed when it should fail: two packages with one purl")
    two = copy.deepcopy(one)
    two["SPDXID"] = "SPDXRef-b"
    two["externalRefs"][0]["referenceLocator"] += "?download_url=x"
    if duplicate_purls({"packages": [one, two]}):
        failures.append("a qualifier did not make the purls distinct")
    # A clone in a comment is not a clone.
    if check(components, {**docker_texts, "docker/Dockerfile.probe":
                          "# RUN git clone https://github.com/example/mod.git\n"},
             notices_text, module_text):
        failures.append("a commented-out git clone was reported")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    components = load_generator().IMAGE_COMPONENTS
    texts = dockerfiles()
    with open(NOTICES) as f:
        notices = f.read()
    with open(MODULE_BAZEL) as f:
        module = f.read()
    if args.self_test:
        failures = self_test(components, texts, notices, module)
        for msg in failures:
            print(f"SELF-TEST FAIL: {msg}", file=sys.stderr)
        if failures:
            sys.exit(1)
        print("check-image-components self-test: OK")
        return
    errors = check(components, texts, notices, module)
    with open(SBOM) as f:
        errors += duplicate_purls(json.load(f))
    for msg in errors:
        print(f"ERROR: {msg}", file=sys.stderr)
    if errors:
        sys.exit(1)
    n = len(clones(texts))
    print(
        f"check-image-components: {len(components)} image components, {n} git "
        f"clones in {len(texts)} Dockerfiles, all at the listed pins"
    )


if __name__ == "__main__":
    main()
