#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# Expand a PR's changed files into the set of translation units clang-tidy must
# lint.
#
# A changed .cc is its own TU. A changed header is not a TU at all, so it is
# resolved to the .cc files that include it DIRECTLY (a quoted or angle-bracket
# include of its repo-relative path).
#
# Trade-off: the dependants of a changed header's own includers are not linted.
# A change to H can only be wrong in a dependant that sees H through another
# header M (M includes H, a .cc includes only M) if H's contract changed in a
# way the compiler accepts but clang-tidy would flag, and that .cc is not
# edited. The build and test jobs still compile and run every dependant, and
# the whole-tree clang-tidy in the nightly and the full tier is the backstop.
# Following M transitively pulled in dozens of heavy test translation units
# (one of them alone took up to half an hour), which is what made a small
# header edit cost a full lint.
#
# Fail-safe for a header that NO .cc includes directly (it is reached only
# through other headers): that header alone is expanded transitively, through
# the headers that include it, until the .cc files are found. A changed header
# is therefore always linted through at least one translation unit.
#
# Run inside the lint container with cwd = the source tree. Prints one path per
# line on stdout, sorted and de-duplicated; prints nothing when the scope is
# empty. The caller must treat no output as "skip clang-tidy", never as "lint
# everything".
#
# Usage: lint-scope-expand.sh <changed-cc-list> <changed-header-list> [compdb]
#
# Includes in this tree are repo-relative and quoted
# (#include "lib/net/ssrf_guard.h"), so a fixed-string grep for the quoted
# path is exact: no basename ambiguity between same-named headers in different
# directories. A repo header spelled with angle brackets is matched too. Bare
# quoted includes (#include "png.h") name third-party headers and never match
# a repo-relative path.
#
# When a compilation database path is given, the result is intersected with its
# "file" entries. A TU absent from the database would lint nothing and exit 0,
# a false green, so it is dropped here rather than handed to run-clang-tidy;
# the dropped paths are listed on stderr. The caller decides what a dropped
# changed .cc means (the lint job fails on it). Exit status 2 means the given
# database holds no lib/, src/ or test/ entries at all (an unreadable or
# drifted format), which must never be read as an empty scope.
#
# No mapfile and no `declare -A`: this must also run under the macOS system
# bash 3.2 that the local reproduction path uses.
set -uo pipefail

CC_LIST="${1:?changed .cc list required}"
HDR_LIST="${2:?changed header list required}"
COMPDB="${3:-}"
ROOTS="lib src test"

WORK=$(mktemp -d)
trap 'rm -rf "${WORK}"' EXIT

# grep exits 1 on "no match", which is a normal result here, not an error.
# Never let it terminate the script or poison the pipeline status.
includers() {
  # shellcheck disable=SC2086  # ROOTS is a deliberate word list
  grep -rlF --include="$2" -e "\"$1\"" -e "<$1>" ${ROOTS} 2>/dev/null || true
}

# The compilation database, when given: a TU absent from it would lint nothing
# and exit 0, a false green, so it is dropped (and listed on stderr).
: > "${WORK}/dropped"
if [ -n "${COMPDB}" ] && [ -s "${COMPDB}" ]; then
  # Workspace-relative "file" values; tolerate a ./ or /workspace/ prefix.
  grep -oE '"file": *"[^"]+"' "${COMPDB}" 2>/dev/null \
    | sed -E 's/^"file": *"//; s/"$//; s#^\./##; s#^/workspace/##' \
    | sort -u > "${WORK}/compdb-files" || true
  if ! grep -qE '^(lib|src|test)/' "${WORK}/compdb-files"; then
    echo "lint-scope-expand: ${COMPDB} has no lib/, src/ or test/ entries" >&2
    exit 2
  fi
elif [ -n "${COMPDB}" ]; then
  echo "lint-scope-expand: ${COMPDB} is missing or empty" >&2
  exit 2
fi

