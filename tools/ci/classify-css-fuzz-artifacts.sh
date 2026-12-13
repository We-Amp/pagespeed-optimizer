#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
#
# classify-css-fuzz-artifacts.sh - bucket libFuzzer crash artifacts from the
# CSS minify harness (lib/css/css_minify_fuzz.cc) against the audit-documented
# known-find classes, so the scheduled CSS-fuzz lane
# (job fuzz-css) posts only POTENTIALLY-NEW findings to the tracking issue
# instead of re-filing the documented residuals every night.
#
#   classify-css-fuzz-artifacts.sh REPLAY_BIN ARTIFACT_DIR FINDINGS_MD DETAIL_MD
#   classify-css-fuzz-artifacts.sh --self-test
#
# REPLAY_BIN is the harness's deterministic (non-libFuzzer) build; each
# artifact is replayed through it and bucketed by which oracle fired plus an
# input-validity proxy (the documented residual classes are all invalid-input
# garbage):
#
#   * "idempotence violation" on garbage input
#       -> KNOWN garbage-rejoin class (fixed on main — the strict
#          oracle's last documented red-line; the bucket is a legacy
#          safety net for pre-fix artifacts and future idempotence
#          regressions on garbage; counted, not re-filed).
#   * "token-stream violation" on garbage input OR with an unterminated
#     url( at EOF OR the PROVEN escape-glue shape (input/output differ
#     only in removed whitespace AND every removed-whitespace run
#     immediately follows escape content in the minifier's
#     space-removal set), AND the
#     region is outside strings and unquoted-url() interiors (the
#     minifier removes no whitespace there — any diff inside a string
#     or url interior is real corruption, e.g. "content:'; x'" ->
#     "';x'" and "url(a; b.png)" -> "url(a;b.png)" stay needs-triage)
#     OR the custom-region ';'-drop shape (input/output differ ONLY in
#     deleted ';' chars immediately before '}' inside custom-property
#     regions — Phase 3's trailing-';' trim reaching into a malformed
#     custom value, invalid-input by construction; run 30913256122's
#     crash-dc9b2139, #1238 triage)
#     OR the dropped-rule edit shape (input/output split into the same
#     top-level rules, and every changed rule is a qualified rule whose
#     prelude can never be a valid selector on BOTH sides — empty, no
#     '{}' block before EOF, or a ';' token or '{}' block whose
#     enclosing blocks are all '[' (strings, url() and comments
#     excluded) — changed only by deleted ';'/whitespace; pure-ASCII
#     input with no bare '@' in a changed rule and no '\<newline>'; the
#     browser drops the rule, so the edit is unobservable; see
#     is_dropped_rule_edit)
#       -> KNOWN token-oracle over-catch (safety net: the disclosed
#          shapes — NormalizeUrl's escape-unaware ')' strip, collapse
#          reorder/dedup, and the v2 escape-glue tokenization
#          disagreement — are behavior-preserving by construction; the
#          bucket stays so a future over-catch shape is counted rather
#          than re-filed nightly).
#   * a sanitizer report (ASan/UBSan), or EITHER oracle on non-garbage input
#       -> NEEDS TRIAGE: potential new finding; counted by kind in
#          FINDINGS_MD (the public issue text: kind and count only) and
#          listed by artifact name in DETAIL_MD, which leaves the runner only
#          inside the encrypted evidence. (A non-garbage token-oracle trip can still be the
#          disclosed string-reorder over-catch — the issue text says so;
#          better one false triage than a missed #1158-class corruption.)
#   * replays clean -> STALE (fixed between the fuzz run and triage, or a
#     fork-mode duplicate); counted, not reported.
#
# "Garbage" is UTF-8-AWARE (review #1176): valid CSS carries high bytes —
# non-ASCII code points are legal in idents (CSS Syntax 3) and in
# content/font-family strings ("content:'café'") — so a byte outside
# printable ASCII is NOT proof of garbage. garbage_bytes() counts only
# bytes that are neither ASCII-printable/tab/LF/CR nor part of a VALID
# UTF-8 multibyte sequence; multibyte handling is a classic minifier bug
# class and a valid-UTF-8 trip must reach a human.
#
# FINDINGS_MD is written in APPEND mode — the caller owns truncation (the
# workflow truncates once at step start, then seeds its own entries, e.g.
# replay-floor-red / campaign-failed, BEFORE invoking this script; those
# entries must survive classification). An empty file afterward means
# nothing needs triage — the semantics tools/sbom/post-findings-issue.sh
# keys on (empty -> auto-close the tracking issue). Known-class and stale
# counts go to stdout (the workflow tees them into GITHUB_STEP_SUMMARY).
# Exit 0 unless mis-invoked; the lane never hard-fails on findings.
#
# --self-test runs the fixture suite at the bottom (wired into the PR smoke
# lane): predicate unit checks plus end-to-end bucket assertions against a
# mock replay binary. Exit 0 on pass, 1 with diagnostics on failure.

set -uo pipefail

usage() {
  echo "Usage: $0 REPLAY_BIN ARTIFACT_DIR FINDINGS_MD DETAIL_MD" >&2
  echo "       $0 --self-test" >&2
  exit 2
}

# garbage_bytes FILE — prints the count of bytes that are neither
# ASCII-printable/tab/LF/CR nor part of a VALID UTF-8 multibyte sequence
# (python3 is guaranteed on the runners; overlong forms and lone
# continuation bytes fail to decode and count as garbage).
garbage_bytes() {
  python3 - "$1" <<'PYEOF'
import sys

data = open(sys.argv[1], "rb").read()
bad = 0
i = 0
n = len(data)
while i < n:
    b = data[i]
    if b in (9, 10, 13) or 0x20 <= b <= 0x7E:
        i += 1
        continue
    decoded = False
    for width in (2, 3, 4):
        seg = data[i:i + width]
        if len(seg) < width:
            break
        try:
            ch = seg.decode("utf-8")
        except UnicodeDecodeError:
            continue
        if len(ch) == 1 and ord(ch) >= 0x80:
            i += width
            decoded = True
            break
    if not decoded:
        bad += 1
        i += 1
print(bad)
PYEOF
}

# is_unterminated_url FILE — rc 0 iff the input contains "url(" with NO ')'
# anywhere after the LAST "url(" (an unterminated url( at EOF — the token
# oracle's disclosed printable over-catch class). A ')' before the last
# url( is irrelevant; a ')' after it terminates the token.
is_unterminated_url() {
  grep -q 'url(' "$1" || return 1
  # Everything after the last "url(" (greedy .*): unterminated iff no ')'.
  local rest
  rest="$(tr -d '\n' < "$1" | sed 's/.*url(//')"
  [[ "$rest" != *")"* ]]
}

