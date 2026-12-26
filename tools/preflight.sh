#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# Run the cheap pull-request checks before pushing a branch.
#
# These are most of the build-free guards CI runs, plus a few for mistakes that
# otherwise show up only in CI or in review. No Bazel, no Docker, no compiler.
# One check needs the network: sbom asks nuget.org for a version, and is NOT_RUN
# when there is no answer.
# Commit first: most checks read the working tree, so an uncommitted fix can hide
# a broken commit. A pass does not replace the tests of the code you changed, nor
# clang-tidy, which needs a build (tools/run-clang-tidy.sh).
#
# Usage:
#   tools/preflight.sh [--base REF] [--jobs N]
#   tools/preflight.sh --list        # each check with its command; a check_*
#                                    # command is a function in this file
#   tools/preflight.sh --self-test   # test this script itself
#
#   --base REF   compare with REF (default origin/main; not fetched for you).
#                In a fork, pass --base upstream/main.
#   --jobs N     checks to run at the same time (default 4, at least 1)
#
# Output: one line per check, in the order of the table below,
#   PASS|FAIL|NOT_RUN|NOTE <check-name> <seconds>s [reason]
# then the output of every FAIL and of every NOTE, then the counts, then exactly
# "PREFLIGHT pass" or "PREFLIGHT fail". NOT_RUN means the check, or part of it,
# did not run here: CI may still fail on it. NOTE is a reminder. Neither fails
# the run. Exit status: 0 pass, 1 fail, 2 bad arguments.
#
# PREFLIGHT_TIMEOUT sets the limit per check in seconds (default 600).

# One check per line: name | tools it needs (comma-separated) | command.
# To add a guard, add a line. A command runs from the repository root in its
# own shell, with $MB (merge base with --base), $WORK (temporary directory) and a
# TMPDIR of its own inside it.
# What follows a # says for --list what a function runs.
# It fails by its exit status; not_run and note (below) report the other two
# results. A line of output that starts with SKIP counts as NOT_RUN.
# shellcheck disable=SC2016  # expanded when the check runs
CHECKS=(
  'uncommitted||check_uncommitted  # git status'
  'whitespace||check_whitespace  # git diff --check'
  'release-note||check_release_note  # tools/ci/check_release_note.sh with base, head and branch'
  'changelog-lint|python3|python3 -I tools/changelog/assemble.py --lint --repo-root "$PWD"'
  'pinned-counts|python3|check_pinned_counts  # tools/ci/pinned_counts_note.py'
  'clang-format||check_clang_format  # clang-format on the files CI checks, and on changed lines elsewhere'
  'license-headers||check_license_headers  # tools/check-license-headers.sh on the changed files'
  'doc-versions||bash tools/ci/check_doc_commands.sh'
  'public-hygiene|python3|bash tools/ci/check-public-hygiene.sh'
  'workflow-shape|python3|bash tools/ci/check-workflow-shape.sh'
  'workflow-permissions|python3|python3 -I tools/ci/check_reusable_permissions.py'
  'ci-rot|python3|python3 tools/ci/check_ci_rot.py'
  'post-merge-nocache||bash tools/ci/test_post_merge_nocache.sh'
  'nuget-keyless|python3|bash tools/ci/test_nuget_rehearsal_keyless.sh'
  'nuget-lane|python3|bash tools/ci/test_nuget_lane_trusted_scripts.sh'
  'health-probe|python3|python3 tools/ci/check_health_probe.py'
  'entrypoint-api||bash tools/ci/check-entrypoint-api-posture.sh'
  'entrypoint-env||bash tools/ci/check-entrypoint-env-parity.sh'
  'nginx-image-env||bash tools/ci/test_nginx_env.sh'
  'abi|python3|python3 tools/ci/check_abi.py'
  'abi-compat|python3|check_abi_compat  # tools/ci/check_abi.py --compat-base, the golden of the base'
  'ipc-version|python3|python3 tools/ci/check_ipc_version.py'
  'js-kernel-files||bash tools/check-js-kernel-membership.sh'
  'html-kernel-files||bash tools/check-html-kernel-membership.sh'
  'sbom|python3|check_sbom  # tools/generate-sbom.py --verify'
  'sbom-cpe|python3|python3 tools/sbom/check-cpe-coverage.py'
  'sbom-images|python3|python3 tools/sbom/check-image-components.py'
  'third-party-notices|python3|python3 tools/sbom/check-third-party-notices.py'
  'ada-pin|python3|python3 tools/sbom/check-ada-pin.py'
  'cve-matcher-pin|python3|check_matcher_pin  # tools/dependency/check-engine-pin.py'
  'cve-data|python3|python3 tools/dependency/validate-deps.py'
  'cve-scan|python3|python3 tools/dependency/cve_scan.py --snapshot tools/dependency/nvd-snapshot.json --severity medium --json "$WORK/cve.json" --fail-on medium'
  'vex|python3|python3 tools/ci/validate-vex.py sbom/'
  'rule-pack-json|python3|python3 -m json.tool packs/edge-seo/pack.example.json /dev/null'
)

set -uo pipefail

# Git exports GIT_DIR and more to its hooks, and they win over -C and the current
# directory. Forget them, so that every git call here finds its own repository.
if ! git_env="$(git rev-parse --local-env-vars)"; then
  echo "git does not work here" >&2
  echo "0 passed, 1 failed, 0 not run, 0 with a note"
  echo "PREFLIGHT fail"
  exit 1
fi
for name in $git_env; do
  unset "$name"
done
# Git status and git diff rewrite the index when a file was touched but not
# changed, and then hold its lock. A run changes nothing and stays out of the way
# of other git commands, also in the scripts that the checks call.
export GIT_OPTIONAL_LOCKS=0
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=diff.autoRefreshIndex GIT_CONFIG_VALUE_0=false

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BASE="origin/main"
JOBS=4
LIMIT="${PREFLIGHT_TIMEOUT:-600}"
MB=""
WORK=""

# ---------------------------------------------------------------------------
# Results a check function can report besides pass and fail
# ---------------------------------------------------------------------------
not_run() { printf 'NOT_RUN %s\n' "$*" > "$RESULT"; exit 0; }
note() { printf 'NOTE %s\n' "$*" > "$RESULT"; exit 0; }
pass() { printf 'PASS %s\n' "$*" > "$RESULT"; exit 0; }

