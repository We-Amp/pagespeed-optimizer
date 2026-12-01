#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
#
# scrub-fuzz-corpus.sh - remove every reproducer from a fuzz corpus before it
# is cached or uploaded. The fuzz lanes publish their grown corpus (a cache
# that pull-request workflows, from forks too, can restore, and for the CSS
# lane an artifact), and a corpus input that passed on an earlier commit can
# crash on this one. So:
#   1. a corpus file named like a unit in CRASH_DIR (libFuzzer names both by
#      the input's SHA-1: crash-<sha1>, oom-, timeout-, leak-, slow-unit-) is
#      removed;
#   2. every remaining corpus file is replayed once through REPLAY_BIN (the
#      harness's deterministic build: its embedded seeds, then the files, in
#      batches), and each one it fails on is removed.
# All output goes to LOG, a file the lanes upload only encrypted; stdout gets
# counts only.
#
#   scrub-fuzz-corpus.sh CORPUS_DIR CRASH_DIR REPLAY_BIN LOG
#   scrub-fuzz-corpus.sh --self-test
#
# Exit 0 when the corpus is safe to publish. Exit 1 when it is not: the
# replay fails on the embedded seeds alone (every file would look like a
# reproducer, so none can be told apart), or the replay binary cannot run.
# The caller then neither caches nor uploads the corpus.

set -uo pipefail

PER_FILE_TIMEOUT="${PER_FILE_TIMEOUT:-60}"
BATCH="${BATCH:-256}"

scrub() {
  local corpus="$1" crashes="$2" replay="$3" log="$4"
  : > "$log"
  [ -d "$corpus" ] || { echo "scrub: no corpus directory"; return 0; }
  [ -x "$replay" ] || { echo "scrub: replay binary not executable" | tee -a "$log"; return 1; }

  local by_name=0 by_replay=0 kept=0 f name
  if [ -d "$crashes" ]; then
    while IFS= read -r -d '' f; do
      name="$(basename "$f")"
      name="${name#crash-}"; name="${name#oom-}"; name="${name#timeout-}"
      name="${name#leak-}"; name="${name#slow-unit-}"
      if [ -e "${corpus}/${name}" ]; then
        rm -f "${corpus}/${name}"
        echo "removed ${name}: same input as $(basename "$f")" >> "$log"
        by_name=$((by_name + 1))
      fi
    done < <(find "$crashes" -type f \( -name 'crash-*' -o -name 'oom-*' -o -name 'timeout-*' \
      -o -name 'leak-*' -o -name 'slow-unit-*' \) -print0)
  fi

  if ! timeout "$PER_FILE_TIMEOUT" "$replay" >> "$log" 2>&1; then
    echo "scrub: the replay fails on its embedded seeds alone; the corpus cannot be checked" | tee -a "$log"
    return 1
  fi
  # In batches (one process per batch); a batch that fails is replayed file
  # by file to find the files it fails on.
  local -a files=()
  while IFS= read -r -d '' f; do files+=("$f"); done < <(find "$corpus" -type f -print0)
  local i n=${#files[@]}
  for ((i = 0; i < n; i += BATCH)); do
    local -a batch=("${files[@]:i:BATCH}")
    if timeout "$((PER_FILE_TIMEOUT * ${#batch[@]}))" "$replay" "${batch[@]}" >> "$log" 2>&1; then
      kept=$((kept + ${#batch[@]}))
      continue
    fi
    for f in "${batch[@]}"; do
      if timeout "$PER_FILE_TIMEOUT" "$replay" "$f" >> "$log" 2>&1; then
        kept=$((kept + 1))
      else
        echo "removed $(basename "$f"): the replay fails on it" >> "$log"
        rm -f "$f"
        by_replay=$((by_replay + 1))
      fi
    done
  done
  echo "scrub: kept ${kept}, removed ${by_name} named like a unit and ${by_replay} the replay fails on"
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
  has() { if [ -e "$tmp/corpus/$1" ]; then echo yes; else echo no; fi; }
  # A mock replay: fails on a file holding "BAD", or on every call while
  # $tmp/seeds-red exists.
  cat > "$tmp/replay" <<'MOCK'
#!/usr/bin/env bash
[ -e "$(dirname "$0")/seeds-red" ] && { echo "seed floor red"; exit 1; }
for f in "$@"; do
  if grep -q BAD "$f"; then echo "ERROR: oracle on $f"; exit 1; fi
done
exit 0
MOCK
  chmod +x "$tmp/replay"
  mkdir -p "$tmp/corpus" "$tmp/crashes"
  echo good > "$tmp/corpus/aaaa"
  echo good > "$tmp/corpus/bbbb"
  echo BAD > "$tmp/corpus/cccc"
  echo good > "$tmp/corpus/dddd"
  local k
  for k in 1 2 3 4 5; do echo good > "$tmp/corpus/ok$k"; done
  echo x > "$tmp/crashes/crash-bbbb"
  echo x > "$tmp/crashes/timeout-dddd"
  local out rc
  out="$(BATCH=3 scrub "$tmp/corpus" "$tmp/crashes" "$tmp/replay" "$tmp/log")"
  rc=$?
  check "a clean scrub exits 0" "0" "$rc"
  check "an input that passes stays" "yes" "$(has aaaa)"
  check "every passing input in a failing batch stays" "6" "$(find "$tmp/corpus" -type f | wc -l | tr -d ' ')"
  check "a corpus file named like a crash unit is removed" "no" "$(has bbbb)"
  check "a corpus file named like a timeout unit is removed" "no" "$(has dddd)"
  check "a corpus file the replay fails on is removed" "no" "$(has cccc)"
  check "stdout has counts only" "0" "$(printf '%s' "$out" | grep -c 'ERROR')"
  check "the log has the replay output" "yes" "$(if grep -q 'ERROR: oracle' "$tmp/log"; then echo yes; else echo no; fi)"
  touch "$tmp/seeds-red"
  scrub "$tmp/corpus" "$tmp/crashes" "$tmp/replay" "$tmp/log" >/dev/null
  rc=$?
  check "a red seed replay marks the corpus unsafe" "1" "$rc"
  check "and removes nothing more" "yes" "$(has aaaa)"
  rm -f "$tmp/seeds-red"
  if [ "$fails" -eq 0 ]; then
    echo "scrub-fuzz-corpus self-test: all checks passed"
    return 0
  fi
  echo "scrub-fuzz-corpus self-test: ${fails} check(s) FAILED" >&2
  return 1
}

if [ "${1:-}" = --self-test ]; then
  self_test
  exit $?
fi
[ $# -eq 4 ] || { echo "Usage: $0 CORPUS_DIR CRASH_DIR REPLAY_BIN LOG | --self-test" >&2; exit 2; }
scrub "$@"