# is_ws_only_diff ARTIFACT STDERR_FILE — rc 0 iff the token-stream
# violation is the PROVEN escape-glue over-catch class and nothing
# else: input and output bytes differ only in removed whitespace, AND
# every removed-whitespace run is immediately after escape content in
# the minifier's space-removal set ('{' '}' ';' ':' ',' '>' '+' '~',
# odd backslash run) — EXTENDED with '/' and '*', the calc math-mode
# operators, whose adjacent whitespace the minifier removes inside
# calc() and siblings even when it is escape content (the review's
# "sin(////...\/ 0" class: escape glue around calc operators is the
# same behavior-preserving tokenization-only shape).  The tight shape
# is the whole correctness proof: whitespace removal elsewhere is
# SEMANTIC (custom values, strings, url interiors, between numbers)
# and must stay needs-triage — e.g. "a{--x:a b;width:1\/2}" ->
# "--x:ab" is real corruption, the removed space follows 'a' (not in
# the set), so it can never slip this net.
is_ws_only_diff() {
  python3 - "$1" "$2" <<'PYEOF'
import re, sys

data = open(sys.argv[1], "rb").read()
msg = open(sys.argv[2], "rb").read().decode("utf-8", "replace")
m = re.search(r"token-stream violation: \[(.*)\] -> \[(.*)\]", msg, re.S)
if not m:
    sys.exit(1)
a, b = m.group(1), m.group(2)
ws = re.compile(r"\s")
if ws.sub("", a) != ws.sub("", b):
    sys.exit(1)  # Content differs: real catch, not an over-catch.

# String / unquoted-url context mask: positions inside a quoted string
# or an unquoted url() interior.  Mirrors the comparator's own
# tokenization (escape pairs inside strings and url() are consumed).
inside = [False] * (len(a) + 1)
in_str = None
in_url = False
k = 0
while k < len(a):
    c = a[k]
    if in_str is not None:
        inside[k] = True
        if c == "\\" and k + 1 < len(a):
            inside[k + 1] = True
            k += 2
            continue
        if c == in_str:
            in_str = None
        k += 1
        continue
    if in_url:
        inside[k] = True
        if c == "\\" and k + 1 < len(a):
            inside[k + 1] = True
            k += 2
            continue
        if c == ")":
            in_url = False
        k += 1
        continue
    if c in "'\"":
        inside[k] = True
        in_str = c
        k += 1
        continue
    if a[k:k + 3].lower() == "url" and k + 3 < len(a) and a[k + 3] == "(":
        m = k + 4
        while m < len(a) and a[m] in " \t\n\r\f":
            m += 1
        if m >= len(a) or a[m] not in "'\"":
            for q in range(k, k + 4):
                inside[q] = True
            in_url = True
            k += 4
            continue
    k += 1

# Sanctioned whitespace-removal positions, mirroring the minifier:
# AFTER_SET — ws after these chars is removed (CanRemoveSpaceAfter,
# plus calc math-mode's '/' and '*'), so a removed run FOLLOWING one
# (bare or escape content with an odd backslash run) is sanctioned or
# comparator-covered escape glue.
# BEFORE_SET — ws before these chars is removed (CanRemoveSpaceBefore
# plus calc's '/' and '*'), so a removed run PRECEDING one is
# sanctioned.  Stylesheet edges (leading/trailing trims) are always
# sanctioned.  Whitespace anywhere else is SEMANTIC (custom values,
# strings, url interiors, between numbers/idents) and stays
# needs-triage.
AFTER_SET = set("{};:,>+~/*")
BEFORE_SET = set("{};,>+~/*")
i = j = 0
ok = True
def allowed_around(a, i, e):
    # i: start of the removed run; e: end of it.  Returns True iff the
    # removal is at a stylesheet edge or adjacent to a set char.
    if i == 0 or e == len(a):
        return True  # Leading/trailing stylesheet trims.
    # Look back: the char before the run is a bare set char, or the
    # content of an escape pair (set or not — escape glue is
    # comparator-covered).  But a run DIRECTLY after a backslash is
    # escaped whitespace — content, never removable (#1154's class).
    k = i - 1
    if k >= 0 and a[k] == "\\":
        return False
    if a[k] in AFTER_SET:
        return True
    # Look ahead: the char after the run, bare or escape content.
    if e < len(a) and a[e] in BEFORE_SET:
        return True
    if e + 1 < len(a) and a[e] == "\\" and a[e + 1] in BEFORE_SET:
        return True
    return False


while i < len(a):
    if a[i].isspace():
        if inside[i]:
            # Inside a string or url() interior the minifier preserves
            # whitespace verbatim — only EXACT identity is allowed;
            # any change (removal, collapse, reformat) is corruption.
            while i < len(a) and a[i].isspace():
                if j >= len(b) or a[i] != b[j]:
                    ok = False
                    break
                i += 1
                j += 1
            if not ok:
                break
            continue
        e = i
        while e < len(a) and a[e].isspace():
            e += 1
        if j < len(b) and b[j].isspace():
            # Both sides have whitespace here: a collapse or keep,
            # always sanctioned (calc/selector spacing).
            while j < len(b) and b[j].isspace():
                j += 1
            i = e
            continue
        if not allowed_around(a, i, e):
            ok = False
            break
        i = e
        continue
    if j >= len(b) or a[i] != b[j]:
        ok = False  # Non-whitespace difference: real catch.
        break
    i += 1
    j += 1
sys.exit(0 if ok else 1)
PYEOF
}

# is_custom_semi_drop ARTIFACT STDERR_FILE — rc 0 iff every input->output
# difference in the token-stream violation is one of the oracle's
# SANCTIONED diff classes, with AT LEAST ONE custom-region ';'-drop site
# as the anchor (the class the oracle actually flags on).  The custom
# ';'-drop is Phase 3's trailing-semicolon trim reaching into a custom
# region: the oracle's sequence-strict custom channel counts the ';' as
# region content and flags, but the construct is invalid CSS by
# construction — a top-level ';' terminates the declaration, so a custom
# value never legitimately contains one (the region is already
# unclosed-bracket garbage).  Disclosed invalid-input over-catch (run
# 30913256122 crash-dc9b2139; run 30947209282's "--::{c;}" four; run
# 30983672391's two; #1238 triage).  Honest boundary: VALID contexts
# preserve the ';' — the probe set "a{--::{c;}}", "a{--x:{c;}}",
# "a{--x:{c;d;}}", "a{b:{L;}}" (the #1167 value-group tracking) and bare
# "--::{c;}" all replay clean; the trim only fires on malformed input
# (e.g. inside an unclosed paren, where the #1167 protection does not
# reach).
#
# Sanctioned diff classes (each with its justification; every diff must
# match one — there is NO misc escape):
#   1. Custom ';'-before-'}' drop — the anchor class above.  The site is
#      "custom" iff scanning back to the nearest declaration-END
#      boundary (';' or '}' — NOT '{', which a custom value legitimately
#      contains, e.g. "--::{c;}"; run 30947209282) is followed by
#      optional ws and then '--'.
#   2. Plain ';'-before-'}' drop with no custom opener — the oracle's
#      own inherent trailing-';' sanction; it only ever RIDES ALONG
#      (rule: at least one site must be class 1).
#   3. ';'-after-'{' drop — the empty-declaration trim at block start;
#      probed oracle-sanctioned ("x{;p:v}" -> "x{p:v}" replays clean;
#      run 30983672391's crash-210129bf carries one).  An escaped '\{'
#      is content, not a block start — excluded via the odd-backslash
#      lookback.
#   4. Whitespace collapse/removal at the minifier's sanctioned
#      positions — mirrors is_ws_only_diff's allowed_around EXACTLY
#      (both-sides-ws collapse always; removal only at a stylesheet edge
#      or adjacent to a removal-set char, with the escaped-whitespace
#      guard).  Keep the mask/sets/helper in sync with is_ws_only_diff.
#
# HARD REJECTION (the load-bearing insurance): any non-identity
# difference inside a quoted string or an unquoted url() interior is
# corruption — never sanctioned — even when a legitimate custom ';'-drop
# is present elsewhere in the artifact (a real bug riding a known shape
# must still file; cf. the crash-strsemi counter-fixture and run
# 30983672391's triage note).  Any difference matching NO class above
# stays needs-triage ("a{b:c;;}", "a{--x:v;b:{c;}}", "a{--x:c;;d}",
# string/url-interior edits, content changes).
is_custom_semi_drop() {
  python3 - "$1" "$2" <<'PYEOF'
import re, sys

data = open(sys.argv[1], "rb").read()
msg = open(sys.argv[2], "rb").read().decode("utf-8", "replace")
m = re.search(r"token-stream violation: \[(.*)\] -> \[(.*)\]", msg, re.S)
if not m:
    sys.exit(1)
a, b = m.group(1), m.group(2)

# True iff s[pos] is escape content (preceded by an odd backslash run).
def is_escaped(s, pos):
    n = 0
    while pos > n and s[pos - 1 - n] == "\\":
        n += 1
    return n % 2 == 1

# String / unquoted-url context mask — mirrors is_ws_only_diff (keep in
# sync): positions inside a quoted string or an unquoted url() interior.
inside = [False] * (len(a) + 1)
in_str = None
in_url = False
k = 0
while k < len(a):
    c = a[k]
    if in_str is not None:
        inside[k] = True
        if c == "\\" and k + 1 < len(a):
            inside[k + 1] = True
            k += 2
            continue
        if c == in_str:
            in_str = None
        k += 1
        continue
    if in_url:
        inside[k] = True
        if c == "\\" and k + 1 < len(a):
            inside[k + 1] = True
            k += 2
            continue
        if c == ")":
            in_url = False
        k += 1
        continue
    if c in "'\"":
        inside[k] = True
        in_str = c
        k += 1
        continue
    if a[k:k + 3].lower() == "url" and k + 3 < len(a) and a[k + 3] == "(":
        m2 = k + 4
        while m2 < len(a) and a[m2] in " \t\n\r\f":
            m2 += 1
        if m2 >= len(a) or a[m2] not in "'\"":
            for q in range(k, k + 4):
                inside[q] = True
            in_url = True
            k += 4
            continue
    k += 1

# Sanctioned whitespace-removal positions — mirrors is_ws_only_diff
# (keep in sync).
AFTER_SET = set("{};:,>+~/*")
BEFORE_SET = set("{};,>+~/*")
def allowed_around(a, i, e):
    if i == 0 or e == len(a):
        return True  # Leading/trailing stylesheet trims.
    k = i - 1
    if k >= 0 and a[k] == "\\":
        return False  # Escaped whitespace is content (#1154's class).
    if a[k] in AFTER_SET:
        return True
    if e < len(a) and a[e] in BEFORE_SET:
        return True
    if e + 1 < len(a) and a[e] == "\\" and a[e + 1] in BEFORE_SET:
        return True
    return False

i = j = 0
saw_custom = False
ok = True
while i < len(a):
    if j < len(b) and a[i] == b[j]:
        i += 1
        j += 1
        continue
    # A difference.  Inside a string or url() interior: hard rejection.
    if inside[i]:
        ok = False
        break
    c = a[i]
    if c.isspace():
        # Class 4: collapse or removal at sanctioned positions.
        e = i
        while e < len(a) and a[e].isspace():
            e += 1
        if j < len(b) and b[j].isspace():
            while j < len(b) and b[j].isspace():
                j += 1
            i = e
            continue
        if not allowed_around(a, i, e):
            ok = False
            break
        i = e
        continue
    if c == ";" and i + 1 < len(a) and a[i + 1] == "}":
        # Class 1/2: ';'-before-'}' drop.  Custom iff the nearest
        # declaration-END boundary (';' '}') scans back to a '--'
        # opener.
        k = i - 1
        while k >= 0 and a[k] not in ";}":
            k -= 1
        k += 1
        while k < i and a[k] in " \t\n\r\f":
            k += 1
        if a[k:k + 2] == "--":
            saw_custom = True
        i += 1
        continue
    if (c == ";" and i > 0 and a[i - 1] == "{" and not is_escaped(a, i - 1)):
        # Class 3: empty-declaration trim at block start.
        i += 1
        continue
    ok = False
    break
# Trailing output must be fully consumed, and at least one custom site
# must have anchored the flag.
if ok and (j != len(b) or not saw_custom):
    ok = False
sys.exit(0 if ok else 1)
PYEOF
}

