#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# Test for tools/ci/lint-format-select.sh, driven by the real scope script
# tools/ci/lint-select-scope.sh: every event x tidy mode x format mode x
# changed-file count the lint job can reach, run as the clang-format step runs
# it (the selector piped into a consumer, under pipefail).
#
# Run: tools/ci/test_lint_format_select.sh
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SCOPE="${HERE}/lint-select-scope.sh"
SELECT="${HERE}/lint-format-select.sh"

WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}"' EXIT
TREE="${WORK}/tree"
CC="${WORK}/cc.txt"; HDR="${WORK}/hdr.txt"; FMT="${TREE}/.lint-format-files.txt"

FAILS=0
pass() { echo "PASS: $*"; }
fail() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }

# A small tree: files the step formats, files it excludes, files outside its
# directories, and a large directory so the find output overflows a pipe buffer
# (an early-exiting filter must not be able to hide behind a short stream).
mkdir -p "${TREE}"/{lib/base,lib/js/corpus,lib/html/compat,src/worker,src/big,test/lib/base,test/src,test/test_util,tools/ci,docs}
for f in lib/base/x.h src/worker/worker.cc src/worker/a.cc test/lib/base/x_test.cc \
         lib/html/compat/c.cc lib/js/js_tokenizer.cc lib/js/source_map.h lib/js/corpus/k.cc \
         lib/html/html_parse.cc lib/html/html_name.h tools/ci/outside.cc docs/a.md; do
  : > "${TREE}/${f}"
done
i=0
while [ "${i}" -lt 3000 ]; do : > "${TREE}/src/big/a_long_file_name_to_fill_the_pipe_${i}.cc"; i=$((i + 1)); done

T=$'\t'
# select <mode>: run the selector as the workflow step does, in the tree.
# Sets GOT (selected files, sorted and space-joined, big dir elided), SEL_RC, SEL_ERR.
SEL_RC=0; SEL_ERR=""; GOT=""
select_files() {
  local mode="$1" out
  SEL_RC=0
  out="$(cd "${TREE}" && set -o pipefail && FORMAT_MODE="${mode}" bash "${SELECT}" 2>"${WORK}/err.txt" | cat)" || SEL_RC=$?
  SEL_ERR="$(cat "${WORK}/err.txt")"
  GOT="$(printf '%s\n' "${out}" | grep -v 'src/big/' | sort | paste -sd' ' -)"
}

# case <name> <event> <changed lines> <want tidy> <want format> <want LINT_NOTHING> <want files>
# LINT_NOTHING gates the whole job (if: env.LINT_NOTHING != 'true'); the failing
# cell is "0 files, LINT_NOTHING=false".
run_case() {
  local name="$1" event="$2" changed="$3" want_tidy="$4" want_fmt="$5" want_nothing="$6" want_files="$7"
  printf '%s' "${changed}" > "${WORK}/changed.txt"
  local out tidy fmt nothing got
  out="$("${SCOPE}" "${event}" "${WORK}/changed.txt" 0 "${CC}" "${HDR}" "${FMT}" abc123 2>/dev/null)"
  tidy="$(sed -n 's/^LINT_MODE=//p' <<< "${out}")"
  fmt="$(sed -n 's/^FORMAT_MODE=//p' <<< "${out}")"
  nothing="$(sed -n 's/^LINT_NOTHING=//p' <<< "${out}")"
  select_files "${fmt}"; got="${GOT}"
  # full mode lists the whole tree: compare only the non-big part.
  if [ "${tidy}" = "${want_tidy}" ] && [ "${fmt}" = "${want_fmt}" ] && [ "${nothing}" = "${want_nothing}" ] && [ "${SEL_RC}" -eq 0 ] && [ "${got}" = "${want_files}" ]; then
    pass "${name} [${event}]"
  else
    fail "${name} [${event}]: want tidy=${want_tidy} format=${want_fmt} nothing=${want_nothing} files=[${want_files}] rc=0; got tidy=${tidy} format=${fmt} nothing=${nothing} files=[${got}] rc=${SEL_RC}"
  fi
}

WHOLE="lib/base/x.h lib/html/compat/c.cc src/worker/a.cc src/worker/worker.cc test/lib/base/x_test.cc"

