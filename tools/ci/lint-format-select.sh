#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# Print the C/C++ files the clang-format step must check, one per line.
#
# Run from the repository root. Environment:
#   FORMAT_MODE   full | changed   (from tools/ci/lint-select-scope.sh)
#   FORMAT_LIST   the changed-file list (default .lint-format-files.txt)
#
# full:    every formatted file in the tree.
# changed: the tree files that are named in FORMAT_LIST. A missing list means
#          the scope step broke (it always writes the list), so fail closed.
#          An empty list means no C/C++ file changed: print nothing, exit 0.
#
# The filter reads ALL of the find output. A filter that exits early (grep -f
# with an empty pattern file does) makes find die of SIGPIPE, and under
# pipefail that fails the step although nothing is wrong.
set -euo pipefail

FORMAT_MODE="${FORMAT_MODE:-full}"
FORMAT_LIST="${FORMAT_LIST:-.lint-format-files.txt}"

if [ "${FORMAT_MODE}" = "changed" ]; then
  if [ ! -f "${FORMAT_LIST}" ]; then
    echo "::error::clang-format: FORMAT_MODE=changed but ${FORMAT_LIST} is missing -- the lint scope step did not write it" >&2
    exit 1
  fi
  if [ ! -s "${FORMAT_LIST}" ]; then
    echo "clang-format: no changed C/C++ files to check" >&2
    exit 0
  fi
fi

# The ! -path excludes mirror the vendored-name invariants: the vendored 1.15
# kernels keep their canonical formatting (style-lint carve-out ONLY; see
# lib/js/CLAUDE.md and lib/html/CLAUDE.md). The compat/ dirs stay
# format-checked. The lib/js entries are find globs, deliberately broader than
# the js_[a-z_0-9]+ lint stems (find -path cannot express that class); the
# lib/html entries are the EXACT vendored names.
select_all() {
  find lib src test/lib test/src test/test_util -type f \
    \( -name "*.cc" -o -name "*.cpp" -o -name "*.h" -o -name "*.hpp" \) \
    ! -path "lib/js/js_*" ! -path "lib/js/source_map.h" \
    ! -path "lib/js/corpus/*" \
    ! -path "lib/html/content_type.h" ! -path "lib/html/content_type.cc" \
    ! -path "lib/html/doctype.h" ! -path "lib/html/doctype.cc" \
    ! -path "lib/html/empty_html_filter.h" ! -path "lib/html/empty_html_filter.cc" \
    ! -path "lib/html/html_element.h" ! -path "lib/html/html_element.cc" \
    ! -path "lib/html/html_event.h" ! -path "lib/html/html_event.cc" \
    ! -path "lib/html/html_filter.h" ! -path "lib/html/html_filter.cc" \
    ! -path "lib/html/html_keywords.h" ! -path "lib/html/html_keywords.cc" \
    ! -path "lib/html/html_lexer.h" ! -path "lib/html/html_lexer.cc" \
    ! -path "lib/html/html_name.h" \
    ! -path "lib/html/html_node.h" ! -path "lib/html/html_node.cc" \
    ! -path "lib/html/html_parse.h" ! -path "lib/html/html_parse.cc" \
    ! -path "lib/html/html_parse_probe.cc" ! -path "lib/html/html_parse_recorder.h" \
    ! -path "lib/html/html_writer_filter.h" ! -path "lib/html/html_writer_filter.cc"
}

if [ "${FORMAT_MODE}" = "changed" ]; then
  # awk reads the list, then every line of stdin: no early exit, no SIGPIPE.
  select_all | awk 'NR == FNR { want[$0] = 1; next } ($0 in want)' "${FORMAT_LIST}" -
else
  select_all
fi