# is_dropped_rule_edit ARTIFACT STDERR_FILE — rc 0 iff every input->output
# difference in the token-stream violation lies inside a top-level
# qualified rule that the CSS parser drops on BOTH sides, so the edit can
# never reach a browser.  Per CSS Syntax 3, a top-level qualified rule's
# prelude is consumed as component values up to the first top-level '{';
# '[' and '(' open simple blocks that run to their matching closer (or
# EOF) and swallow '{' '}' ';'.  A rule is "dropped" here iff its prelude
# is empty, or it reaches EOF without a '{}' block (parse error: no
# rule), or its prelude holds a ';' token or a '{}' block whose enclosing
# blocks are ONLY '[' blocks (top level included).  None of those can
# ever be a valid selector: the attribute-selector grammar inside '[...]'
# has no ';' or '{}' block, and a top-level ';' is never selector syntax.
# A ';' or '{' inside a string or url() token is NOT counted
# ('[a="{;"]' is a valid attribute selector), and neither is one with a
# '(' among its enclosing blocks: ':is()' / ':where()' take a forgiving
# selector list that silently discards the bad item, so
# ':is(a,[;])' is a valid selector.  Invalid-input over-catch by
# construction: the oracle compares token streams, the browser never sees
# the rule.  Nightly-shape units:
#   "[;}--a:b:b]{;;]}{;c}" -> "[;}--a:b:b]{]}{c}" (the '[...]' prelude
#     holds ';'; then a rule with an EMPTY prelude)
#   "2[/r{;b;}o;--y:t){;m0}" -> "2[/r{;b;}o;--y:t){m0}" (the '[' never
#     closes: everything to EOF is prelude, no rule block at all)
#
# Rules (fail closed on any parse doubt):
#   - Input and output split into the SAME number of top-level rules with
#     identical text between them: the edit moves no rule boundary, glues
#     no dropped rule onto a live one, and exposes no new content.
#   - Every differing rule pair is a qualified rule dropped on BOTH sides
#     (each side parsed on its own); at least one differing pair exists.
#     Any differing at-rule or live rule -> rc 1, including plain
#     minification of a live rule (that stays needs-triage, the safe
#     direction).
#   - Inside a dropped rule the output may differ from the input ONLY by
#     deleted ';' and whitespace characters — all the nightly-shape units
#     show.  A dropped rule is inert whatever it holds, but the narrower
#     sanction keeps a content-changing bug riding this shape filing.
#   - HARD REJECTION, as in is_custom_semi_drop: a deletion inside a quoted
#     string, a url() interior, a comment, or escape content -> rc 1.
#   - CDO/CDC ('<!--' '-->') anywhere -> rc 1 (top-level CDO/CDC handling
#     is not modelled).
#   - Ident-start edge cases fail closed instead of being modelled, so a
#     rule the splitter takes for a qualified rule can never be an
#     at-rule to a browser (an at-rule ends at its first top-level ';',
#     which would make the NEXT rule live and land the edit in it):
#     any non-ASCII character on either side -> rc 1 (non-ASCII digits
#     such as U+0663 are name-start code points in CSS); any '@' outside
#     a string, url() or comment in a changed rule, on either side ->
#     rc 1; any '\' followed by LF, CR or FF outside a string, on either
#     side -> rc 1 (engines disagree on whether '-\<newline>' starts an
#     ident).  The nightly-shape units are pure ASCII with no '@' or '\'.
# Honest boundary: whole-stylesheet semantics, like the oracle itself — a
# rule that reaches EOF without a block is dropped in THIS stylesheet; a
# consumer that concatenates stylesheets textually changes that.  Counter-
# fixtures: a string-held '{;' prelude, a valid '[x]' prelude, a live
# rule edited after a dropped one, a deleted ']' that re-partitions, a
# string-interior edit and a content change inside a dropped rule, the
# same edit nested in an at-rule, a ';' inside ':is([...])', and '@'
# preludes that a browser reads as an at-keyword (non-ASCII digit after
# '-', '-\<LF>' and '-\<CR><LF>', and a plain ASCII '@x ;').
#
# The input side is anchored on the ARTIFACT bytes, not parsed out of the
# message: an input that itself holds "] -> [" or a newline could
# otherwise forge the pair.  The harness prints
# "token-stream violation: [IN] -> [OUT]\n" with %.*s (an ASan ABRT
# report may follow), so the predicate requires the exact prefix built
# from the artifact to occur once, and takes OUT up to the single "]\n"
# after it.  %.*s stops at NUL, so a NUL-bearing artifact can never match
# its truncated message (rc 1); such an artifact is garbage anyway and is
# bucketed by the nonprint test earlier in the '||' chain.
is_dropped_rule_edit() {
  python3 - "$1" "$2" <<'PYEOF'
import sys

try:
    a = open(sys.argv[1], "rb").read().decode("utf-8")
    msg = open(sys.argv[2], "rb").read().decode("utf-8")
except UnicodeDecodeError:
    sys.exit(1)
prefix = "token-stream violation: [" + a + "] -> ["
at = msg.find(prefix)
if at < 0 or at != msg.rfind(prefix):
    sys.exit(1)  # Message does not hold this artifact once, verbatim.
rest = msg[at + len(prefix):]
if rest.count("]\n") == 1:
    b = rest[:rest.index("]\n")]
elif "]\n" not in rest and rest.rstrip("\n").endswith("]"):
    b = rest.rstrip("\n")[:-1]
else:
    sys.exit(1)  # No terminator, or an ambiguous one.
if msg.count("] -> [") != a.count("] -> [") + b.count("] -> [") + 1:
    sys.exit(1)  # Belt and braces: a second oracle pair in the message.
if a == b:
    sys.exit(1)

WS = " \t\n\r\f"
CLOSER = {"(": ")", "[": "]", "{": "}"}


class Doubt(Exception):
    pass


# ASCII ranges only: str.isdigit/isalpha/isalnum accept non-ASCII code
# points, which CSS classifies differently.
def is_digit(c):
    return "0" <= c <= "9"


def is_name_start(c):
    return "a" <= c <= "z" or "A" <= c <= "Z" or c == "_" or ord(c) >= 0x80


def is_name(c):
    return is_name_start(c) or is_digit(c) or c == "-"


def tokenize(s):
    """CSS Syntax 3 tokenizer, reduced to what the rule splitter needs.

    Returns (tokens, masked, region): tokens are (kind, ch, start, end)
    with kind in ws / comment / string / url / open / close / semi / at /
    other; masked[k] is True where a deletion is never sanctioned (string,
    url() and comment interiors, escape content); region[k] is "string",
    "url" or "comment" inside those tokens, else None."""
    n = len(s)
    masked = [False] * (n + 1)
    region = [None] * (n + 1)
    toks = []

    def valid_esc(i):
        return i < n and s[i] == "\\" and (i + 1 >= n or s[i + 1] not in "\n\r\f")

    def escape(i):  # s[i] == '\\' and valid_esc(i); returns (end, char)
        j = i + 1
        if j >= n:
            return j, "�"
        if s[j] in "0123456789abcdefABCDEF":
            k = j
            while k < n and k - j < 6 and s[k] in "0123456789abcdefABCDEF":
                k += 1
            cp = int(s[j:k], 16)
            if k < n and s[k] in WS:
                k += 2 if s[k:k + 2] == "\r\n" else 1
            ch = chr(cp) if 0 < cp <= 0x10FFFF and not 0xD800 <= cp <= 0xDFFF else "�"
            return k, ch
        return j + 1, s[j]

    def name_run(i):  # returns (end, decoded name)
        out = []
        while i < n:
            if valid_esc(i):
                e, ch = escape(i)
                for q in range(i, e):
                    masked[q] = True
                out.append(ch)
                i = e
            elif is_name(s[i]):
                out.append(s[i])
                i += 1
            else:
                break
        return i, "".join(out)

    def starts_ident(i):
        if i >= n:
            return False
        c = s[i]
        if c == "-":
            return i + 1 < n and (is_name_start(s[i + 1]) or s[i + 1] == "-"
                                  or valid_esc(i + 1))
        return is_name_start(c) or valid_esc(i)

    i = 0
    while i < n:
        c = s[i]
        if c in WS:
            e = i
            while e < n and s[e] in WS:
                e += 1
            toks.append(("ws", c, i, e))
            i = e
        elif s.startswith("/*", i):
            e = s.find("*/", i + 2)
            e = n if e < 0 else e + 2
            for q in range(i, e):
                masked[q] = True
                region[q] = "comment"
            toks.append(("comment", c, i, e))
            i = e
        elif c in "'\"":
            j = i + 1
            while j < n:
                if s[j] == c:
                    j += 1
                    break
                if s[j] in "\n\r\f":
                    break  # Bad string: ends before the newline.
                if s[j] == "\\":
                    if s[j + 1:j + 3] == "\r\n":
                        j += 3
                    else:
                        j += 2
                    continue
                j += 1
            j = min(j, n)
            for q in range(i, j):
                masked[q] = True
                region[q] = "string"
            toks.append(("string", c, i, j))
            i = j
        elif c == "@" and starts_ident(i + 1):
            e, _ = name_run(i + 1)
            toks.append(("at", c, i, e))
            i = e
        elif c == "#" and (i + 1 < n and is_name(s[i + 1]) or valid_esc(i + 1)):
            e, _ = name_run(i + 1)
            toks.append(("other", c, i, e))
            i = e
        elif is_name(c) or valid_esc(i):
            e, name = name_run(i)
            if e < n and s[e] == "(":
                if name.lower() == "url" and starts_ident(i):
                    j = e + 1
                    while j < n and s[j] in WS:
                        j += 1
                    if j >= n or s[j] not in "'\"":
                        # url-token: to ')' or EOF; a bad url consumes its
                        # remnants to ')' as well.
                        while j < n and s[j] != ")":
                            j += 2 if valid_esc(j) else 1
                        j = min(j + 1, n)
                        for q in range(i, j):
                            masked[q] = True
                            region[q] = "url"
                        toks.append(("url", c, i, j))
                        i = j
                        continue
                toks.append(("open", "(", i, e + 1))  # Function token.
                i = e + 1
            else:
                toks.append(("other", c, i, e))
                i = e
        elif c in "([{":
            toks.append(("open", c, i, i + 1))
            i += 1
        elif c in ")]}":
            toks.append(("close", c, i, i + 1))
            i += 1
        elif c == ";":
            toks.append(("semi", c, i, i + 1))
            i += 1
        else:
            if c == "\\" and i + 1 < n:
                masked[i + 1] = True  # Delim '\' before a newline.
            toks.append(("other", c, i, i + 1))
            i += 1
    return toks, masked, region


def step(stack, t):
    kind, ch = t[0], t[1]
    if kind == "open":
        stack.append(ch)
    elif kind == "close" and stack and CLOSER[stack[-1]] == ch:
        stack.pop()
    # Any other closer is a preserved token, not a block end.


def split(s):
    """Top-level rule list per CSS Syntax 3 'consume a stylesheet'.

    Returns (rules, gaps): rules are (kind, dropped, start, end); gaps
    are the inter-rule texts (whitespace and comments)."""
    if "<!--" in s or "-->" in s:
        raise Doubt()
    if any(ord(c) >= 0x80 for c in s):
        raise Doubt()  # Non-ASCII: ident-start rules not modelled.
    toks, masked, region = tokenize(s)
    for k, c in enumerate(s):
        if (c == "\\" and region[k] != "string" and k + 1 < len(s)
                and s[k + 1] in "\n\r\f"):
            raise Doubt()  # '\<newline>': engines disagree on ident start.

    rules, gaps = [], []
    p, gap_start = 0, 0
    while p < len(toks):
        t = toks[p]
        if t[0] in ("ws", "comment"):
            p += 1
            continue
        gaps.append(s[gap_start:t[2]])
        start = t[2]
        stack = []
        if t[0] == "at":
            p += 1
            while p < len(toks):
                t = toks[p]
                p += 1
                if not stack and t[0] == "semi":
                    break
                opens_block = not stack and t[0] == "open" and t[1] == "{"
                step(stack, t)
                if opens_block:
                    while p < len(toks) and stack:  # The at-rule block.
                        step(stack, toks[p])
                        p += 1
                    break
            kind, dropped = "at", False
        else:
            dropped = has_content = has_block = False
            while p < len(toks):
                t = toks[p]
                if not stack and t[0] == "open" and t[1] == "{":
                    has_block = True
                    stack.append("{")
                    p += 1
                    while p < len(toks) and stack:  # The rule block.
                        step(stack, toks[p])
                        p += 1
                    break
                only_attr = all(o == "[" for o in stack)
                if only_attr and (t[0] == "semi" or (t[0] == "open" and t[1] == "{")):
                    dropped = True
                if t[0] not in ("ws", "comment"):
                    has_content = True
                step(stack, t)
                p += 1
            if not has_block or not has_content:
                dropped = True
            kind = "qualified"
        end = toks[p - 1][3]
        rules.append((kind, dropped, start, end))
        gap_start = end
    gaps.append(s[gap_start:])
    return rules, gaps, masked, region


def has_bare_at(s, region, start, end):
    # An '@' outside a string, url() or comment: a browser may read the
    # rule as an at-rule that ends at its first top-level ';'.
    return any(s[k] == "@" and region[k] is None for k in range(start, end))


try:
    ra, ga, ma, za = split(a)
    rb, gb, _, zb = split(b)
except (Doubt, ValueError, IndexError):
    sys.exit(1)
if len(ra) != len(rb) or ga != gb:
    sys.exit(1)  # Partition moved, or text between rules changed.

edited = 0
for (ka, da, sa, ea), (kb, db, sb, eb) in zip(ra, rb):
    ta, tb = a[sa:ea], b[sb:eb]
    if ta == tb:
        continue
    if ka != "qualified" or kb != "qualified" or not da or not db:
        sys.exit(1)  # A live rule or an at-rule changed.
    if has_bare_at(a, za, sa, ea) or has_bare_at(b, zb, sb, eb):
        sys.exit(1)  # Possible at-keyword the splitter did not see.
    # Deletion-only alignment: the output rule is the input rule minus
    # unmasked ';' and whitespace characters.
    i = j = 0
    while i < len(ta):
        if j < len(tb) and ta[i] == tb[j]:
            i += 1
            j += 1
            continue
        if ta[i] in ";" + WS and not ma[sa + i]:
            i += 1
            continue
        sys.exit(1)
    if j != len(tb):
        sys.exit(1)
    edited += 1
sys.exit(0 if edited else 1)
PYEOF
}

