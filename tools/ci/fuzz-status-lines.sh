#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
#
# fuzz-status-lines.sh - the last N libFuzzer status lines of a fuzz log,
# for a job log or step summary that must never show a unit. A fork-mode
# libFuzzer log can hold a unit's bytes as text: after `INFO: log from the
# inner process:` (a crash that ends the campaign) the child's whole log
# follows, the unit among it, and with -ignore_crashes=1 the parent echoes
# each child line that holds `ERROR:` or `runtime error:`. A unit that
# starts with "#1" would pass a plain `^#[0-9]+` match. So a line is
# printed only when it comes before the inner log, has the status shape
# (`#N: cov: N ft: N corp: N ...`), holds no `ERROR:` or `runtime error:`,
# and consists of letters, digits, spaces and `#:/._-` only.
#
#   fuzz-status-lines.sh LOG [N]   (N defaults to 3)
#   fuzz-status-lines.sh --self-test

set -uo pipefail

status_lines() {
  local log="$1" n="${2:-3}"
  [ -f "$log" ] || return 0
  sed '/^INFO: log from the inner process:/,$d' "$log" |
    grep -E '^#[0-9]+: cov: [0-9]+ ft: [0-9]+ corp: [0-9]+' |
    grep -vE 'ERROR:|runtime error:' |
    grep -E '^[#A-Za-z0-9:/ ._-]+$' |
    tail -n "$n"
  return 0
}

self_test() {
  local tmp fails=0
  tmp="$(mktemp -d)"
  trap 'rm -rf "$tmp"' RETURN
  check() {
    if [ "$2" = "$3" ]; then
      echo "ok: $1"
    else
      echo "FAIL: $1: expected [$2], got [$3]" >&2
      fails=$((fails + 1))
    fi
  }
  cat > "$tmp/log" <<'LOG'
INFO: Running with entropic power schedule (0xFF, 100).
#1: cov: 10 ft: 11 corp: 1 exec/s: 0 oom/timeout/crash: 0/0/0 time: 1s job: 1 dft_time: 0
#2: cov: 12 ft: 13 corp: 2 exec/s: 5 oom/timeout/crash: 0/0/0 time: 2s job: 2 dft_time: 0
#3: cov: 1 ft: 1 corp: 1 SECRET-ECHOED ERROR: AddressSanitizer
#4: cov: 14 ft: 15 corp: 3 exec/s: 6 oom/timeout/crash: 0/0/0 time: 3s job: 3 dft_time: 0
#5: cov: 1 ft: 1 corp: 1 SECRET\x01\x02
INFO: log from the inner process:
#9: cov: 99 ft: 99 corp: 99 SECRET-INNER
#1http://unit.example/SECRET-INNER2
LOG
  local out
  out="$(status_lines "$tmp/log" 3)"
  check "three status lines" "3" "$(printf '%s\n' "$out" | grep -c '^#')"
  check "the last one is the newest status line" "#4: cov: 14 ft: 15 corp: 3 exec/s: 6 oom/timeout/crash: 0/0/0 time: 3s job: 3 dft_time: 0" "$(printf '%s\n' "$out" | tail -1)"
  check "no unit text" "0" "$(printf '%s\n' "$out" | grep -c SECRET)"
  check "nothing from the inner log" "0" "$(printf '%s\n' "$out" | grep -c '^#9')"
  check "tail -1 form" "#4" "$(status_lines "$tmp/log" 1 | cut -d: -f1)"
  check "a missing log prints nothing" "" "$(status_lines "$tmp/missing" 3)"
  if [ "$fails" -eq 0 ]; then
    echo "fuzz-status-lines self-test: all checks passed"
    return 0
  fi
  echo "fuzz-status-lines self-test: ${fails} check(s) FAILED" >&2
  return 1
}

if [ "${1:-}" = --self-test ]; then
  self_test
  exit $?
fi
[ $# -ge 1 ] && [ $# -le 2 ] || { echo "Usage: $0 LOG [N] | --self-test" >&2; exit 2; }
status_lines "$@"