for EV in pull_request merge_group; do
  # tidy=none, format=changed, 0 files
  run_case "docs only" "${EV}" "M${T}docs/a.md"$'\n' none changed true ""
  run_case "deleted-only .cc" "${EV}" "D${T}src/worker/old.cc"$'\n' none changed true ""
  run_case "file outside the format dirs" "${EV}" "M${T}tools/ci/outside.cc"$'\n' none changed false ""
  # a changed .cc that the find filters exclude (vendored kernel, corpus, html stem)
  run_case "excluded vendored .cc" "${EV}" "M${T}lib/js/js_tokenizer.cc"$'\n' none changed false ""
  run_case "excluded vendored header" "${EV}" "M${T}lib/js/source_map.h"$'\n' scoped changed false ""
  run_case "excluded corpus .cc" "${EV}" "M${T}lib/js/corpus/k.cc"$'\n' none changed false ""
  run_case "excluded html stem" "${EV}" "M${T}lib/html/html_parse.cc"$'\n' none changed false ""
  # tidy=full, format=changed, 0 files (the failing cell)
  run_case "MODULE.bazel only" "${EV}" "M${T}MODULE.bazel"$'\n' full changed false ""
  run_case "MODULE.bazel + sbom + changelog + yaml" "${EV}" \
    "M${T}MODULE.bazel"$'\n'"M${T}sbom/a.json"$'\n'"M${T}changelog.d/x.md"$'\n'"M${T}.github/workflows/y.yml"$'\n' full changed false ""
  run_case ".clang-tidy only" "${EV}" "M${T}.clang-tidy"$'\n' full changed false ""
  # tidy=full, format=changed, 1 and many files
  run_case ".clang-tidy + one .cc" "${EV}" "M${T}.clang-tidy"$'\n'"M${T}src/worker/worker.cc"$'\n' full changed false "src/worker/worker.cc"
  run_case ".bazelrc + many files" "${EV}" \
    "M${T}.bazelrc"$'\n'"M${T}src/worker/worker.cc"$'\n'"M${T}lib/base/x.h"$'\n'"A${T}test/lib/base/x_test.cc"$'\n' \
    full changed false "lib/base/x.h src/worker/worker.cc test/lib/base/x_test.cc"
  # tidy=scoped, format=changed, 1 and many files; header-only; rename
  run_case "one .cc" "${EV}" "M${T}src/worker/worker.cc"$'\n' scoped changed false "src/worker/worker.cc"
  run_case "header only" "${EV}" "M${T}lib/base/x.h"$'\n' scoped changed false "lib/base/x.h"
  run_case "many files" "${EV}" "M${T}src/worker/a.cc"$'\n'"M${T}src/worker/worker.cc"$'\n'"M${T}lib/base/x.h"$'\n' \
    scoped changed false "lib/base/x.h src/worker/a.cc src/worker/worker.cc"
  run_case "rename (delete old + add new)" "${EV}" "D${T}src/worker/old.cc"$'\n'"A${T}src/worker/a.cc"$'\n' scoped changed false "src/worker/a.cc"
  run_case "changed .cc plus an excluded one" "${EV}" "M${T}src/worker/a.cc"$'\n'"M${T}lib/js/js_tokenizer.cc"$'\n' scoped changed false "src/worker/a.cc"
  run_case "changed file not in the tree (deleted later)" "${EV}" "M${T}src/worker/gone.cc"$'\n' scoped changed false ""
  # format=full
  run_case ".clang-format change" "${EV}" "M${T}.clang-format"$'\n' none full false "${WHOLE}"
  run_case "Dockerfile change" "${EV}" "M${T}docker/Dockerfile"$'\n' full full false "${WHOLE}"
done

# push and dispatch: tidy and format ignore the changed set; format is whole tree.
run_case "push" push "M${T}MODULE.bazel"$'\n' none full false "${WHOLE}"
run_case "push, no changes" push "" none full false "${WHOLE}"
run_case "dispatch" workflow_dispatch "" full full false "${WHOLE}"

# Selector contract, driven directly.
# An empty list: success, a clear line, nothing selected, even with a stream
# far larger than a pipe buffer (the broken-pipe case).
: > "${FMT}"
select_files changed; got="${GOT}"
if [ "${SEL_RC}" -eq 0 ] && [ -z "${got}" ] && grep -q 'no changed C/C++ files to check' <<< "${SEL_ERR}"; then
  pass "empty list: exit 0, message, nothing selected"
else
  fail "empty list: rc=${SEL_RC} out=[${got}] err=[${SEL_ERR}]"
fi
# The workflow pipeline shape: selector into xargs -r under pipefail.
rc=0; (cd "${TREE}" && set -o pipefail && FORMAT_MODE=changed bash "${SELECT}" 2>/dev/null | xargs -r echo >/dev/null) || rc=$?
if [ "${rc}" -eq 0 ]; then pass "empty list: step pipeline succeeds under pipefail"; else fail "empty list: step pipeline rc=${rc}"; fi

# A missing list under changed fails closed.
rm -f "${FMT}"
select_files changed; got="${GOT}"
if [ "${SEL_RC}" -ne 0 ] && [ -z "${got}" ] && grep -q '::error::' <<< "${SEL_ERR}"; then
  pass "missing list: fails closed with ::error::"
else
  fail "missing list: rc=${SEL_RC} out=[${got}] err=[${SEL_ERR}]"
fi
# ... but a missing list is irrelevant to full mode.
select_files full; got="${GOT}"
if [ "${SEL_RC}" -eq 0 ] && [ "${got}" = "${WHOLE}" ]; then pass "full mode ignores the list"; else fail "full mode: rc=${SEL_RC} out=[${got}]"; fi

# A list entry that matches only partially is not selected (exact lines).
printf 'worker.cc\nsrc/worker\nsrc/worker/worker.cc.bak\n' > "${FMT}"
select_files changed; got="${GOT}"
if [ "${SEL_RC}" -eq 0 ] && [ -z "${got}" ]; then pass "partial path matches select nothing"; else fail "partial match: rc=${SEL_RC} out=[${got}]"; fi

# The list is consumed in full: a large selection comes through intact.
printf 'src/big/a_long_file_name_to_fill_the_pipe_2999.cc\nsrc/worker/a.cc\n' > "${FMT}"
n="$(cd "${TREE}" && FORMAT_MODE=changed bash "${SELECT}" 2>/dev/null | wc -l | tr -d ' ')"
if [ "${n}" = "2" ]; then pass "list with a file from the big directory"; else fail "big directory: ${n} files"; fi

if [ "${FAILS}" -ne 0 ]; then
  echo "${FAILS} case(s) failed"
  exit 1
fi
echo "all cases passed"