# --- classification loop -------------------------------------------------
known_rejoin=0
known_token=0
stale=0
triage=0

classify_dir() {  # $1=replay bin $2=artifact dir $3=findings md out $4=detail md out
  local REPLAY="$1" ART_DIR="$2" OUT="$3" DETAIL="$4"
  local triage_idempotence=0 triage_token=0 triage_other=0
  # APPEND semantics (#1176 re-review): the caller owns truncation. The
  # workflow truncates $FINDINGS at step start, then writes its own
  # entries (replay-floor red, fuzzer campaign failure) BEFORE invoking
  # this classifier — truncating here wiped them, and an empty findings
  # file is the auto-close signal: the gate died on exactly the nights it
  # was built for. Create-if-absent only guarantees the file exists.
  [[ -e "$OUT" ]] || : > "$OUT"
  [[ -e "$DETAIL" ]] || : > "$DETAIL"
  local artifact name stderr_file rc oracle nonprint oracle_desc
  shopt -s nullglob
  for artifact in "${ART_DIR}"/crash-* "${ART_DIR}"/oom-* "${ART_DIR}"/timeout-*; do
    name="$(basename "$artifact")"
    oracle_desc=""
    stderr_file="$(mktemp)"
    "$REPLAY" "$artifact" >/dev/null 2>"$stderr_file"
    rc=$?
    oracle=""
    # A harness oracle ends in std::abort(). Under ASAN_OPTIONS=handle_abort=1
    # that abort prints "ERROR: AddressSanitizer: ABRT", which is not a
    # sanitizer finding: only an ASan report of another kind, or a UBSan
    # "runtime error:", counts as one. An ABRT with no oracle message still
    # lands in the unclassified bucket below.
    if grep -E "ERROR: AddressSanitizer: |runtime error:" "$stderr_file" |
       grep -qv "ERROR: AddressSanitizer: ABRT"; then
      oracle="sanitizer"
    elif grep -q "idempotence violation" "$stderr_file"; then
      oracle="idempotence"
    elif grep -q "token-stream violation" "$stderr_file"; then
      oracle="token-stream"
    elif [[ $rc -eq 0 ]]; then
      oracle="clean"
    else
      oracle="unknown-rc${rc}"
    fi
    nonprint="$(garbage_bytes "$artifact")"

    case "$oracle" in
      clean)
        stale=$((stale + 1)) ;;
      idempotence)
        if [[ "$nonprint" -gt 0 ]]; then
          known_rejoin=$((known_rejoin + 1))
        else
          oracle_desc="strict idempotence oracle on NON-garbage input — possible valid-CSS non-idempotence (new)"
          triage_idempotence=$((triage_idempotence + 1))
          triage=$((triage + 1))
        fi ;;
      token-stream)
        if [[ "$nonprint" -gt 0 ]] || is_unterminated_url "$artifact" ||
           is_ws_only_diff "$artifact" "$stderr_file" ||
           is_custom_semi_drop "$artifact" "$stderr_file" ||
           is_dropped_rule_edit "$artifact" "$stderr_file"; then
          known_token=$((known_token + 1))
        else
          oracle_desc="token-stream oracle on NON-garbage input — possible valid-CSS served-bytes corruption (new; the disclosed collapse reorder/dedup over-catches are the only known false-positive shapes)"
          triage_token=$((triage_token + 1))
          triage=$((triage + 1))
        fi ;;
      *)
        oracle_desc="${oracle} — memory-safety or unclassified failure (never a known-find class)"
        triage_other=$((triage_other + 1))
        triage=$((triage + 1)) ;;
    esac

    rm -f "$stderr_file"

    if [[ -n "$oracle_desc" ]]; then
      {
        echo "### \`${name}\` — ${oracle_desc}"
        echo
      } >> "$DETAIL"
    fi
  done

  echo "css-fuzz triage: ${triage} needs-triage, ${known_rejoin} known-rejoin-class, ${known_token} known-token-overcatch, ${stale} stale/clean"
  if [[ "$triage" -gt 0 ]]; then
    {
      echo "### ${triage} unit(s) need triage${GITHUB_SHA:+ on \`${GITHUB_SHA}\`}"
      echo
      [[ "$triage_other" -gt 0 ]] && echo "- ${triage_other}: sanitizer report or unclassified failure (never a known-find class)"
      [[ "$triage_idempotence" -gt 0 ]] && echo "- ${triage_idempotence}: idempotence oracle on input that is not garbage"
      [[ "$triage_token" -gt 0 ]] && echo "- ${triage_token}: token-stream oracle on input that is not garbage"
      echo
      echo "_$((known_rejoin + known_token)) further artifact(s) matched the audit-documented known-find classes (garbage rejoin: ${known_rejoin}; token-oracle invalid-input over-catches: ${known_token}) and are NOT re-filed here; ${stale} artifact(s) replayed clean (stale). See the run summary for the full count and the \`css-fuzz-evidence\` artifact (encrypted to the maintainers' key) for every crash unit and the per-unit list._"
      echo
    } >> "$OUT"
  fi
}

