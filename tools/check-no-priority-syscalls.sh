#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# check-no-priority-syscalls.sh - the worker never changes a thread's or
# the process's scheduling priority, class, policy or resource limits.
#
# The packaged systemd unit (deploy/pagespeed-optimizer.service) denies the
# @resources syscall group with SystemCallFilter=~@privileged @resources and
# no SystemCallErrorNumber=, so the kernel KILLS the process on the first
# setpriority(2), sched_setscheduler(2), sched_setattr(2), setrlimit(2) and
# the like.  A priority change anywhere in the worker is therefore a crash
# under the shipped unit, and this gate keeps every entry point to those
# calls out of src/ and lib/: the libc and pthread wrappers, raw syscall(2)
# numbers, the attribute forms that make pthread_create() call them, and the
# Windows and macOS equivalents (kept out too, so all platforms behave the
# same way).
#
# Scope: first-party code under src/ and lib/ only.  Third-party libraries
# (external Bazel repositories) are NOT covered.  Text matching on code
# outside // comments: a call reached through a macro or a function pointer
# assembled at run time is not seen.
#
#   tools/check-no-priority-syscalls.sh             scan the tree
#   tools/check-no-priority-syscalls.sh --self-test prove the patterns match

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

# Function names: matched as a whole word followed by "(".
FUNCS=(
  setpriority nice
  sched_setscheduler sched_setparam sched_setattr sched_setaffinity
  pthread_setschedparam pthread_setschedprio pthread_setaffinity_np
  pthread_attr_setschedpolicy pthread_attr_setschedparam
  pthread_attr_setinheritsched
  setrlimit setrlimit64 prlimit prlimit64 ioprio_set
  set_mempolicy mbind migrate_pages move_pages
  SetThreadPriority SetThreadPriorityBoost SetPriorityClass
  SetProcessPriorityBoost
  pthread_set_qos_class_self_np pthread_attr_set_qos_class_np
  setiopolicy_np thread_policy_set
)
# Raw syscall numbers.
NUMS='(SYS|__NR)_(setpriority|nice|sched_set[a-z_]*|setrlimit|prlimit64|ioprio_set|set_mempolicy|mbind|migrate_pages|move_pages)([^A-Za-z0-9_]|$)'

func_alt="$(IFS='|'; echo "${FUNCS[*]}")"
export PATTERN="(^|[^A-Za-z0-9_])(${func_alt})[[:space:]]*[(]|${NUMS}"

# Prints file:line:text for every match in code (the part of a line before
# any // comment) of the files given on stdin, one per line.
scan() {
  # shellcheck disable=SC2016  # awk program, not a shell expansion
  tr '\n' '\0' | xargs -0 -r awk '
    { code = $0; sub(/\/\/.*/, "", code)
      if (code ~ ENVIRON["PATTERN"]) printf "%s:%d:%s\n", FILENAME, FNR, $0 }'
}

if [[ "${1:-}" == "--self-test" ]]; then
  tmp="$(mktemp -d)"
  trap 'rm -rf "$tmp"' EXIT
  bad=(
    'setpriority(PRIO_PROCESS, 0, 19);'
    '  ::nice(19);'
    'pthread_setschedparam(pthread_self(), SCHED_IDLE, &p);'
    'sched_setattr(0, &attr, 0);'
    'syscall(SYS_sched_setattr, 0, &a, 0);'
    'syscall(__NR_setpriority, 0, 0, 19);'
    'SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);'
    'pthread_set_qos_class_self_np(QOS_CLASS_BACKGROUND, 0);'
    'setrlimit(RLIMIT_NICE, &rl);'
  )
  good=(
    '// setpriority(PRIO_PROCESS, 0, 19) is denied by the unit'
    'int nicer(int x);'
    'const bool is_nice = true;'
    'GetThreadPriority(h);'
  )
  fails=0
  for i in "${!bad[@]}"; do
    printf '%s\n' "${bad[$i]}" > "$tmp/bad$i.cc"
    if [[ -z "$(echo "$tmp/bad$i.cc" | scan)" ]]; then
      echo "self-test FAIL: not matched: ${bad[$i]}" >&2; fails=$((fails + 1))
    fi
  done
  for i in "${!good[@]}"; do
    printf '%s\n' "${good[$i]}" > "$tmp/good$i.cc"
    if [[ -n "$(echo "$tmp/good$i.cc" | scan)" ]]; then
      echo "self-test FAIL: matched: ${good[$i]}" >&2; fails=$((fails + 1))
    fi
  done
  [[ "$fails" -eq 0 ]] && echo "self-test ok"
  exit $((fails > 0))
fi

cd "$REPO_ROOT"
hits="$(find src lib -type f \( -name '*.cc' -o -name '*.h' -o -name '*.c' \
  -o -name '*.cpp' -o -name '*.hpp' -o -name '*.mm' \) | LC_ALL=C sort | scan)"
if [[ -n "$hits" ]]; then
  echo "$hits"
  echo "error: a scheduling-priority or resource-limit call in src/ or lib/." \
    "The packaged unit's syscall filter kills the worker on these calls;" \
    "see tools/check-no-priority-syscalls.sh." >&2
  exit 1
fi
echo "ok: no scheduling-priority or resource-limit calls in src/ or lib/"