# ---------------------------------------------------------------------------
# Checks that are more than one existing command
# ---------------------------------------------------------------------------

# Every function here writes what git lists to a file first and fails when git
# fails: an empty list must mean "nothing there", never "git broke".

# list_changed FILE: the files changed since the merge base, committed or not,
# that still exist. Each name ends in a NUL, so any name survives.
list_changed() {
  git diff -z --name-only --diff-filter=ACMR "$MB" > "$1" || exit 1
}

# precommit_value HOOK KEY: the quoted value of KEY in the entry of HOOK in
# .pre-commit-config.yaml (the first KEY line after the hook's id line).
precommit_value() {
  awk -v hook="$1" -v key="$2" '
    $1 == "-" && $2 == "id:" { on = ($3 == hook); next }
    on && $1 == key ":" {
      sub(/^[^:]*:[ \t]*/, ""); gsub(/^\047|\047$/, ""); print; exit
    }' .pre-commit-config.yaml
}

# The pinned clang version, as tools/format.sh reads it.
clang_pin() {
  awk '/mirrors-clang-format/ { f = 1; next }
       f && /rev:/ { gsub(/.*rev:[ \t]*v?/, ""); gsub(/[ \t#].*/, ""); print; exit }' \
    .pre-commit-config.yaml
}

check_uncommitted() {
  local n
  git -c core.quotePath=false status --porcelain > "$WORK/status" || exit 1
  [ -s "$WORK/status" ] || exit 0
  head -n 20 "$WORK/status"
  n="$(grep -c . "$WORK/status")"
  note "$n uncommitted path(s): most checks read the working tree, so this result may not hold for the commits"
}

# A conflict marker fails everywhere. A trailing blank fails where the pre-commit
# hook would remove it; its exemptions are byte-exact fixtures and patches. What
# else git calls a whitespace error is a NOTE.
check_whitespace() {
  local hook="" exempt line rc found=0 bad=0 others=0
  local finding='^(.*):[0-9]+: (leftover conflict marker|new blank line at EOF\.|(trailing whitespace|space before tab in indent)(, space before tab in indent)?\.)$'
  grep -qE '^ *- id: trailing-whitespace *$' .pre-commit-config.yaml && hook=yes
  exempt="$(precommit_value trailing-whitespace exclude)"
  git -c core.quotePath=false -c core.whitespace=blank-at-eol,blank-at-eof,space-before-tab \
    diff --check "$MB" HEAD > "$WORK/whitespace"
  rc=$?
  [ "$rc" -ne 0 ] || exit 0
  if [ "$rc" -ne 2 ]; then
    echo "git diff --check failed with status $rc"
    exit 1
  fi
  while IFS= read -r line || [ -n "$line" ]; do
    found=$((found + 1))
    if ! [[ "$line" =~ $finding ]]; then
      echo "not understood: $line"
      bad=1
      continue
    fi
    case "${BASH_REMATCH[2]}" in
      leftover*)
        echo "$line"
        bad=1
        continue
        ;;
      new*)
        echo "note: $line"
        others=$((others + 1))
        continue
        ;;
      trailing*)
        if [ -n "$hook" ] \
          && { [ -z "$exempt" ] || ! grep -qE "$exempt" <<< "${BASH_REMATCH[1]}"; }; then
          echo "$line"
          bad=1
        else
          echo "note: $line"
          others=$((others + 1))
        fi
        ;;
      *)
        echo "note: $line"
        others=$((others + 1))
        ;;
    esac
    # The offending line itself follows.
    IFS= read -r line || true
  done < "$WORK/whitespace"
  [ "$found" -gt 0 ] || { echo "git reported a finding without naming it"; bad=1; }
  [ "$bad" -eq 0 ] || exit 1
  note "$others finding(s) to look at"
}

# As in CI, the branch name goes along: a security entry may land only from a
# landing/ branch.
check_release_note() {
  local branch
  branch="$(git branch --show-current)" || exit 1
  bash tools/ci/check_release_note.sh --base "$MB" --head HEAD --head-ref "$branch" && exit 0
  if [ -z "$branch" ] && bash tools/ci/check_release_note.sh \
    --base "$MB" --head HEAD --head-ref landing/any > /dev/null 2>&1; then
    not_run "detached HEAD, and the verdict depends on the branch name"
  fi
  echo "A waiver in the pull request description is not seen here; to include it,"
  echo "set PR_BODY to that text."
  exit 1
}

check_pinned_counts() {
  python3 -I tools/ci/pinned_counts_note.py --base "$MB" > "$WORK/pins" || exit 1
  [ -s "$WORK/pins" ] || pass "a heuristic: nothing recognised, which is not proof"
  cat "$WORK/pins"
  note "$(grep -c '^[^ ]' "$WORK/pins") pinned number(s) may need an update"
}