# A header with no direct .cc includer: follow it transitively through the
# headers that include it (fixpoint, cycle-safe) and print the .cc files that
# include any header in that closure.
transitive_includers() {
  : > "${WORK}/t_closure"
  printf '%s\n' "$1" > "${WORK}/t_frontier"
  while [ -s "${WORK}/t_frontier" ]; do
    : > "${WORK}/t_next"
    while read -r h; do
      [ -z "${h}" ] && continue
      grep -qxF "${h}" "${WORK}/t_closure" 2>/dev/null && continue
      printf '%s\n' "${h}" >> "${WORK}/t_closure"
      includers "${h}" "*.h"   >> "${WORK}/t_next"
      includers "${h}" "*.hpp" >> "${WORK}/t_next"
      includers "${h}" "*.cc"
    done < "${WORK}/t_frontier"
    sort -u "${WORK}/t_next" -o "${WORK}/t_next"
    mv "${WORK}/t_next" "${WORK}/t_frontier"
  done
}

# The compilation database, when given: a TU absent from it would lint nothing
# and exit 0, a false green, so it is dropped (and listed on stderr).
: > "${WORK}/dropped"
if [ -n "${COMPDB}" ] && [ -s "${COMPDB}" ]; then
  # Workspace-relative "file" values; tolerate a ./ or /workspace/ prefix.
  grep -oE '"file": *"[^"]+"' "${COMPDB}" 2>/dev/null \
    | sed -E 's/^"file": *"//; s/"$//; s#^\./##; s#^/workspace/##' \
    | sort -u > "${WORK}/compdb-files" || true
  if ! grep -qE '^(lib|src|test)/' "${WORK}/compdb-files"; then
    echo "lint-scope-expand: ${COMPDB} has no lib/, src/ or test/ entries" >&2
    exit 2
  fi
elif [ -n "${COMPDB}" ]; then
  echo "lint-scope-expand: ${COMPDB} is missing or empty" >&2
  exit 2
fi

# Carve-outs that mirror the lint job's changed-.cc filter: the vendored 1.15
# JS and HTML kernel TUs are style-lint exceptions and are never tidied, and
# the Windows-only TU never reaches the Linux compilation database.
# Keep this list in lockstep with lint-select-scope.sh.
#
# An empty scope must emit NOTHING, not a blank line: a blank line would reach
# clang-tidy as an empty path argument and silently widen the lint.
# filter_tus reads TU paths on stdin and prints those that may be linted.
filter_tus() {
  grep -v '^[[:space:]]*$' 2>/dev/null \
  | grep -vE '^lib/js/(js_[a-z_0-9]+\.(h|cc)|source_map\.h|corpus/)' \
  | grep -vE '^lib/html/(content_type|doctype|empty_html_filter|html_element|html_event|html_filter|html_keywords|html_lexer|html_name|html_node|html_parse|html_parse_probe|html_parse_recorder|html_writer_filter)\.(h|cc|gperf)$' \
  | grep -vE '^src/proto/notification_sender_win\.cc$' \
  | sort -u > "${WORK}/f_in" || true
  if [ -n "${COMPDB}" ]; then
    comm -23 "${WORK}/f_in" "${WORK}/compdb-files" >> "${WORK}/dropped" || true
    comm -12 "${WORK}/f_in" "${WORK}/compdb-files" || true
  else
    cat "${WORK}/f_in"
  fi
}

# Seed with the changed .cc files (each is its own TU), then add the .cc files
# that include each changed header directly. "Has a direct includer" is decided
# AFTER the carve-out and database filter, so a header whose direct includers
# are all dropped still gets the transitive fallback.
: > "${WORK}/targets"
[ -s "${CC_LIST}" ] && filter_tus < "${CC_LIST}" >> "${WORK}/targets"
if [ -s "${HDR_LIST}" ]; then
  sort -u "${HDR_LIST}" > "${WORK}/headers"
  while read -r hdr; do
    [ -z "${hdr}" ] && continue
    includers "${hdr}" "*.cc" | filter_tus > "${WORK}/direct"
    if [ -s "${WORK}/direct" ]; then
      cat "${WORK}/direct" >> "${WORK}/targets"
    else
      transitive_includers "${hdr}" | filter_tus >> "${WORK}/targets"
    fi
  done < "${WORK}/headers"
fi

if [ -s "${WORK}/dropped" ]; then
  sort -u "${WORK}/dropped" -o "${WORK}/dropped"
  echo "lint-scope-expand: $(wc -l < "${WORK}/dropped" | tr -d ' ') TU(s) not in the compilation database, not linted:" >&2
  sed 's/^/  /' "${WORK}/dropped" >&2
fi
sort -u "${WORK}/targets"
