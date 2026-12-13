#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
"""Check that the shared CVE matcher files are the recorded mod_pagespeed copy.

tools/dependency/cve_scan.py and check_snapshot_refresh.py are carried byte for
byte from We-Amp/mod_pagespeed. tools/dependency/engine-pin.json records the
mod_pagespeed commit they were copied from and the SHA-256 of each file. The
check fails when a file's SHA-256 differs from the record, so a local edit
cannot drift the copy away from mod_pagespeed's: change the file there, then
re-sync it here (copy the file, update the commit and the hashes).

--verify-source (network) also fetches each file from mod_pagespeed at the
recorded commit and fails when its SHA-256 is not the recorded one, which
proves the record names a real mod_pagespeed state.

Usage:
    tools/dependency/check-engine-pin.py
    tools/dependency/check-engine-pin.py --verify-source
    tools/dependency/check-engine-pin.py --self-test
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile
import urllib.request

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PIN_REL = "tools/dependency/engine-pin.json"
RAW_URL = "https://raw.githubusercontent.com/{repo}/{commit}/{path}"


def sha256_of(data):
    return hashlib.sha256(data).hexdigest()


def check(root):
    """Errors for the tree at `root` (an empty list when it passes)."""
    try:
        with open(os.path.join(root, PIN_REL)) as f:
            pin = json.load(f)
    except (OSError, ValueError) as exc:
        return [f"{PIN_REL}: cannot read: {exc}"]
    errors = []
    if not re.fullmatch(r"[\w.-]+/[\w.-]+", str(pin.get("source_repo", ""))):
        errors.append(f"{PIN_REL}: source_repo must be owner/name")
    if not re.fullmatch(r"[0-9a-f]{40}", str(pin.get("source_commit", ""))):
        errors.append(f"{PIN_REL}: source_commit must be a full commit hash")
    files = pin.get("files")
    if not isinstance(files, dict) or not files:
        return errors + [f"{PIN_REL}: files must map each shared path to its SHA-256"]
    for rel, want in sorted(files.items()):
        try:
            with open(os.path.join(root, rel), "rb") as f:
                got = sha256_of(f.read())
        except OSError as exc:
            errors.append(f"{rel}: cannot read: {exc}")
            continue
        if got != want:
            errors.append(
                f"{rel}: SHA-256 {got} is not the recorded {want} (the copy of "
                f"{pin.get('source_repo')} at {pin.get('source_commit')}). Make "
                f"the change in mod_pagespeed, then re-sync the file and "
                f"{PIN_REL}.")
    return errors


def verify_source(root):
    with open(os.path.join(root, PIN_REL)) as f:
        pin = json.load(f)
    errors = []
    for rel, want in sorted(pin["files"].items()):
        url = RAW_URL.format(repo=pin["source_repo"], commit=pin["source_commit"], path=rel)
        try:
            with urllib.request.urlopen(url, timeout=60) as resp:
                got = sha256_of(resp.read())
        except OSError as exc:
            errors.append(f"{rel}: cannot fetch {url}: {exc}")
            continue
        if got != want:
            errors.append(f"{rel}: {pin['source_repo']} at {pin['source_commit']} "
                          f"has SHA-256 {got}, not the recorded {want}")
    return errors


def self_test(root):
    failures = []
    if check(root):
        failures.append("the tree does not pass, so the self-test cannot run")
        return failures
    with open(os.path.join(root, PIN_REL)) as f:
        pin = json.load(f)

    def tree():
        tmp = tempfile.mkdtemp()
        os.makedirs(os.path.join(tmp, os.path.dirname(PIN_REL)))
        shutil.copy(os.path.join(root, PIN_REL), os.path.join(tmp, PIN_REL))
        for rel in pin["files"]:
            os.makedirs(os.path.join(tmp, os.path.dirname(rel)), exist_ok=True)
            shutil.copy(os.path.join(root, rel), os.path.join(tmp, rel))
        return tmp

    first = sorted(pin["files"])[0]
    cases = []

    def one_byte(t):
        p = os.path.join(t, first)
        with open(p, "ab") as f:
            f.write(b" ")
    cases.append(("a one-byte edit of a shared file", one_byte))

    def missing(t):
        os.remove(os.path.join(t, first))
    cases.append(("a missing shared file", missing))

    def edit_pin(change):
        def apply(t):
            p = os.path.join(t, PIN_REL)
            with open(p) as f:
                d = json.load(f)
            change(d)
            with open(p, "w") as f:
                json.dump(d, f)
        return apply
    cases.append(("a short source_commit", edit_pin(lambda d: d.update(source_commit="abc123"))))
    cases.append(("no files recorded", edit_pin(lambda d: d.update(files={}))))
    cases.append(("a wrong recorded hash",
                  edit_pin(lambda d: d["files"].update({first: "0" * 64}))))

    for label, mutate in cases:
        t = tree()
        try:
            mutate(t)
            if not check(t):
                failures.append(f"passed when it should fail: {label}")
        finally:
            shutil.rmtree(t)
    return failures


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--verify-source", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        failures = self_test(REPO_ROOT)
        for msg in failures:
            print(f"SELF-TEST FAIL: {msg}", file=sys.stderr)
        if failures:
            return 1
        print("check-engine-pin self-test: OK")
        return 0
    errors = check(REPO_ROOT)
    if not errors and args.verify_source:
        errors = verify_source(REPO_ROOT)
    for msg in errors:
        print(f"ERROR: {msg}", file=sys.stderr)
    if errors:
        return 1
    print(f"OK: the shared CVE matcher files match {PIN_REL}"
          + (" and the mod_pagespeed source" if args.verify_source else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