# The files CI checks are named by its own scripts and checked whole, as there.
# Other C/C++ files are formatted only by the commit hook, and some are not
# formatted today: there only changed lines count, and only as a NOTE.
check_clang_format() {
  local pin major c cf="" exempt file mode start count args n_in=0 n_out=0 notes=0 bad=0
  list_changed "$WORK/changed"
  git -c core.quotePath=false diff --no-renames --name-status "$MB" HEAD > "$WORK/names" || exit 1
  bash tools/ci/lint-select-scope.sh pull_request "$WORK/names" 0 "$WORK/cc" \
    "$WORK/headers" "$WORK/list" "$MB" > "$WORK/scope" || exit 1
  mode="$(sed -n 's/^FORMAT_MODE=//p' "$WORK/scope")"
  FORMAT_MODE=full bash tools/ci/lint-format-select.sh > "$WORK/formatted-tree" || exit 1
  exempt="$(precommit_value clang-format exclude)"
  : > "$WORK/inside"
  : > "$WORK/outside"
  while IFS= read -r -d '' file; do
    case "$file" in *.c | *.cc | *.cpp | *.cxx | *.h | *.hh | *.hpp | *.hxx) ;; *) continue ;; esac
    if grep -qxF -- "$file" "$WORK/formatted-tree"; then
      printf '%s\0' "$file" >> "$WORK/inside"
      n_in=$((n_in + 1))
    elif [ -z "$exempt" ] || ! grep -qE "$exempt" <<< "$file"; then
      printf '%s\0' "$file" >> "$WORK/outside"
      n_out=$((n_out + 1))
    fi
  done < "$WORK/changed"
  case "$mode" in
    changed) ;;
    full)
      tr '\n' '\0' < "$WORK/formatted-tree" > "$WORK/inside"
      n_in="$(grep -c . "$WORK/formatted-tree")"
      ;;
    *) echo "tools/ci/lint-select-scope.sh gave no FORMAT_MODE"; exit 1 ;;
  esac
  [ $((n_in + n_out)) -gt 0 ] || pass "no changed C/C++ files"

  pin="$(clang_pin)"
  major="${pin%%.*}"
  for c in "clang-format-$major" clang-format \
    "${XDG_CACHE_HOME:-$HOME/.cache}/weamp-clang-format/$pin/venv/bin/clang-format"; do
    if command -v "$c" > /dev/null 2>&1 \
      && grep -qE "version $major\\." <<< "$("$c" --version 2> /dev/null)"; then
      cf="$c"
      break
    fi
  done
  [ -n "$cf" ] || not_run "no clang-format $major; tools/format.sh installs it"
  if [ "$n_in" -gt 0 ] && ! xargs -0 "$cf" --dry-run --Werror < "$WORK/inside"; then
    echo "To fix: tools/format.sh"
    bad=1
  fi

  while IFS= read -r -d '' file; do
    git diff -U0 --no-color --no-ext-diff "$MB" -- ":(literal)$file" > "$WORK/diff" || exit 1
    args=()
    while read -r start count; do
      [ "${count:=1}" -eq 0 ] || args+=("--lines=$start:$((start + count - 1))")
    done < <(sed -nE 's/^@@ -[^ ]+ \+([0-9]+)(,([0-9]+))? @@.*/\1 \3/p' "$WORK/diff")
    [ "${#args[@]}" -gt 0 ] || continue
    "$cf" "${args[@]}" "./$file" > "$WORK/formatted" || exit 1
    if ! cmp -s "$WORK/formatted" "$file"; then
      echo "$file is outside CI's format check; its changed lines are not formatted. To fix:"
      printf '   '
      printf ' %q' "$cf" -i "${args[@]}" "./$file"
      echo
      notes=$((notes + 1))
    fi
  done < "$WORK/outside"
  [ "$bad" -eq 0 ] || exit 1
  [ "$notes" -eq 0 ] || note "$notes file(s) that CI does not check have unformatted changes"
  pass "$n_in whole file(s) as in CI, changed lines of $n_out other(s)"
}

# CI checks every file. The files a branch leaves alone keep their verdict,
# unless the branch changes the check itself.
check_license_headers() {
  local n=0 file
  list_changed "$WORK/changed"
  while IFS= read -r -d '' file; do
    n=$((n + 1))
    if [ "$file" = tools/check-license-headers.sh ]; then
      tools/check-license-headers.sh --all || exit 1
      pass "every file, because the check itself changed"
    fi
  done < "$WORK/changed"
  [ "$n" -gt 0 ] || pass "no changed files; CI checks every file"
  xargs -0 tools/check-license-headers.sh < "$WORK/changed" || exit 1
  pass "$n changed file(s) only; CI checks every file"
}

# CI also compares the matcher files with their source repository, over the
# network. That can only change its mind when the branch changes them.
check_matcher_pin() {
  local pin=tools/dependency/engine-pin.json file
  list_changed "$WORK/changed"
  python3 tools/dependency/check-engine-pin.py || exit 1
  while IFS= read -r -d '' file; do
    if [ "$file" = "$pin" ] || grep -qF -- "\"$file\"" "$pin"; then
      not_run "in part: $file changed, and only CI compares it with its source repository"
    fi
  done < "$WORK/changed"
}

# The generator asks nuget.org which version a range means, and stops with this
# message when it gets no answer. That says nothing about the SBOM. An HTTP 4xx
# is an answer: the name may be wrong.
check_sbom() {
  local last
  if python3 tools/generate-sbom.py --verify > "$WORK/sbom" 2>&1; then
    cat "$WORK/sbom"
    exit 0
  fi
  cat "$WORK/sbom"
  last="$(tail -n 1 "$WORK/sbom")"
  if [[ "$last" == 'ERROR: cannot resolve '*' from https://'* && "$last" != *'HTTP Error 4'* ]]; then
    not_run "no usable answer from nuget.org, so the SBOM was not compared"
  fi
  exit 1
}

check_abi_compat() {
  local golden=lib/pagespeed/abi/abi-golden.json
  git ls-tree --name-only "$MB" -- "$golden" > "$WORK/golden" || exit 1
  [ -s "$WORK/golden" ] || not_run "the base has no $golden"
  git show "$MB:$golden" > "$WORK/abi-base.json" || exit 1
  python3 tools/ci/check_abi.py --compat-base "$WORK/abi-base.json"
}

# ---------------------------------------------------------------------------
# Runner
# ---------------------------------------------------------------------------
PIDS=()

# own_tree PID...: "pid start-time" of each PID that is a child of this shell,
# and of everything below it. The start time tells a process from a later one
# that got the same number.
own_tree() {
  local me
  me="$(exec sh -c 'echo "$PPID"')"
  ps -axo pid=,ppid=,lstart= | awk -v me="$me" -v roots="$*" '
    { pid = $1; up[pid] = $2; $1 = $2 = ""; $0 = $0; $1 = $1; when[pid] = $0 }
    END {
      n = split(roots, r, " ")
      for (i = 1; i <= n; i++) if (up[r[i]] == me) mine[r[i]] = 1
      do {
        more = 0
        for (p in up) if (!(p in mine) && (up[p] in mine)) { mine[p] = 1; more = 1 }
      } while (more)
      for (p in mine) print p, when[p]
    }'
}

# still_there FILE: the lines of FILE whose process is still the same one.
still_there() {
  ps -axo pid=,lstart= | awk 'NR == FNR { $1 = $1; was[$0] = 1; next }
    { $1 = $1 } $0 in was' "$1" -
}