# --- self-test -------------------------------------------------------------
# Fixtures + a mock replay (filename -> oracle line); asserts each fixture's
# bucket WITHOUT depending on oracle behavior. The terminated-url and UTF-8
# fixtures are the #1176-review regression tests: the broken predicates
# bucketed both as known/expected, silently swallowing the #1158-class.
self_test() {
  local tmp fails=0
  tmp="$(mktemp -d)"
  trap 'rm -rf "$tmp"' RETURN
  mkdir -p "$tmp/artifacts"

  printf 'a{background:url(foo.png);color:red}' > "$tmp/artifacts/crash-terminated"
  printf 'a{background:url(foo'                 > "$tmp/artifacts/crash-unterminated"
  printf 'a{b:\xff\xfe\xff}'                    > "$tmp/artifacts/crash-garbage"
  printf "a{content:'caf\xc3\xa9'}"             > "$tmp/artifacts/crash-utf8"
  printf 'x:\x00\x01'                           > "$tmp/artifacts/crash-sanitizer"
  # handle_abort=1: an oracle abort is also printed as an ASan ABRT report.
  # It buckets by its oracle message; an ABRT with no oracle message, and a
  # real ASan report next to an oracle message, stay needs-triage.
  printf 'a{b:\xff\x00}'                        > "$tmp/artifacts/crash-abrtgarbage"
  printf 'a{b:c}'                               > "$tmp/artifacts/crash-abrtonly"
  printf 'a{b:\xff\x01}'                        > "$tmp/artifacts/crash-abrtheap"
  # Escape-glue over-catch: printable, backslash, whitespace-only diff.
  printf '0\\;\n00\\;\n00..'                > "$tmp/artifacts/crash-escapeglue"
  # Counter-fixture: backslash present but token CONTENT changes — must
  # stay needs-triage (real-corruption shape).
  printf 'a{--x:\\/*y*/;b:c}'                   > "$tmp/artifacts/crash-realcatch"
  # Semantic whitespace deletion with a backslash present (review's
  # demonstrated slip): escape content is NOT in the space-removal set
  # at the removed run, so it must stay needs-triage.
  printf 'a{--x:a b;width:1\\/2}'               > "$tmp/artifacts/crash-wscorrupt"
  # Escaped whitespace is CONTENT (#1154's class): a removed run
  # directly after a backslash must stay needs-triage.
  printf 'a{b:c\\ d}'                           > "$tmp/artifacts/crash-wsescape"
  # String-interior ws deletion with a set-char neighbor: inside a
  # string every ws diff is corruption — must stay needs-triage even
  # though ';' is in the removal set.
  printf "a{content:'; x'}"                       > "$tmp/artifacts/crash-strsemi"
  # Custom-region ';'-drop (run 30913256122, crash-dc9b2139): the ONLY
  # diff is a ';' deleted before '}' inside a '--' declaration — the
  # disclosed invalid-input over-catch, buckets known_token.
  printf 'a{pad:l(x);--z:[;}}x'                  > "$tmp/artifacts/crash-custsemi"
  # Counter-fixture: the same ';'-before-'}' deletion WITHOUT a custom
  # opener in scope — must stay needs-triage.
  printf 'a{b:c;;}'                               > "$tmp/artifacts/crash-semireal"
  # The run-30947209282 class (4 artifacts): ';'-drop inside a '{...}'
  # group in a custom value inside an unclosed-paren context — the '{'
  # must not cut the '--' scan-back.  All four bucket known_token.
  printf '/(;--::{Y;}}'                           > "$tmp/artifacts/crash-custbrace1"
  printf ';S}0/(;--::{c;}I'                       > "$tmp/artifacts/crash-custbrace2"
  printf ';}(;--::{c;}I'                          > "$tmp/artifacts/crash-custbrace3"
  # ...including a leading plain ';}'->'}' trim in the same artifact
  # (the oracle's inherent sanction) alongside the custom drop.
  printf ';}:SYYYYYYYYYYYYYYYYYYYYYYYYYYYYYYYYY(;--::{c;} ' > "$tmp/artifacts/crash-custbrace4"
  # Counter-fixtures (stay needs-triage): the same deletion inside a
  # nested block with no custom anywhere; a custom property elsewhere
  # in the artifact but the drop in a nested block; a ';' deletion with
  # a custom opener but NOT before '}'.
  printf 'a{b:{c;}}'                              > "$tmp/artifacts/crash-seminested"
  printf 'a{--x:v;b:{c;}}'                        > "$tmp/artifacts/crash-semifar"
  printf 'a{--x:c;;d}'                            > "$tmp/artifacts/crash-semimid"
  # Sanctioned-noise tolerance (run 30983672391): the custom ';'-drop
  # riding with the oracle's OTHER sanctioned diff classes must bucket:
  # the minimized repro (';'-after-'{' trim + custom site), the exact
  # crash-42adb26b bytes (leading plain trim + ws collapse + custom
  # drop), and a ws-run removal before ';' + custom drop (the
  # crash-210129bf hunk shape).
  printf 'x{;--r:[;}}'                            > "$tmp/artifacts/crash-semimin"
  printf ';}:S0-\r/(;--::{c;}I'                   > "$tmp/artifacts/crash-semilead"
  printf 'a{b:rever\n\n\n;--r:[;}}'               > "$tmp/artifacts/crash-semicollapse"
  # Counter-fixtures (stay needs-triage): a hard-rejection class riding
  # a legitimate custom site — string-interior ws deletion, url()
  # interior ws deletion, a content change — and a ';' dropped after an
  # ESCAPED '{' (content, not a block start: the class-3 guard).
  printf "a{content:'; x';--z:[;}}"               > "$tmp/artifacts/crash-semistr"
  printf 'a{background:url(a; b.png);--z:[;}}'    > "$tmp/artifacts/crash-semiurl"
  printf 'a{--z:[;}};b:cx}'                       > "$tmp/artifacts/crash-semicontent"
  printf 'a{b:\\{;c};--z:[;}}'                    > "$tmp/artifacts/crash-semiesc"
  # Dropped-rule edit (is_dropped_rule_edit): the two nightly-shape units
  # — a '[...]' prelude holding ';' plus an empty-prelude rule, and an
  # unclosed '[' that runs to EOF — bucket known_token.
  printf '[;}--a:b:b]{;;]}{;c}'                   > "$tmp/artifacts/crash-droprule1"
  printf '2[/r{;b;}o;--y:t){;m0}'                 > "$tmp/artifacts/crash-droprule2"
  # Counter-fixtures (stay needs-triage): a string-held '{;' is a VALID
  # attribute selector; a valid '[x]' prelude (the leading ';'-after-'{'
  # trim is is_custom_semi_drop's class 3, but the second ';' is neither
  # after '{' nor before '}' and there is no custom anchor, so no class
  # sanctions it); a live rule edited after a dropped one; a deleted ']'
  # that lets the '[' swallow the next rule (rule count changes); a
  # string-interior edit inside a dropped rule; the same edit nested in
  # an at-rule; a content change inside a dropped rule; and a ';' inside
  # ':is([...])', whose forgiving list keeps the selector valid.
  printf '[a="{;"]{b:c;;d}'                       > "$tmp/artifacts/crash-dropstrsel"
  printf '[x]{;;b}'                               > "$tmp/artifacts/crash-dropvalid"
  printf '[;}x]{;;y}a{b:c}'                       > "$tmp/artifacts/crash-droplive"
  printf '[;}x]{;y}a{b:c}'                        > "$tmp/artifacts/crash-droppart"
  printf "[;}x]{content:'; z'}"                   > "$tmp/artifacts/crash-dropstr"
  printf '@media x{[;}y]{;;z}}'                   > "$tmp/artifacts/crash-dropat"
  printf '[;}x]{;;y}'                             > "$tmp/artifacts/crash-dropcontent"
  printf ':is(a,[;]){;;b}'                        > "$tmp/artifacts/crash-dropforgive"
  # Counter-fixtures (stay needs-triage): an '@' prelude that a browser
  # reads as an at-keyword, so the at-rule ends at the ';' and the edit
  # lands in the LIVE rule after it.  U+0663 (a non-ASCII digit, bytes
  # d9 a3) is a name-start code point in CSS, so '@-<U+0663>x' is an
  # at-keyword; valid UTF-8 is not garbage, so these reach the
  # predicates.  Same for '-\<LF>' and '-\<CR><LF>' (an ident start in
  # one engine), and for a plain ASCII '@x ;'.
  printf '@-\xd9\xa3x ; a b{color:red}'           > "$tmp/artifacts/crash-atdigit1"
  printf '@-\xd9\xa3x ; d e{x:y;z:w}'             > "$tmp/artifacts/crash-atdigit2"
  printf '@-\n\xd9\xa3x ;\nc{margin:1px 2px;top:0}' > "$tmp/artifacts/crash-atdigit3"
  printf '@-\\\n ;a b{color:red}'                > "$tmp/artifacts/crash-atbslf"
  printf '@-\\\r\n ;a b{color:red}'             > "$tmp/artifacts/crash-atbscrlf"
  printf '@x ; a b{c:d}'                          > "$tmp/artifacts/crash-atascii"
  # The input side is anchored on the artifact bytes.  Positive: a
  # multi-line dropped-rule edit (';' and LF deleted inside the block of
  # a '[...]'-with-';' prelude) buckets known_token.  Counter-fixtures
  # (stay needs-triage): an input whose first line holds "] -> [" (with
  # the one-line parse it forged the pair a="x;", b="x"; now OUT has two
  # "]<LF>" candidates and is ambiguous); a message whose input is not
  # the artifact; and an output holding "]<LF>" (ambiguous terminator).
  printf '[;}x]{;\nc}'                           > "$tmp/artifacts/crash-dropmultiline"
  printf 'x;] -> [x]\na b{color:red}'            > "$tmp/artifacts/crash-forgepair"
  printf '[;}y]{;;z}'                             > "$tmp/artifacts/crash-artmismatch"
  printf '[;}x]\n{;;y}'                          > "$tmp/artifacts/crash-ambigterm"

  cat > "$tmp/replay-mock" <<'EOF'
#!/bin/bash
case "$(basename "$1")" in
  crash-terminated|crash-unterminated)
    echo "token-stream violation: [x] -> [y]" >&2; exit 134 ;;
  crash-garbage|crash-utf8)
    echo "idempotence violation: [x] -> [y] -> [z]" >&2; exit 134 ;;
  crash-sanitizer)
    echo "ERROR: AddressSanitizer: heap-buffer-overflow" >&2; exit 1 ;;
  crash-abrtgarbage)
    echo "idempotence violation: [x] -> [y] -> [z]" >&2
    echo "==1==ERROR: AddressSanitizer: ABRT on unknown address 0x1" >&2; exit 1 ;;
  crash-abrtonly)
    echo "==1==ERROR: AddressSanitizer: ABRT on unknown address 0x1" >&2; exit 1 ;;
  crash-abrtheap)
    echo "==1==ERROR: AddressSanitizer: heap-use-after-free on address 0x1" >&2
    echo "idempotence violation: [x] -> [y] -> [z]" >&2; exit 1 ;;
  crash-escapeglue)
    printf 'token-stream violation: [0\\;\n00\\;\n00..] -> [0\\;00\\;00..]\n' >&2; exit 134 ;;
  crash-realcatch)
    echo "token-stream violation: [a{--x:\\/*y*/;b:c}] -> [a{--x:\\;b:c}]" >&2; exit 134 ;;
  crash-wscorrupt)
    echo "token-stream violation: [a{--x:a b;width:1\\/2}] -> [a{--x:ab;width:1\\/2}]" >&2; exit 134 ;;
  crash-wsescape)
    echo "token-stream violation: [a{b:c\\ d}] -> [a{b:c\\d}]" >&2; exit 134 ;;
  crash-strsemi)
    echo "token-stream violation: [a{content:'; x'}] -> [a{content:';x'}]" >&2; exit 134 ;;
  crash-custsemi)
    echo "token-stream violation: [a{pad:l(x);--z:[;}}x] -> [a{pad:l(x);--z:[}}x]" >&2; exit 134 ;;
  crash-semireal)
    echo "token-stream violation: [a{b:c;;}] -> [a{b:c;}]" >&2; exit 134 ;;
  crash-custbrace1)
    echo "token-stream violation: [/(;--::{Y;}}] -> [/(;--::{Y}}]" >&2; exit 134 ;;
  crash-custbrace2)
    echo "token-stream violation: [;S}0/(;--::{c;}I] -> [;S}0/(;--::{c}I]" >&2; exit 134 ;;
  crash-custbrace3)
    echo "token-stream violation: [;}(;--::{c;}I] -> [;}(;--::{c}I]" >&2; exit 134 ;;
  crash-custbrace4)
    echo "token-stream violation: [;}:SYYYYYYYYYYYYYYYYYYYYYYYYYYYYYYYYY(;--::{c;} ] -> [}:SYYYYYYYYYYYYYYYYYYYYYYYYYYYYYYYYY(;--::{c} ]" >&2; exit 134 ;;
  crash-seminested)
    echo "token-stream violation: [a{b:{c;}}] -> [a{b:{c}}]" >&2; exit 134 ;;
  crash-semifar)
    echo "token-stream violation: [a{--x:v;b:{c;}}] -> [a{--x:v;b:{c}}]" >&2; exit 134 ;;
  crash-semimid)
    echo "token-stream violation: [a{--x:c;;d}] -> [a{--x:c;d}]" >&2; exit 134 ;;
  crash-semimin)
    echo "token-stream violation: [x{;--r:[;}}] -> [x{--r:[}}]" >&2; exit 134 ;;
  crash-semilead)
    printf 'token-stream violation: [;}:S0-\r/(;--::{c;}I] -> [}:S0- /(;--::{c}I]\n' >&2; exit 134 ;;
  crash-semicollapse)
    printf 'token-stream violation: [a{b:rever\n\n\n;--r:[;}}] -> [a{b:rever;--r:[}}]\n' >&2; exit 134 ;;
  crash-semistr)
    echo "token-stream violation: [a{content:'; x';--z:[;}}] -> [a{content:';x';--z:[}}]" >&2; exit 134 ;;
  crash-semiurl)
    echo "token-stream violation: [a{background:url(a; b.png);--z:[;}}] -> [a{background:url(a;b.png);--z:[}}]" >&2; exit 134 ;;
  crash-semicontent)
    echo "token-stream violation: [a{--z:[;}};b:cx}] -> [a{--z:[}};b:cy}]" >&2; exit 134 ;;
  crash-semiesc)
    printf 'token-stream violation: [a{b:\\{;c};--z:[;}}] -> [a{b:\\{c};--z:[}}]\n' >&2; exit 134 ;;
  crash-droprule1)
    echo "token-stream violation: [[;}--a:b:b]{;;]}{;c}] -> [[;}--a:b:b]{]}{c}]" >&2; exit 134 ;;
  crash-droprule2)
    echo "token-stream violation: [2[/r{;b;}o;--y:t){;m0}] -> [2[/r{;b;}o;--y:t){m0}]" >&2; exit 134 ;;
  crash-dropstrsel)
    echo "token-stream violation: [[a=\"{;\"]{b:c;;d}] -> [[a=\"{;\"]{b:c;d}]" >&2; exit 134 ;;
  crash-dropvalid)
    echo "token-stream violation: [[x]{;;b}] -> [[x]{b}]" >&2; exit 134 ;;
  crash-droplive)
    echo "token-stream violation: [[;}x]{;;y}a{b:c}] -> [[;}x]{y}a{b:d}]" >&2; exit 134 ;;
  crash-droppart)
    echo "token-stream violation: [[;}x]{;y}a{b:c}] -> [[;}x{y}a{b:c}]" >&2; exit 134 ;;
  crash-dropstr)
    echo "token-stream violation: [[;}x]{content:'; z'}] -> [[;}x]{content:';z'}]" >&2; exit 134 ;;
  crash-dropat)
    echo "token-stream violation: [@media x{[;}y]{;;z}}] -> [@media x{[;}y]{z}}]" >&2; exit 134 ;;
  crash-dropcontent)
    echo "token-stream violation: [[;}x]{;;y}] -> [[;}x]{z}]" >&2; exit 134 ;;
  crash-atdigit1)
    printf 'token-stream violation: [@-\xd9\xa3x ; a b{color:red}] -> [@-\xd9\xa3x ;ab{color:red}]\n' >&2; exit 134 ;;
  crash-atdigit2)
    printf 'token-stream violation: [@-\xd9\xa3x ; d e{x:y;z:w}] -> [@-\xd9\xa3x ;de{x:yz:w}]\n' >&2; exit 134 ;;
  crash-atdigit3)
    printf 'token-stream violation: [@-\n\xd9\xa3x ;\nc{margin:1px 2px;top:0}] -> [@-\xd9\xa3x ;c{margin:1px2px;top:0}]\n' >&2; exit 134 ;;
  crash-atbslf)
    printf 'token-stream violation: [@-\\\n ;a b{color:red}] -> [@-\\\n ;ab{color:red}]\n' >&2; exit 134 ;;
  crash-atbscrlf)
    printf 'token-stream violation: [@-\\\r\n ;a b{color:red}] -> [@-\\\r\n ;ab{color:red}]\n' >&2; exit 134 ;;
  crash-atascii)
    echo "token-stream violation: [@x ; a b{c:d}] -> [@x ;ab{c:d}]" >&2; exit 134 ;;
  crash-dropmultiline)
    printf 'token-stream violation: [[;}x]{;\nc}] -> [[;}x]{c}]\n' >&2; exit 134 ;;
  crash-forgepair)
    printf 'token-stream violation: [x;] -> [x]\na b{color:red}] -> [x;] -> [x]\nab{color:red}]\n' >&2; exit 134 ;;
  crash-artmismatch)
    echo "token-stream violation: [[;}x]{;;y}] -> [[;}x]{y}]" >&2; exit 134 ;;
  crash-ambigterm)
    printf 'token-stream violation: [[;}x]\n{;;y}] -> [[;}x]\n{y}]\n' >&2; exit 134 ;;
  crash-dropforgive)
    echo "token-stream violation: [:is(a,[;]){;;b}] -> [:is(a,[;]){b}]" >&2; exit 134 ;;
