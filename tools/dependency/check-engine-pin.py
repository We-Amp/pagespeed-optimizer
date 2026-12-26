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
recorded commit and fails when its SHA-256 is not the recorded one, and asks
the GitHub API whether the commit is on mod_pagespeed's default branch. That
proves the record names a real, merged mod_pagespeed state: a pull request
that edits a shared file and its recorded hash together fails here. The
source repository is fixed in this file, not read from the record. Any
network or API failure fails the check; it never skips.

Usage:
    tools/dependency/check-engine-pin.py
    tools/dependency/check-engine-pin.py --verify-source
    tools/dependency/check-engine-pin.py --self-test
"""

import argparse
import hashlib
import http.server
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PIN_REL = "tools/dependency/engine-pin.json"
# The only repository the shared files may come from, and its default branch.
SOURCE_REPO = "We-Amp/mod_pagespeed"
SOURCE_BRANCH = "master"
RAW_URL = "https://raw.githubusercontent.com/{repo}/{commit}/{path}"
# GitHub's compare API reports how HEAD (after the dots) relates to BASE
# (before them): "behind" means HEAD is an ancestor of BASE, "identical" that
# they are the same commit, "ahead" that HEAD has commits BASE lacks, and
# "diverged" both. With the branch as BASE and the pinned commit as HEAD, the
# commit is merged exactly when the status is "behind" or "identical".
COMPARE_URL = "https://api.github.com/repos/{repo}/compare/{branch}...{commit}"


FETCH_RETRY = os.path.join(REPO_ROOT, "tools", "ci", "fetch_retry.sh")


def fetch(url):
    """GET `url` -> bytes, with the retries of fetch_retry.sh. Raises OSError
    on any failure. The GitHub token (GITHUB_TOKEN, when set) is sent to
    api.github.com only: curl drops the header on a redirect to another host."""
    with tempfile.TemporaryDirectory() as tmp:
        dest = os.path.join(tmp, "body")
        env = dict(os.environ)
        env.pop("FETCH_HEADER_FILE", None)
        token = env.pop("GITHUB_TOKEN", None)
        if token and url.startswith("https://api.github.com/"):
            # In a directory only this user can read, and not an argument.
            env["FETCH_HEADER_FILE"] = os.path.join(tmp, "headers")
            with open(env["FETCH_HEADER_FILE"], "w") as f:
                f.write(f"Authorization: Bearer {token}\n"
                        "Accept: application/vnd.github+json\n")
        done = subprocess.run(["bash", FETCH_RETRY, url, dest], env=env,
                              stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                              text=True, errors="replace")
        sys.stderr.write(done.stderr)
        if done.returncode:
            lines = done.stderr.strip().splitlines()
            raise OSError(lines[-1] if lines else f"exit {done.returncode}")
        with open(dest, "rb") as f:
            return f.read()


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
    if pin.get("source_repo") != SOURCE_REPO:
        errors.append(f"{PIN_REL}: source_repo must be {SOURCE_REPO}, not "
                      f"{pin.get('source_repo')!r}")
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


def verify_source(root, get=None):
    """Errors from comparing the record with mod_pagespeed itself (network).
    `get` replaces fetch() in the self-test."""
    get = get or fetch
    with open(os.path.join(root, PIN_REL)) as f:
        pin = json.load(f)
    commit = pin["source_commit"]
    errors = []
    url = COMPARE_URL.format(repo=SOURCE_REPO, commit=commit, branch=SOURCE_BRANCH)
    try:
        status = json.loads(get(url)).get("status")
    except (OSError, ValueError, AttributeError) as exc:
        errors.append(f"cannot ask GitHub whether {commit} is on {SOURCE_REPO} "
                      f"{SOURCE_BRANCH}: {exc}")
    else:
        if status not in ("behind", "identical"):
            errors.append(f"{commit} is not on {SOURCE_REPO} {SOURCE_BRANCH} "
                          f"(compare status {status!r}): re-sync from a merged "
                          f"commit")
    for rel, want in sorted(pin["files"].items()):
        url = RAW_URL.format(repo=SOURCE_REPO, commit=commit, path=rel)
        try:
            got = sha256_of(get(url))
        except OSError as exc:
            errors.append(f"{rel}: cannot fetch {url}: {exc}")
            continue
        if got != want:
            errors.append(f"{rel}: {SOURCE_REPO} at {commit} "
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

    cases.append(("another source_repo",
                  edit_pin(lambda d: d.update(source_repo="someone/mod_pagespeed"))))

    for label, mutate in cases:
        t = tree()
        try:
            mutate(t)
            if not check(t):
                failures.append(f"passed when it should fail: {label}")
        finally:
            shutil.rmtree(t)

    # --verify-source against a fake GitHub serving this tree's files at the
    # recorded commit, on the default branch.
    source = {}
    for rel in pin["files"]:
        with open(os.path.join(root, rel), "rb") as f:
            source[RAW_URL.format(repo=SOURCE_REPO, commit=pin["source_commit"],
                                  path=rel)] = f.read()
    compare = COMPARE_URL.format(repo=SOURCE_REPO, commit=pin["source_commit"],
                                 branch=SOURCE_BRANCH)

    def fake(status="behind", broken=()):
        def get(url):
            if url in broken:
                raise OSError("unreachable")
            if url == compare:
                return json.dumps({"status": status}).encode()
            if url in source:
                return source[url]
            raise OSError(f"404 {url}")
        return get

    t = tree()
    try:
        if verify_source(t, fake("behind")):
            failures.append("--verify-source fails on a merged commit with "
                            "later commits on the default branch (behind)")
        if verify_source(t, fake("identical")):
            failures.append("--verify-source fails on the default branch's "
                            "tip (identical)")

        def edit_both(t):
            one_byte(t)
            with open(os.path.join(t, first), "rb") as f:
                new = sha256_of(f.read())
            edit_pin(lambda d: d["files"].update({first: new}))(t)
        edit_both(t)
        if check(t):
            failures.append("a file and its hash edited together fails the "
                            "local check (the self-test expects it to pass)")
        if not verify_source(t, fake()):
            failures.append("--verify-source passed when it should fail: a "
                            "file and its recorded hash edited together")
    finally:
        shutil.rmtree(t)
    # The fake answers for compare/<branch>...<commit>: "behind" is a merged
    # commit with later commits on the branch.
    for label, get in (
            ("a commit not on the default branch (diverged)", fake("diverged")),
            ("an unmerged commit on top of the default branch (ahead)", fake("ahead")),
            ("the compare API unreachable", fake(broken=(compare,))),
            ("a source file unreachable", fake(broken=tuple(source)[:1]))):
        t = tree()
        try:
            if not verify_source(t, get):
                failures.append(f"--verify-source passed when it should fail: {label}")
        finally:
            shutil.rmtree(t)
    failures.extend(self_test_fetch())
    return failures


def self_test_fetch():
    """fetch() against a local server: a 503 is tried again, a 404 is not."""
    failures, seen = [], []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            seen.append(self.path)
            status = (404 if self.path == "/missing"
                      else 503 if len(seen) == 1 else 200)
            self.send_response(status)
            self.send_header("Content-Length", "4")
            self.end_headers()
            self.wfile.write(b"body")

        def log_message(self, *args):
            pass

    server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{server.server_port}"
    try:
        try:
            if fetch(base + "/file") != b"body" or len(seen) != 2:
                failures.append(f"a 503 and then the file: requests {seen}")
        except OSError as exc:
            failures.append(f"a single 503 fails the fetch: {exc}")
        seen.clear()
        try:
            fetch(base + "/missing")
            failures.append("a 404 does not fail the fetch")
        except OSError:
            if len(seen) != 1:
                failures.append(f"a 404 was asked for {len(seen)} times")
    finally:
        server.shutdown()
        server.server_close()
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