# stop_checks PID...: ends these checks and the processes they started, first
# with TERM and after two seconds with KILL. A process whose parent has already
# ended belongs to init by then; it can no longer be told apart from someone
# else's and is left running. No check in the table starts one.
stop_checks() {
  local i p rest
  own_tree "$@" > "$WORK/tree"
  [ -s "$WORK/tree" ] || return 0
  # Processes started meanwhile are found on the second look.
  while read -r p rest; do kill -TERM "$p" 2> /dev/null; done < "$WORK/tree"
  for i in 1 2 3 4; do
    still_there "$WORK/tree" > "$WORK/alive"
    [ -s "$WORK/alive" ] || return 0
    sleep 0.5
  done
  own_tree "$@" >> "$WORK/tree"
  still_there "$WORK/tree" > "$WORK/alive"
  while read -r p rest; do kill -KILL "$p" 2> /dev/null; done < "$WORK/alive"
}

clean_up() {
  local p running=""
  [ -n "$WORK" ] || return 0
  for p in ${PIDS[@]+"${PIDS[@]}"}; do
    running="$running $p"
  done
  # shellcheck disable=SC2086  # a list of numbers
  [ -z "${running// /}" ] || stop_checks $running
  rm -rf "$WORK"
}

# start_check INDEX NAME NEEDS COMMAND
start_check() {
  local dir="$WORK/$1" missing="" t
  mkdir -p "$dir/tmp"
  for t in $(printf '%s' "$3" | tr ',' ' '); do
    command -v "$t" > /dev/null 2>&1 || missing="${missing:+$missing, }$t"
  done
  (
    trap - EXIT HUP INT TERM
    if [ -n "$missing" ]; then
      echo "NOT_RUN missing tool: $missing" > "$dir/result"
      rc=0
    else
      (
        WORK="$dir"
        RESULT="$dir/result"
        export TMPDIR="$dir/tmp" PYTHONDONTWRITEBYTECODE=1
        eval "$4"
      ) > "$dir/out" 2>&1
      rc=$?
    fi
    echo "$rc" > "$dir/rc.tmp"
    mv "$dir/rc.tmp" "$dir/rc"
  ) < /dev/null > /dev/null 2>&1 &
  PIDS[$1]=$!
  START[$1]=$SECONDS
}

# report_check INDEX NAME: prints the line of a check that has ended.
report_check() {
  local dir="$WORK/$1" secs="${TOOK[$1]}" rc status reason=""
  rc="$(cat "$dir/rc")"
  if [ "$rc" != 0 ]; then
    status=FAIL
    reason="exit status $rc"
    [ "$rc" = timeout ] && reason="no result within ${LIMIT}s"
  elif [ -s "$dir/result" ]; then
    read -r status reason < "$dir/result"
  elif grep -qE '^SKIP' "$dir/out"; then
    status=NOT_RUN
    reason="in part: $(grep -E '^SKIP' "$dir/out" | head -n 1)"
  else
    status=PASS
  fi
  printf '%s %s %ss%s\n' "$status" "$2" "$secs" "${reason:+ $reason}"
  case "$status" in
    PASS) n_pass=$((n_pass + 1)) ;;
    FAIL) n_fail=$((n_fail + 1)); show_fail="$show_fail $1" ;;
    NOTE) n_note=$((n_note + 1)); show_note="$show_note $1" ;;
    *) n_not=$((n_not + 1)); not_names="${not_names:+$not_names, }$2" ;;
  esac
}

die() {
  echo "$1" >&2
  echo "0 passed, 1 failed, 0 not run, 0 with a note"
  echo "PREFLIGHT fail"
  exit 1
}

# interrupted SIGNAL STATUS: the EXIT trap then stops the checks and cleans up.
interrupted() {
  trap '' HUP INT TERM
  echo "stopped by SIG$1"
  echo "PREFLIGHT fail"
  exit "$2"
}