esac
exit 0
EOF
  chmod +x "$tmp/replay-mock"

  check() {  # $1=label $2=expected $3=actual
    if [[ "$2" == "$3" ]]; then
      echo "ok: $1"
    else
      echo "FAIL: $1 — expected [$2], got [$3]" >&2
      fails=$((fails + 1))
    fi
  }

  # Predicate units.
  garbage_bytes "$tmp/artifacts/crash-utf8" > "$tmp/g1"
  check "valid UTF-8 (café) is NOT garbage" "0" "$(cat "$tmp/g1")"
  [[ "$(garbage_bytes "$tmp/artifacts/crash-garbage")" -gt 0 ]]
  check "0xff bytes ARE garbage" "0" "$?"
  is_unterminated_url "$tmp/artifacts/crash-terminated"
  check "terminated url( is NOT unterminated" "1" "$?"
  is_unterminated_url "$tmp/artifacts/crash-unterminated"
  check "url( at EOF IS unterminated" "0" "$?"
  printf 'a{color:red}' > "$tmp/nourl"
  is_unterminated_url "$tmp/nourl"
  check "no url( is NOT unterminated" "1" "$?"

  # End-to-end buckets through the mock replay.
  summary="$(classify_dir "$tmp/replay-mock" "$tmp/artifacts" "$tmp/findings.md" "$tmp/detail.md")"
  echo "$summary"
  check "needs-triage count (terminated + utf8 + sanitizer + abrtonly + abrtheap + realcatch + wscorrupt + wsescape + strsemi + semireal + seminested + semifar + semimid + semistr + semiurl + semicontent + semiesc + dropstrsel + dropvalid + droplive + droppart + dropstr + dropat + dropcontent + dropforgive + atdigit1 + atdigit2 + atdigit3 + atbslf + atbscrlf + atascii + forgepair + artmismatch + ambigterm)" \
    "34" "$(printf '%s' "$summary" | sed -E 's/.*triage: ([0-9]+).*/\1/')"
  check "known_token count (unterminated url + escapeglue + custom semi-drop x8 + dropped-rule edit x3)" \
    "13" "$(printf '%s' "$summary" | sed -E 's/.*, ([0-9]+) known-token-overcatch.*/\1/')"
  check "detail lists crash-terminated" "1" "$(grep -c 'crash-terminated' "$tmp/detail.md")"
  check "detail lists crash-utf8" "1" "$(grep -c 'crash-utf8' "$tmp/detail.md")"
  check "detail lists crash-sanitizer" "1" "$(grep -c 'crash-sanitizer' "$tmp/detail.md")"
  check "known_rejoin count (garbage + abrtgarbage)" \
    "2" "$(printf '%s' "$summary" | sed -E 's/.*, ([0-9]+) known-rejoin-class.*/\1/')"
  check "detail OMITS crash-abrtgarbage (oracle abort under handle_abort=1 is not a sanitizer report)" \
    "0" "$(grep -c 'crash-abrtgarbage' "$tmp/detail.md")"
  check "detail lists crash-abrtonly (ABRT with no oracle message stays triage)" \
    "1" "$(grep -c 'crash-abrtonly' "$tmp/detail.md")"
  check "detail lists crash-abrtheap as sanitizer (a real ASan report wins over an oracle message)" \
    "1" "$(grep -c 'crash-abrtheap.*sanitizer' "$tmp/detail.md")"
  check "detail OMITS crash-unterminated" "0" "$(grep -c 'crash-unterminated' "$tmp/detail.md")"
  check "detail OMITS crash-garbage" "0" "$(grep -c 'crash-garbage' "$tmp/detail.md")"
  check "detail OMITS crash-escapeglue" "0" "$(grep -c 'crash-escapeglue' "$tmp/detail.md")"
  check "detail lists crash-realcatch" "1" "$(grep -c 'crash-realcatch' "$tmp/detail.md")"
  check "detail lists crash-wscorrupt (semantic ws deletion stays triage)" \
    "1" "$(grep -c 'crash-wscorrupt' "$tmp/detail.md")"
  check "detail lists crash-wsescape (escaped-ws deletion stays triage)" \
    "1" "$(grep -c 'crash-wsescape' "$tmp/detail.md")"
  check "detail lists crash-strsemi (string-interior deletion stays triage)" \
    "1" "$(grep -c 'crash-strsemi' "$tmp/detail.md")"
  check "detail OMITS crash-custsemi (custom-region ';'-drop is known)" \
    "0" "$(grep -c 'crash-custsemi' "$tmp/detail.md")"
  check "detail lists crash-semireal (';'-drop without custom opener stays triage)" \
    "1" "$(grep -c 'crash-semireal' "$tmp/detail.md")"
  check "detail OMITS crash-custbrace1 ('{' in custom value does not cut scan-back)" \
    "0" "$(grep -c 'crash-custbrace1' "$tmp/detail.md")"
  check "detail OMITS crash-custbrace2" "0" "$(grep -c 'crash-custbrace2' "$tmp/detail.md")"
  check "detail OMITS crash-custbrace3" "0" "$(grep -c 'crash-custbrace3' "$tmp/detail.md")"
  check "detail OMITS crash-custbrace4 (leading plain trim + custom drop)" \
    "0" "$(grep -c 'crash-custbrace4' "$tmp/detail.md")"
  check "detail lists crash-seminested (nested-block drop, no custom)" \
    "1" "$(grep -c 'crash-seminested' "$tmp/detail.md")"
  check "detail lists crash-semifar (custom elsewhere, drop in nested block)" \
    "1" "$(grep -c 'crash-semifar' "$tmp/detail.md")"
  check "detail lists crash-semimid (';' deletion not before '}')" \
    "1" "$(grep -c 'crash-semimid' "$tmp/detail.md")"
  check "detail OMITS crash-semimin (';'-after-'{' + custom site buckets)" \
    "0" "$(grep -c 'crash-semimin' "$tmp/detail.md")"
  check "detail OMITS crash-semilead (plain trim + ws collapse + custom site)" \
    "0" "$(grep -c 'crash-semilead' "$tmp/detail.md")"
  check "detail OMITS crash-semicollapse (ws-run removal + custom site)" \
    "0" "$(grep -c 'crash-semicollapse' "$tmp/detail.md")"
  check "detail lists crash-semistr (string-interior edit riding a custom site)" \
    "1" "$(grep -c 'crash-semistr' "$tmp/detail.md")"
  check "detail lists crash-semiurl (url-interior edit riding a custom site)" \
    "1" "$(grep -c 'crash-semiurl' "$tmp/detail.md")"
  check "detail lists crash-semicontent (content change riding a custom site)" \
    "1" "$(grep -c 'crash-semicontent' "$tmp/detail.md")"
  check "detail lists crash-semiesc (';' after ESCAPED '{' stays triage)" \
    "1" "$(grep -c 'crash-semiesc' "$tmp/detail.md")"
  check "detail OMITS crash-droprule1 ('[...]' prelude with ';' + empty prelude)" \
    "0" "$(grep -c 'crash-droprule1' "$tmp/detail.md")"
  check "detail OMITS crash-droprule2 (unclosed '[' prelude to EOF)" \
    "0" "$(grep -c 'crash-droprule2' "$tmp/detail.md")"
  check "detail lists crash-dropstrsel (string-held '{;' is a valid selector)" \
    "1" "$(grep -c 'crash-dropstrsel' "$tmp/detail.md")"
  check "detail lists crash-dropvalid (valid '[x]' prelude, live rule edited)" \
    "1" "$(grep -c 'crash-dropvalid' "$tmp/detail.md")"
  check "detail lists crash-droplive (live rule edited after a dropped one)" \
    "1" "$(grep -c 'crash-droplive' "$tmp/detail.md")"
  check "detail lists crash-droppart (deleted ']' re-partitions the rules)" \
    "1" "$(grep -c 'crash-droppart' "$tmp/detail.md")"
  check "detail lists crash-dropstr (string-interior edit in a dropped rule)" \
    "1" "$(grep -c 'crash-dropstr[^a-z]' "$tmp/detail.md")"
  check "detail lists crash-dropat (dropped rule nested in an at-rule)" \
    "1" "$(grep -c 'crash-dropat' "$tmp/detail.md")"
  check "detail lists crash-dropcontent (content change in a dropped rule)" \
    "1" "$(grep -c 'crash-dropcontent' "$tmp/detail.md")"
  check "detail lists crash-dropforgive (';' inside ':is()' stays live)" \
    "1" "$(grep -c 'crash-dropforgive' "$tmp/detail.md")"
  check "crash-atdigit1 (U+0663, valid UTF-8) is NOT garbage" \
    "0" "$(garbage_bytes "$tmp/artifacts/crash-atdigit1")"
  check "detail lists crash-atdigit1 (non-ASCII digit after '@-')" \
    "1" "$(grep -c 'crash-atdigit1' "$tmp/detail.md")"
  check "detail lists crash-atdigit2 (edit lands in the live rule)" \
    "1" "$(grep -c 'crash-atdigit2' "$tmp/detail.md")"
  check "detail lists crash-atdigit3 (newline-split '@-' + U+0663)" \
    "1" "$(grep -c 'crash-atdigit3' "$tmp/detail.md")"
  check "detail lists crash-atbslf ('@-\\<LF>')" \
    "1" "$(grep -c 'crash-atbslf' "$tmp/detail.md")"
  check "detail lists crash-atbscrlf ('@-\\<CR><LF>')" \
    "1" "$(grep -c 'crash-atbscrlf' "$tmp/detail.md")"
  check "detail lists crash-atascii (ASCII at-keyword ends at ';')" \
    "1" "$(grep -c 'crash-atascii' "$tmp/detail.md")"
  check "detail OMITS crash-dropmultiline (multi-line dropped-rule edit)" \
    "0" "$(grep -c 'crash-dropmultiline' "$tmp/detail.md")"
  check "detail lists crash-forgepair (input holding '] -> [' cannot forge the pair)" \
    "1" "$(grep -c 'crash-forgepair' "$tmp/detail.md")"
  check "detail lists crash-artmismatch (message input is not the artifact)" \
    "1" "$(grep -c 'crash-artmismatch' "$tmp/detail.md")"
  check "detail lists crash-ambigterm (output holding ']<LF>' is ambiguous)" \
    "1" "$(grep -c 'crash-ambigterm' "$tmp/detail.md")"

  # The public findings text names no unit and holds no unit bytes: kind
  # and count only.
  check "findings text names no unit" "0" "$(grep -c 'crash-' "$tmp/findings.md")"
  check "findings text has the triage count" "1" "$(grep -c '^### 34 unit(s) need triage' "$tmp/findings.md")"

  # Pre-existing findings content must SURVIVE classify_dir (#1176
  # re-review): the workflow seeds entries (replay-floor red, fuzzer
  # campaign failure) into $FINDINGS before invoking the classifier, and
  # an empty findings file is the auto-close signal — a classifier-side
  # truncation wipes the seed and auto-closes a live issue on a night the
  # campaign never ran.
  printf '### pre-existing entry (must survive)\n' > "$tmp/seeded.md"
  classify_dir "$tmp/replay-mock" "$tmp/artifacts" "$tmp/seeded.md" "$tmp/seeded-detail.md" >/dev/null
  check "pre-existing findings entry survives classify_dir" \
    "1" "$(grep -c 'pre-existing entry' "$tmp/seeded.md")"
  check "surviving file still gets the triage count appended" \
    "1" "$(grep -c 'unit(s) need triage' "$tmp/seeded.md")"

  if [[ "$fails" -eq 0 ]]; then
    echo "classify-css-fuzz-artifacts self-test: all checks passed"
    return 0
  fi
  echo "classify-css-fuzz-artifacts self-test: ${fails} check(s) FAILED" >&2
  return 1
}

if [[ "${1:-}" == "--self-test" ]]; then
  self_test
  exit $?
fi

[[ $# -eq 4 ]] || usage
REPLAY="$1"
ART_DIR="$2"
OUT="$3"
DETAIL="$4"
[[ -x "$REPLAY" ]] || { echo "replay binary not executable: $REPLAY" >&2; usage; }
[[ -d "$ART_DIR" ]] || { echo "artifact dir missing: $ART_DIR" >&2; usage; }

classify_dir "$REPLAY" "$ART_DIR" "$OUT" "$DETAIL"
exit 0
