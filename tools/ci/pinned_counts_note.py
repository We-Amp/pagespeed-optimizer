#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
"""Remind about tests that pin the size of something a branch changed.

Some tests assert an exact size: "this table has N rows", "this function lists
N keys". Adding a row then fails a test in a file the branch never opened. This
script reads those assertions from the tree each time it runs and prints one
line for each that the branch may have outdated:

  * the branch changed lines inside the definition of a symbol whose size, or
    value, a test compares with a number; or
  * the branch changed a data or source file that a test with such an
    assertion names in a string.

A pin whose own line the branch also changed is left out.

This is a reminder, not a verdict. It does not count anything, and it cannot
see a pin on a rendered page, on a value built up in a loop, or behind more
than one level of indirection. No output means "nothing recognised", not
"nothing pinned".

Usage: tools/ci/pinned_counts_note.py --base REV    (always exits 0 on success)
"""

import argparse
import collections
import re
import subprocess
import sys

TEST_PATH = re.compile(
    r"(^|/)(tests?|__tests__)/|_test\.\w+$|\.(test|spec)\.\w+$|(^|/)test_[^/]*$"
)
CODE = re.compile(r"\.(cc|cpp|h|hpp|ts|js|mjs|svelte|py|cs)$")
SKIP_PATH = re.compile(r"(^|/)(testdata|corpus|goldens|seeds|node_modules)/")
# Below this a number is nearly always about the test's own input.
MIN_VALUE = 3

NUM = r"(\d+)[uUlL]*"
PINS = [
    re.compile(r"\b(?:EXPECT|ASSERT)_EQ\(\s*(.+?),\s*" + NUM + r"\s*\)"),
    re.compile(
        r"\bexpect\((.+?)\)\s*\.(?:toHaveLength|toBe|toEqual)\(\s*" + NUM + r"\s*\)"
    ),
    re.compile(r"\bassert\s+(len\(.+?\))\s*==\s*" + NUM + r"\b"),
    re.compile(r"\bstatic_assert\(\s*(k\w+)\s*==\s*" + NUM + r"\s*[,)]"),
]
PIN_CS = re.compile(r"\bAssert\.Equal\(\s*" + NUM + r"\s*,\s*(.+?)\s*\)\s*;")
SIZE_WORD = re.compile(r"size|length|count|\blen\(|toHaveLength", re.I)
IDENT = re.compile(r"[A-Za-z_]\w*")
CONSTANT = re.compile(r"^(k[A-Z]\w+|[A-Z][A-Z0-9_]{3,})$")
FUNCTION = re.compile(r"^[A-Za-z][a-z]+[A-Z]\w{3,}$")

Pin = collections.namedtuple("Pin", "path line text symbols")


def git(*args):
    return subprocess.run(
        ("git", "-c", "core.quotePath=false") + args,
        check=True,
        stdout=subprocess.PIPE,
    ).stdout.decode("utf-8", "replace")


def git_grep(*args):
    """git grep output; exit status 1 (no match) is an empty result."""
    r = subprocess.run(
        ("git", "-c", "core.quotePath=false", "grep", "-I") + args,
        stdout=subprocess.PIPE,
    )
    if r.returncode > 1:
        sys.exit("git grep failed")
    return r.stdout.decode("utf-8", "replace")


def changed_lines(base):
    """{path: set of new-side line numbers} for the commits base..HEAD. A pure
    deletion counts as a change of the line before it."""
    out, path = {}, None
    for line in git("diff", "-U0", "--no-color", "--no-ext-diff", base, "HEAD").split(
        "\n"
    ):
        if line.startswith("+++ "):
            path = line[6:] if line.startswith("+++ b/") else None
            if path:
                out[path] = set()
        elif line.startswith("@@") and path:
            m = re.match(r"@@ -\S+ \+(\d+)(?:,(\d+))? @@", line)
            start, n = int(m.group(1)), int(m.group(2) or 1)
            out[path].update(range(start, start + max(n, 1)))
    return out


def read_all(paths):
    """{path: lines at HEAD}, through one git process."""
    paths = sorted(set(paths))
    raw = subprocess.run(
        ("git", "cat-file", "--batch"),
        input="".join(f"HEAD:{p}\n" for p in paths).encode(),
        check=True,
        stdout=subprocess.PIPE,
    ).stdout
    out, pos = {}, 0
    for path in paths:
        eol = raw.index(b"\n", pos)
        head = raw[pos:eol].split(b" ")
        pos = eol + 1
        if len(head) == 3 and head[1] == b"blob":
            size = int(head[2])
            out[path] = raw[pos : pos + size].decode("utf-8", "replace").split("\n")
            pos += size + 1
    return out


def symbols_of(expr, lines, idx):
    """Names whose definition decides the pinned number."""
    expr = re.sub(r"\b\w+::", "", expr)
    names = [n for n in IDENT.findall(expr) if CONSTANT.match(n) or FUNCTION.match(n)]
    if names:
        return names
    m = IDENT.search(re.sub(r"^len\(", "", expr))
    if not m:
        return []
    # A local variable: take the function it was last assigned from.
    assign = re.compile(
        r"\b" + re.escape(m.group(0)) + r"\s*=\s*(?:await\s+)?(?:\w+(?:::|\.))*(\w+)\("
    )
    for back in range(idx - 1, max(-1, idx - 40), -1):
        a = assign.search(lines[back])
        if a:
            return [a.group(1)] if FUNCTION.match(a.group(1)) else []
    return []