run_all() {
  local total=${#CHECKS[@]} next=0 running=0 reported=0 i rest
  local n_pass=0 n_fail=0 n_note=0 n_not=0 not_names="" show_fail="" show_note=""
  local names=() START=() TOOK=()
  cd "$ROOT" || die "cannot enter $ROOT"
  git rev-parse -q --verify "$BASE^{commit}" > /dev/null \
    || die "unknown base '$BASE'; run 'git fetch origin' or pass --base (in a fork: --base upstream/main)"
  MB="$(git merge-base "$BASE" HEAD)" || die "no merge base between '$BASE' and HEAD"
  WORK="$(mktemp -d "${TMPDIR:-/tmp}/preflight.XXXXXX")" || die "mktemp failed"
  trap clean_up EXIT
  trap 'interrupted HUP 129' HUP
  trap 'interrupted INT 130' INT
  trap 'interrupted TERM 143' TERM

  while [ "$next" -lt "$total" ] || [ "$running" -gt 0 ]; do
    while [ "$next" -lt "$total" ] && [ "$running" -lt "$JOBS" ]; do
      rest="${CHECKS[$next]#*|}"
      names[next]="${CHECKS[$next]%%|*}"
      start_check "$next" "${names[$next]}" "${rest%%|*}" "${rest#*|}"
      next=$((next + 1))
      running=$((running + 1))
    done
    for ((i = 0; i < next; i++)); do
      [ -n "${PIDS[$i]}" ] || continue
      if [ ! -f "$WORK/$i/rc" ]; then
        # A check that was killed from outside leaves no status either.
        if ! kill -0 "${PIDS[$i]}" 2> /dev/null && [ ! -f "$WORK/$i/rc" ]; then
          echo killed > "$WORK/$i/rc"
        elif [ $((SECONDS - START[i])) -ge "$LIMIT" ]; then
          stop_checks "${PIDS[$i]}"
          echo timeout > "$WORK/$i/rc"
        else
          continue
        fi
      fi
      wait "${PIDS[$i]}" 2> /dev/null
      PIDS[i]=""
      running=$((running - 1))
      TOOK[i]=$((SECONDS - START[i]))
    done
    # In the order of the table, whichever ended first.
    while [ "$reported" -lt "$next" ] && [ -n "${TOOK[$reported]:-}" ]; do
      report_check "$reported" "${names[$reported]}"
      reported=$((reported + 1))
    done
    [ "$running" -eq 0 ] || sleep 0.2
  done

  for i in $show_fail $show_note; do
    printf '\n--- %s ---\n' "${names[$i]}"
    cat "$WORK/$i/out"
  done
  printf '\n%s passed, %s failed, %s not run%s, %s with a note\n' "$n_pass" "$n_fail" \
    "$n_not" "${not_names:+ ($not_names)}" "$n_note"
  if [ "$n_fail" -ne 0 ]; then
    echo "PREFLIGHT fail"
    return 1
  fi
  echo "PREFLIGHT pass"
}

list_checks() {
  local c rest
  for c in "${CHECKS[@]}"; do
    rest="${c#*|}"
    printf '%-22s %s\n' "${c%%|*}" "${rest#*|}"
  done
}

# ---------------------------------------------------------------------------
# Self-test
# ---------------------------------------------------------------------------
# shellcheck disable=SC2030,SC2031  # only the subshells of run change ROOT
self_test() {
  local tmp repo failures=0 out rc
  tmp="$(mktemp -d "${TMPDIR:-/tmp}/preflight-test.XXXXXX")" || exit 1
  # shellcheck disable=SC2064  # expand now: tmp is local
  trap "rm -rf '$tmp'" EXIT
  repo="$tmp/repo"
  # Everything below makes its temporary files in here, so that a self-test that
  # is killed leaves one directory.
  mkdir "$tmp/scratch" || exit 1
  export TMPDIR="$tmp/scratch"

  # Git for the fixtures: no inherited environment, and the repository named
  # outright, so that it cannot act on any other. A failure ends the self-test.
  export GIT_CEILING_DIRECTORIES="$tmp"
  clean_git() {
    env -i PATH="$PATH" HOME="$tmp" GIT_CONFIG_NOSYSTEM=1 \
      GIT_CEILING_DIRECTORIES="$tmp" git "$@" && return
    echo "preflight self-test: cannot go on, this failed: git $*"
    exit 1
  }
  fgit() {
    clean_git --git-dir="$repo/.git" --work-tree="$repo" -c user.name=Tester \
      -c user.email=tester@example.com -c core.hooksPath=/dev/null "$@"
  }
  # fixture: a fresh repository with a base commit, on a new branch. It is built
  # once and copied after that.
  fixture() {
    rm -rf "$repo"
    if [ ! -d "$tmp/template" ]; then
      mkdir -p "$repo/tools/ci" "$repo/lib" "$repo/src" "$repo/test/lib" "$repo/test/src" \
        "$repo/test/test_util" || exit 1
      clean_git init -q "$repo"
      cp "$ROOT/tools/ci/pinned_counts_note.py" "$ROOT/tools/ci/check_release_note.sh" \
        "$ROOT/tools/ci/lint-select-scope.sh" "$ROOT/tools/ci/lint-format-select.sh" \
        "$repo/tools/ci/" || exit 1
      cp "$ROOT/tools/check-license-headers.sh" "$repo/tools/" || exit 1
      cp "$ROOT/.pre-commit-config.yaml" "$repo/" || exit 1
      printf 'constexpr int kRowNames[] = {\n    1,\n    2,\n    3,\n};\n' > "$repo/rows.cc"
      printf 'TEST(A, B) {\n  EXPECT_EQ(std::size(kRowNames), 3u);\n}\n' > "$repo/test/rows_test.cc"
      fgit add -A
      fgit commit -qm base
      fgit branch -f base
      fgit checkout -q -b topic
      cp -R "$repo" "$tmp/template" || exit 1
    else
      cp -R "$tmp/template" "$repo" || exit 1
    fi
  }
  commit_all() {
    fgit add -A
    fgit commit -qm "${1:-change}"
  }
  # state: what must not change in the bystander repository.
  state() {
    clean_git --git-dir="$tmp/bystander/.git" --work-tree="$tmp/bystander" "$@"
  }
  snapshot() {
    state rev-parse HEAD
    state symbolic-ref HEAD
    state for-each-ref
    state count-objects
    state status --porcelain
  }
  # run CHECK...: runs these checks in the fixture; sets out and rc.
  run() {
    out="$(
      CHECKS=("$@")
      ROOT="$repo"
      BASE=base
      PIDS=()
      run_all 2>&1
    )"
    rc=$?
  }
  # script_with CHECK...: a copy of this script in the fixture with this table, to
  # test what only a whole run shows. No check may contain a single quote.
  script_with() {
    {
      sed '/^CHECKS=($/q' "$ROOT/tools/preflight.sh"
      printf "  '%s'\n" "$@"
      sed -n '/^CHECKS=($/,$p' "$ROOT/tools/preflight.sh" | sed -n '/^)$/,$p'
    } > "$repo/tools/preflight.sh" || exit 1
  }
  # script ARGUMENT...: runs that copy; sets out and rc.
  script() {
    out="$("$BASH" "$repo/tools/preflight.sh" --base base "$@" 2>&1)"
    rc=$?
  }
  # is NAME COMMAND...: a case that is one command.
  is() {
    local name="$1"
    shift
    if "$@"; then
      echo "ok    $name"
    else
      echo "FAIL  $name"
      failures=$((failures + 1))
    fi
  }
  # shellcheck disable=SC2329  # called through "is"
  gone() { ! kill -0 "$(cat "$repo/pid")" 2> /dev/null; }
  # expect NAME RC LINE...: exit status, last line, and an ERE for each LINE.
  expect() {
    local name="$1" want="$2" last=pass ok=yes re
    shift 2
    [ "$want" = 0 ] || last=fail
    [ "$rc" = "$want" ] || ok=""
    [ "$(printf '%s\n' "$out" | tail -n 1)" = "PREFLIGHT $last" ] || ok=""
    for re in "$@"; do
      grep -qE -- "$re" <<< "$out" || ok=""
    done
    if [ -n "$ok" ]; then
      echo "ok    $name"
    else
      echo "FAIL  $name (exit $rc), output:"
      printf '%s\n' "$out" | sed 's/^/      /'
      failures=$((failures + 1))
    fi
  }

  fixture
  if [ -n "${PREFLIGHT_SELF_TEST_BRIEF:-}" ]; then
    echo x > "$repo/a.txt"
    commit_all
    # shellcheck disable=SC2016  # expanded in the check
    run 'one||[ "$(git rev-list --count "$MB..HEAD")" = 1 ]'
    expect 'brief: one commit in the fixture' 0 '^PASS one'
    exit "$failures"
  fi

  run 'good||true' 'also||true'
  expect 'passing checks pass' 0 '^PASS good [0-9]+s$' '^2 passed, 0 failed, 0 not run, 0 with'
  run 'good||true' 'bad||echo broken-here; exit 3'
  expect 'a failing check fails the run, with its output' 1 \
    '^FAIL bad [0-9]+s exit status 3$' '^broken-here$' '^1 passed, 1 failed'
  run 'good||true' 'absent|no-such-tool-here|true'
  expect 'a missing tool is NOT_RUN, not PASS' 0 \
    '^NOT_RUN absent [0-9]+s missing tool: no-such-tool-here$' \
    '^1 passed, 0 failed, 1 not run \(absent\)'
  run 'half||echo "SKIP: no socat"'
  expect 'a check that skips a part is NOT_RUN' 0 '^NOT_RUN half .*no socat' '1 not run \(half\)'
  run 'bad||not_run() { :; }; false' 'absent|no-such-tool-here|true'
  expect 'NOT_RUN does not hide a failure' 1 '^FAIL bad' '1 failed, 1 not run \(absent\)'
  run 'remind||echo look-here; note "a reminder"'
  expect 'a note does not fail the run' 0 '^NOTE remind [0-9]+s a reminder$' '^look-here$' '1 with a note'
  LIMIT=1
  run 'slow||sleep 30'
  expect 'a check over the time limit fails' 1 '^FAIL slow [0-9]+s no result within 1s$'
  # shellcheck disable=SC2016  # expanded in the check
  run 'stubborn||trap "" TERM; sleep 60 & echo "$!" > "$ROOT/pid"; while :; do sleep 1; done'
  LIMIT="${PREFLIGHT_TIMEOUT:-600}"
  expect 'a check that ignores TERM ends too' 1 '^FAIL stubborn [0-9]+s no result within 1s$'
  is 'and so does its child' gone
  run 'slow||sleep 1; echo note-text; note later' 'fast||true' 'bad||echo fail-text; false'
  expect 'a mixed run' 1 '1 passed, 1 failed, 0 not run, 1 with a note'
  is 'lines follow the table, and FAIL output comes before NOTE output' [ \
    "$(grep -oE '^(PASS|FAIL|NOTE) [a-z]+|^(note|fail)-text' <<< "$out" | tr '\n' ',')" \
    = 'NOTE slow,PASS fast,FAIL bad,fail-text,note-text,' ]

  local index
  fixture
  touch -t 202001010000 "$repo/rows.cc"
  index="$(cksum < "$repo/.git/index")"
  # shellcheck disable=SC2016  # expanded in the check
  run 'uncommitted||check_uncommitted' 'diff||list_changed "$WORK/changed"'
  expect 'a file that was only touched is no change' 0 '^2 passed'
  is '  and the index is not rewritten' [ "$index" = "$(cksum < "$repo/.git/index")" ]

  # The script as a whole: options, signals, temporary files.
  # shellcheck disable=SC2016  # expanded in the check
  local alone='mkdir "$ROOT/busy" && sleep 0.5 && rmdir "$ROOT/busy"'
  # shellcheck disable=SC2016
  script_with "a||$alone" "b||$alone" "c||$alone" \
    'tmpdir||touch "$TMPDIR/left" && [ "$TMPDIR" = "$WORK/tmp" ]'
  script --jobs 1
  expect '--jobs 1 runs one at a time, each with its own TMPDIR' 0 '^4 passed'
  is 'nothing is left in the temporary directory' [ -z "$(ls -A "$tmp/scratch")" ]
  local args
  for args in '--jobs 0' '--jobs 00' '--jobs x' '--jobs' '--base' '--what'; do
    # shellcheck disable=SC2086  # two words
    "$BASH" "$repo/tools/preflight.sh" $args > "$tmp/stdout" 2> "$tmp/stderr"
    rc=$?
    is "'$args' is refused with status 2 and the usage" [ \
      "$rc $(wc -c < "$tmp/stdout" | tr -d ' ') $(grep -c '^Usage:' "$tmp/stderr") $(grep -c '^PREFLIGHT ' "$tmp/stderr")" = '2 0 1 0' ]
  done
  # shellcheck disable=SC2016
  script_with 'long||sleep 60 & echo "$!" > "$ROOT/pid.new"; mv "$ROOT/pid.new" "$ROOT/pid"; wait'
  local signal pid i
  for signal in HUP:129 INT:130 TERM:143; do
    rm -f "$repo/pid"
    # Job control, because bash starts a background job deaf to INT without it.
    {
      set -m
      "$BASH" "$repo/tools/preflight.sh" --base base > "$tmp/stdout" 2>&1 &
      pid=$!
      set +m
    } 2> /dev/null
    for ((i = 0; i < 300; i++)); do
      [ -s "$repo/pid" ] && break
      sleep 0.2
    done
    kill -s "${signal%:*}" "$pid"
    wait "$pid" 2> /dev/null
    rc=$?
    out="$(cat "$tmp/stdout")"
    expect "SIG${signal%:*} ends the run" "${signal#*:}" "^stopped by SIG${signal%:*}$"
    is '  and its check' gone
    is '  and leaves no temporary files' [ -z "$(ls -A "$tmp/scratch")" ]
  done
  fixture
  out="$(ROOT="$repo"; BASE=no-such-ref; run_all 2>&1)"
  rc=$?
  expect 'an unknown base fails' 1 "unknown base 'no-such-ref'"

  # A repository that someone else's GIT_DIR points at.
  mkdir "$tmp/bystander" || exit 1
  clean_git init -q "$tmp/bystander"
  echo x > "$tmp/bystander/file"
  state add file
  state -c user.name=Tester -c user.email=tester@example.com commit -qm first
  echo y > "$tmp/bystander/untracked"
  snapshot > "$tmp/before"
  out="$(GIT_DIR="$tmp/bystander/.git" GIT_WORK_TREE="$tmp/bystander" \
    GIT_INDEX_FILE="$tmp/bystander/.git/index" PREFLIGHT_SELF_TEST_BRIEF=1 \
    "$BASH" "$ROOT/tools/preflight.sh" --self-test 2>&1)"
  rc=$?
  snapshot > "$tmp/after"
  if [ "$rc" = 0 ] && cmp -s "$tmp/before" "$tmp/after"; then
    echo "ok    an exported GIT_DIR is not followed"
  else
    echo "FAIL  an exported GIT_DIR is followed (exit $rc):"
    { echo "$out"; diff "$tmp/before" "$tmp/after"; } | sed 's/^/      /'
    failures=$((failures + 1))
  fi

  # A git that can name the base, as the runner needs, and nothing more.
  mkdir "$tmp/bin" "$tmp/broken" || exit 1
  # shellcheck disable=SC2016  # expanded by the stand-in
  printf '#!/bin/sh\ncase "$1" in rev-parse | merge-base) exec "%s" "$@" ;; esac\nexit 128\n' \
    "$(command -v git)" > "$tmp/broken/git"
  chmod +x "$tmp/broken/git"
  # Every check of the table must fail when git is broken and each script it names
  # fails: one that passes regardless of what it runs is caught here.
  local c path
  for c in "${CHECKS[@]}"; do
    path="$(grep -oE '(tools|website)/[^ ]+\.(sh|py)' <<< "${c%%#*}" | head -n 1)"
    [ -n "$path" ] || continue
    mkdir -p "$repo/${path%/*}"
    case "$path" in
      *.py) echo 'raise SystemExit(1)' > "$repo/$path" ;;
      *) echo 'exit 1' > "$repo/$path" ;;
    esac
  done
  if command -v python3 > /dev/null 2>&1; then
    local old_path="$PATH"
    PATH="$tmp/broken:$PATH"
    run "${CHECKS[@]}"
    PATH="$old_path"
    expect 'no check in the table can pass when git and its script fail' 1 \
      "^0 passed, ${#CHECKS[@]} failed, 0 not run, 0 with"
  else
    echo "NOT_RUN the table with failing scripts: no python3"
  fi
  printf '#!/bin/sh\nexit 128\n' > "$tmp/broken/git"
  out="$(PATH="$tmp/broken:$PATH" "$BASH" "$ROOT/tools/preflight.sh" 2>&1)"
  rc=$?
  expect 'nor does the run when git does not work at all' 1

  fixture
  printf 'trailing \n' > "$repo/a.txt"
  commit_all
  run 'whitespace||check_whitespace'
  expect 'whitespace: a trailing blank fails' 1 '^FAIL whitespace' '^a.txt:1: trailing whitespace'
  printf "  - id: trailing-whitespace\n    exclude: '^a[.]txt\$'\n" > "$repo/.pre-commit-config.yaml"
  commit_all
  run 'whitespace||check_whitespace'
  expect 'whitespace: one that the hook exempts is a NOTE' 0 '^NOTE whitespace .*1 finding' '^note: a.txt:1:'
  printf '<<<<<<< HEAD\n' > "$repo/a.txt"
  commit_all
  run 'whitespace||check_whitespace'
  expect 'whitespace: a conflict marker fails even there' 1 'leftover conflict marker'
  fixture
  printf 'trailing \n' > "$repo/+page.ts"
  commit_all
  run 'whitespace||check_whitespace'
  expect 'whitespace: a file name that starts with + counts' 1 '^[+]page.ts:1: trailing whitespace'
  fixture
  printf 'text\n\n' > "$repo/f.original"
  printf 'a: trailing whitespace.\n \tb\n' > "$repo/f.txt"
  commit_all
  run 'whitespace||check_whitespace'
  expect 'whitespace: a blank last line and an odd indent are NOTEs' 0 \
    '^NOTE whitespace .*2 finding' '^note: f.original:2: new blank' '^note: f.txt:2: space before tab'

  # Needs only the script: the branch name decides whether a security entry may land.
  fixture
  mkdir "$repo/changelog.d"
  echo 'int a;' > "$repo/src/a.cc"
  commit_all
  run 'release-note||check_release_note'
  expect 'release note: product code without one fails' 1 '^FAIL release-note' 'PR_BODY'
  echo 'Security: x.' > "$repo/changelog.d/landing-1.security.md"
  commit_all "$(printf 'release\n\nRelease-Note: landing -- ships with this release')"
  run 'release-note||check_release_note'
  expect 'release note: a security entry fails on a topic branch' 1 '^FAIL release-note'
  fgit checkout -q --detach
  run 'release-note||check_release_note'
  expect 'release note: on a detached HEAD that is NOT_RUN' 0 '^NOT_RUN release-note .*detached'
  fgit checkout -q -b landing/1.0
  run 'release-note||check_release_note'
  expect 'release note: a landing branch may land it' 0 '^PASS release-note'

  fixture
  echo 'echo hello' > "$repo/a \"b\".sh"
  commit_all
  run 'license-headers||check_license_headers'
  expect 'license headers: a new file without one fails' 1 '^FAIL license-headers' 'a "b"[.]sh'
  printf '# SPDX-License-Identifier: Apache-2.0\n' > "$repo/a \"b\".sh"
  commit_all
  run 'license-headers||check_license_headers'
  expect 'license headers: with one it passes' 0 '^PASS license-headers .*1 changed file.*CI checks every'

  if command -v python3 > /dev/null 2>&1; then
    # A stand-in for the generator that fails with the text in a file.
    local no_answer='ERROR: cannot resolve Some.Package@3.* from https://api.nuget.org/x/index.json:'
    fixture
    printf 'import sys\nsys.exit(open("message").read())\n' > "$repo/tools/generate-sbom.py"
    printf '%s' "$no_answer <urlopen error timed out>" > "$repo/message"
    run 'sbom||check_sbom'
    expect 'sbom: no answer from nuget.org is NOT_RUN' 0 '^NOT_RUN sbom .*nuget.org'
    printf '%s' "$no_answer HTTP Error 404: Not Found" > "$repo/message"
    run 'sbom||check_sbom'
    expect 'sbom: an unknown package fails' 1 '^FAIL sbom'
    echo 'ERROR: SBOM is out of date.' > "$repo/message"
    run 'sbom||check_sbom'
    expect 'sbom: any other error fails' 1 '^FAIL sbom' 'out of date'

    fixture
    echo 'x = 1' > "$repo/tools/helper.py"
    echo 'import helper' > "$repo/tools/user.py"
    commit_all
    run 'import||python3 tools/user.py'
    expect 'a Python check that imports a helper passes' 0 '^PASS import'
    is '  and leaves the worktree as it was' [ -z "$(fgit status --porcelain --ignored)" ]
  else
    echo "NOT_RUN sbom and Python cache files: no python3"
  fi

  # A stand-in for the checker that refuses a base which says "old".
  local golden=lib/pagespeed/abi/abi-golden.json
  fixture
  printf 'import sys\nsys.exit("old" in open(sys.argv[2]).read())\n' > "$repo/tools/ci/check_abi.py"
  commit_all
  run 'abi-compat||check_abi_compat'
  expect 'abi: a base without a golden is NOT_RUN' 0 '^NOT_RUN abi-compat .*no lib/pagespeed'
  mkdir -p "$repo/${golden%/*}"
  echo old > "$repo/$golden"
  commit_all
  fgit branch -f base
  echo new > "$repo/$golden"
  commit_all
  run 'abi-compat|python3|check_abi_compat'
  if command -v python3 > /dev/null 2>&1; then
    expect 'abi: the golden of the base is the one compared' 1 '^FAIL abi-compat'
  else
    expect 'abi: no python3 is NOT_RUN' 0 '^NOT_RUN abi-compat'
  fi

  # clang-format, with a stand-in to which the word BAD is what is not formatted.
  fixture
  mkdir "$repo/tools/x"
  printf 'int BAD;\nint a;\nint b;\n' > "$repo/tools/x/b.cc"
  commit_all
  fgit branch -f base
  local major pin formatter
  pin="$(cd "$repo" && clang_pin)"
  major="${pin%%.*}"
  cat > "$tmp/bin/clang-format-$major" << STAND_IN
#!/bin/sh
case "\$1" in
  --version) echo "clang-format version $pin"; exit ;;
  --dry-run) shift 2; ! grep -H BAD "\$@"; exit ;;
esac
lines=
while [ \$# -gt 1 ]; do lines="\$lines \${1#--lines=}"; shift; done
awk -v lines="\$lines" 'BEGIN { n = split(lines, l, " ") }
  { for (i = 1; i <= n; i++) { split(l[i], r, ":"); if (NR >= r[1] && NR <= r[2]) gsub("BAD", "GOOD") } print }' "\$1"
STAND_IN
  chmod +x "$tmp/bin/clang-format-$major"
  formatter="clang-format||PATH=\"$tmp/bin:\$PATH\"; check_clang_format"
  run "$formatter"
  expect 'clang-format: nothing to check' 0 '^PASS clang-format .*no changed C/C'
  echo 'int a;' > "$repo/lib/a.cc"
  printf 'int BAD;\nint a;\nint c;\n' > "$repo/tools/x/b.cc"
  commit_all
  run "$formatter"
  expect 'clang-format: an old line outside the CI scope does not count' 0 \
    '^PASS clang-format .*1 whole file.*1 other'
  printf 'int BAD;\nint a;\nint BAD;\n' > "$repo/tools/x/b.cc"
  commit_all
  run "$formatter"
  expect 'clang-format: a changed one there is a NOTE with the command' 0 '^NOTE clang-format' \
    "clang-format-$major -i --lines=3:3 ./tools/x/b.cc\$"
  printf 'int BAD;\nint a;\n' > "$repo/lib/a.cc"
  commit_all
  fgit branch -f base
  printf 'int BAD;\nint b;\n' > "$repo/lib/a.cc"
  printf 'int BAD;\nint a;\nint BAD;\nint BAD;\n' > "$repo/tools/x/b.cc"
  commit_all
  run "$formatter"
  expect 'clang-format: a file in the CI scope counts whole and fails, and the other is still named' 1 \
    '^FAIL clang-format' '^lib/a.cc:int BAD' '^tools/x/b.cc is outside CI'

  if command -v python3 > /dev/null 2>&1; then
    fixture
    mkdir "$repo/tools/dependency"
    echo '{"files": {"tools/dependency/scan.py": "0"}}' > "$repo/tools/dependency/engine-pin.json"
    : > "$repo/tools/dependency/check-engine-pin.py"
    commit_all
    fgit branch -f base
    run 'pin||check_matcher_pin'
    expect 'matcher pin: unchanged files pass' 0 '^PASS pin'
    echo x > "$repo/tools/dependency/scan.py"
    commit_all
    run 'pin||check_matcher_pin'
    expect 'matcher pin: a changed one is NOT_RUN in part' 0 '^NOT_RUN pin .*in part: tools/dependency/scan.py'
  fi

  if command -v python3 > /dev/null 2>&1; then
    fixture
    printf 'constexpr int kRowNames[] = {\n    1,\n    2,\n    3,\n    4,\n};\n' > "$repo/rows.cc"
    commit_all
    run 'pinned-counts||check_pinned_counts'
    expect 'pins: a new row names the test that counts rows' 0 \
      '^NOTE pinned-counts' '^test/rows_test.cc:2 pins a number that depends on kRowNames'
    sed 's/3u/4u/' "$repo/test/rows_test.cc" > "$tmp/t" && cp "$tmp/t" "$repo/test/rows_test.cc"
    commit_all
    run 'pinned-counts||check_pinned_counts'
    expect 'pins: silent once the test is updated' 0 '^PASS pinned-counts'
  else
    echo "NOT_RUN pinned counts: no python3"
  fi

  is 'no case left a temporary directory' [ -z "$(ls -A "$tmp/scratch")" ]
  if [ "$failures" -ne 0 ]; then
    echo "preflight self-test: $failures case(s) failed"
    exit 1
  fi
  echo "preflight self-test: all cases passed"
  exit 0
}

usage() {
  sed -n '/^# Run the cheap/,/^# PREFLIGHT_TIMEOUT/p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}

refuse() {
  { echo "$1"; echo; usage; } >&2
  exit 2
}

while [ $# -gt 0 ]; do
  case "$1" in
    --base | --jobs)
      [ $# -ge 2 ] || refuse "$1 needs a value"
      if [ "$1" = --base ]; then BASE="$2"; else JOBS="$2"; fi
      shift 2
      ;;
    --list) list_checks; exit 0 ;;
    --self-test) self_test ;;
    -h | --help) usage; exit 0 ;;
    *) refuse "unknown argument: $1" ;;
  esac
done
case "$JOBS" in *[!0-9]*) JOBS=0 ;; esac
[ "${JOBS:-0}" -ge 1 ] || refuse "--jobs needs a number of at least 1"
case "$LIMIT" in *[!0-9]*) LIMIT=0 ;; esac
[ "${LIMIT:-0}" -ge 1 ] || refuse "PREFLIGHT_TIMEOUT needs a number of seconds, at least 1"

run_all