def find_pins():
    listed = git_grep(
        "-lE",
        r"(EXPECT|ASSERT)_EQ\(|toHaveLength\(|\.(toBe|toEqual)\([0-9]|assert len\(|static_assert\(k|Assert\.Equal\([0-9]",
        "HEAD",
    )
    paths = [p.split(":", 1)[1] for p in listed.split("\n") if p]
    files = read_all(p for p in paths if CODE.search(p) and not SKIP_PATH.search(p))
    pins = []
    for path, lines in files.items():
        is_test = bool(TEST_PATH.search(path))
        for i, line in enumerate(lines):
            if not is_test and "static_assert(k" not in line:
                continue
            if not re.search(r"_EQ\(|expect\(|assert|Assert\.Equal", line):
                continue
            text = line.strip()
            if text.count("(") > text.count(")"):
                text = " ".join(s.strip() for s in lines[i : i + 3])
            found = [
                (m.group(1), m.group(2)) for m in (p.search(text) for p in PINS) if m
            ]
            m = PIN_CS.search(text)
            if m:
                found.append((m.group(2), m.group(1)))
            for expr, number in found[:1]:
                if int(number) < MIN_VALUE:
                    continue
                if not (
                    SIZE_WORD.search(expr)
                    or "toHaveLength" in text
                    or CONSTANT.match(expr.strip())
                ):
                    continue
                pins.append(
                    Pin(path, i + 1, line.strip(), tuple(symbols_of(expr, lines, i)))
                )
    return pins, files


def add_indirect(pins):
    """kFooSize is usually computed from kFoo: follow one level."""
    names = sorted({s for p in pins for s in p.symbols if re.match(r"k[A-Z]", s)})
    if not names:
        return pins
    extra = collections.defaultdict(set)
    rx = re.compile(r"\b(" + "|".join(names) + r")\s*=\s*(.*)")
    for line in git_grep(
        "-hE", r"^[a-z].*constexpr .*\bk[A-Z][A-Za-z0-9_]* *=", "HEAD"
    ).split("\n"):
        m = rx.search(line)
        if m:
            extra[m.group(1)].update(re.findall(r"\bk[A-Z]\w+", m.group(2)))
    return [
        p._replace(
            symbols=p.symbols
            + tuple(sorted(set().union(*(extra[s] for s in p.symbols))))
        )
        if p.symbols
        else p
        for p in pins
    ]


def definitions(lines, symbols):
    """Yield (symbol, first line, last line), 1-based, of top-level definitions."""
    for i, line in enumerate(lines):
        if not line or not re.match(r"[A-Za-z]", line):
            continue
        if re.match(r"(import|using|return|TEST|static_assert|from)\b|TEST_", line):
            continue
        hit = [n for n in IDENT.findall(line.split("=")[0]) if n in symbols]
        if not hit:
            continue
        depth, end = 0, i
        for j in range(i, min(len(lines), i + 1500)):
            code = re.sub(r"//.*|\"(\\.|[^\"\\])*\"|'(\\.|[^'\\])*'", "", lines[j])
            depth += len(re.findall(r"[(\[{]", code)) - len(re.findall(r"[)\]}]", code))
            end = j
            if depth <= 0 and re.search(r"[;}\])]\s*$", code):
                break
            if j > i and re.match(r"[}\]]", lines[j]):
                break
        for n in hit:
            yield n, i + 1, end + 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--base", required=True, help="compare the commits after REV")
    changed = changed_lines(ap.parse_args().base)
    if not changed:
        return
    pins, tests = find_pins()
    pins = [p for p in add_indirect(pins) if p.line not in changed.get(p.path, ())]
    by_symbol = collections.defaultdict(list)
    for p in pins:
        for s in p.symbols:
            by_symbol[s].append(p)

    notes = {}
    code = (p for p in changed if CODE.search(p) and not SKIP_PATH.search(p))
    for path, lines in read_all(code).items():
        for name, first, last in definitions(lines, by_symbol):
            if any(first <= n <= last for n in changed[path]):
                for p in by_symbol[name]:
                    notes.setdefault(p, f"{name} ({path})")

    # Files that a pinning test names in a string.
    by_path = collections.defaultdict(list)
    for p in pins:
        # A pin on a known symbol is settled above.
        if not p.symbols or CONSTANT.match(p.symbols[0]):
            by_path[p.path].append(p)
    for test, test_pins in by_path.items():
        if not TEST_PATH.search(test):
            continue
        text = "\n".join(
            n for n in tests[test] if not re.match(r"\s*(#\s*include|import|from)\b", n)
        )
        for path in changed:
            # At least dir/name: a bare file name is as often a URL in the
            # test's own input.
            tail = "/".join(path.split("/")[-2:])
            if path != test and re.search(r"['\"/]" + re.escape(tail) + r"['\"]", text):
                for p in test_pins:
                    notes.setdefault(p, path)

    for p, why in sorted(notes.items(), key=lambda kv: (kv[0].path, kv[0].line)):
        print(f"{p.path}:{p.line} pins a number that depends on {why}:\n    {p.text}")


if __name__ == "__main__":
    main()
