#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# build-url-fuzz-direct.sh - direct clang++ build of the URL fuzz harness
# (lib/base/url_util_fuzz.cc, over lib/base/url_util.cc) OUTSIDE bazel, for
# the nightly URL fuzz lanes. Same shape as build-js-fuzz-direct.sh: bazel's
# toolchains do not build a libFuzzer binary, so the lane compiles with
# clang directly.
#
# url_util needs the ada URL library. The script takes ada's release archive
# from the URL and sha256 that MODULE.bazel pins (parsed below, so a bump
# there reaches this lane without an edit here), verifies it, and compiles
# its unity source src/ada.cpp with ADA_INCLUDE_URL_PATTERN=0, as
# third_party/ada.BUILD does.
#
# Outputs into the directory named by $1 (default ${RUNNER_TEMP:-/tmp}/
# url-fuzz-bin):  replay  (deterministic main(), ASan+UBSan)
#                 fuzzer  (-DURL_UTIL_LIBFUZZER, libFuzzer+ASan+UBSan)
# Both modes are built on every run so neither can rot.
#
# Environment: CXX (default clang++-20); SANITIZERS (default
# -fsanitize=address,undefined; set it empty for a run without them).

set -euo pipefail

OUT_DIR="${1:-${RUNNER_TEMP:-/tmp}/url-fuzz-bin}"
CXX="${CXX:-clang++-20}"
SANITIZERS="${SANITIZERS--fsanitize=address,undefined}"

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
cd "$REPO_ROOT"

# --- The ada pin: the http_archive(name = "ada", ...) block of MODULE.bazel.
ada_block="$(awk '
  /^http_archive\(/ { block = ""; inside = 1 }
  inside { block = block $0 "\n" }
  inside && /^\)/ { inside = 0; if (block ~ /name = "ada",/) { printf "%s", block; exit } }
' MODULE.bazel)"
ada_sha="$(printf '%s' "$ada_block" | sed -n 's/.*sha256 = "\([0-9a-f]\{64\}\)".*/\1/p' | head -1)"
ada_url="$(printf '%s' "$ada_block" | sed -n 's/.*urls = \["\([^"]*\)".*/\1/p' | head -1)"
ada_prefix="$(printf '%s' "$ada_block" | sed -n 's/.*strip_prefix = "\([^"]*\)".*/\1/p' | head -1)"
if [ -z "$ada_sha" ] || [ -z "$ada_url" ] || [ -z "$ada_prefix" ]; then
  echo "ERROR: could not read the ada http_archive (url, sha256, strip_prefix) from MODULE.bazel" >&2
  exit 1
fi
case "$ada_url" in
  https://github.com/ada-url/ada/*) ;;
  *) echo "ERROR: unexpected ada archive URL: $ada_url" >&2; exit 1 ;;
esac

WORK="${OUT_DIR}/work"
ADA="${WORK}/ada"
mkdir -p "$OUT_DIR" "$WORK"

echo "== fetching ${ada_prefix} (${ada_url})"
tarball="${WORK}/ada.tar.gz"
curl -fsSL --retry 3 -o "$tarball" "$ada_url"
if command -v sha256sum >/dev/null; then
  echo "$ada_sha  $tarball" | sha256sum -c - >/dev/null
else
  [ "$(shasum -a 256 "$tarball" | awk '{print $1}')" = "$ada_sha" ]
fi
rm -rf "$ADA"
mkdir -p "$ADA"
tar xzf "$tarball" -C "$ADA" --strip-components=1
# The patches the bazel build applies on top of the release, in order, so the
# fuzzer runs the code that ships. Only the form MODULE.bazel uses is
# accepted: the attributes below and no others (so no patch_cmds, patch_tool,
# patch_strip, remote_patches or remote_file_urls, which change the tree in
# ways this script does not repeat), each set once, and `patches` as one
# literal list of //third_party strings with `patch_args = ["-p1"]`. Anything
# else stops the build rather than leaving the fuzzer on code that differs
# from the shipped build. The block is read with comments removed, on one
# line, with the spaces around each '=' made uniform.
ada_flat="$(printf '%s\n' "$ada_block" | sed 's/#.*$//' | tr '\n' ' ' |
  sed 's/[[:space:]]*=[[:space:]]*/ = /g')"
# attr_count <name>: how many times the block assigns the attribute <name>.
attr_count() {
  printf '%s' "$ada_flat" | grep -o "[[:space:](,]$1 = " | wc -l | tr -d ' '
}
for attr in $(printf '%s' "$ada_flat" |
    grep -o '[[:space:](,][A-Za-z_][A-Za-z0-9_]* = ' | tr -d ' (,=' | sort -u); do
  case "$attr" in
    name | build_file | patch_args | patches | sha256 | strip_prefix | urls) ;;
    *)
      echo "ERROR: the ada http_archive sets ${attr}, which this script does not handle" >&2
      exit 1
      ;;
  esac
  if [ "$(attr_count "$attr")" != 1 ]; then
    echo "ERROR: the ada http_archive sets ${attr} more than once" >&2
    exit 1
  fi
done
patch_list=""
if [ "$(attr_count patches)" = 1 ]; then
  # The list must be a literal one, closed by the attribute's ',' or the
  # block's ')': `patches = [...] + EXTRA` or `patches = PATCHES` stops here.
  list_re='[[:space:](,]patches = \[\([^]]*\)\][[:space:]]*[,)]'
  if ! printf '%s' "$ada_flat" | grep -q "$list_re"; then
    echo "ERROR: could not read the patches list of the ada http_archive" >&2
    exit 1
  fi
  patch_list="$(printf '%s' "$ada_flat" | sed -n "s/.*${list_re}.*/\\1/p")"
  args_re='[[:space:](,]patch_args = \(\[[^]]*\]\)[[:space:]]*[,)]'
  patch_args="$(printf '%s' "$ada_flat" | sed -n "s/.*${args_re}.*/\\1/p")"
  if [ -n "$(printf '%s' "$patch_list" | tr -d ' ,')" ] && [ "$patch_args" != '["-p1"]' ]; then
    echo "ERROR: the ada http_archive has patch_args ${patch_args:-(none)}; only [\"-p1\"] is supported" >&2
    exit 1
  fi
fi
# Every entry of the list is a quoted string; anything left over once the
# strings and separators are removed is something this script cannot read.
if [ -n "$(printf '%s' "$patch_list" | sed 's/"[^"]*"//g' | tr -d ' ,')" ]; then
  echo "ERROR: the ada patches list has an entry that is not a string: ${patch_list}" >&2
  exit 1
fi
listed=0
applied=0
if [ -n "$patch_list" ]; then
  command -v patch >/dev/null || {
    echo "ERROR: the ada http_archive lists patches, but patch is not installed" >&2
    exit 1
  }
  for label in $(printf '%s' "$patch_list" | grep -o '"[^"]*"' | tr -d '"'); do
    listed=$((listed + 1))
    case "$label" in
      //third_party:*) ;;
      *) echo "ERROR: ada patch ${label} is not a //third_party: label" >&2; exit 1 ;;
    esac
    patch_file="third_party/${label#//third_party:}"
    echo "== applying ${patch_file}"
    # --fuzz=0: bazel applies a patch exactly or not at all.
    patch -d "$ADA" -p1 --forward --fuzz=0 --quiet < "$patch_file"
    applied=$((applied + 1))
  done
fi
if [ "$applied" != "$listed" ]; then
  echo "ERROR: ${applied} of the ${listed} ada patches were applied" >&2
  exit 1
fi

# The same language level as the bazel build (.bazelrc).
STD="-std=c++23"
DEFINES="-DADA_INCLUDE_URL_PATTERN=0"
INCLUDES="-I. -I${ADA}/include"
SRCS="lib/base/url_util_fuzz.cc lib/base/url_util.cc"

echo "== building ada (CXX=${CXX}, sanitizers: ${SANITIZERS:-none})"
# ada is compiled twice: with the sanitizers for the replay binary, and with
# coverage instrumentation as well (-fsanitize=fuzzer-no-link) for the
# fuzzer, so the fuzzer is guided by ada's branches too.
# shellcheck disable=SC2086
"$CXX" $STD -O1 -g $SANITIZERS $DEFINES -I"${ADA}/include" \
  -c "${ADA}/src/ada.cpp" -o "${WORK}/ada-replay.o"
FUZZ_SAN="-fsanitize=fuzzer-no-link"
[ -n "$SANITIZERS" ] && FUZZ_SAN="-fsanitize=fuzzer-no-link,address,undefined"
# shellcheck disable=SC2086
"$CXX" $STD -O1 -g "$FUZZ_SAN" $DEFINES -I"${ADA}/include" \
  -c "${ADA}/src/ada.cpp" -o "${WORK}/ada-fuzz.o"

echo "== building replay binary"
# shellcheck disable=SC2086
"$CXX" $STD -O1 -g $SANITIZERS $DEFINES $INCLUDES $SRCS \
  "${WORK}/ada-replay.o" -o "${OUT_DIR}/replay"

FUZZ_LINK="-fsanitize=fuzzer"
[ -n "$SANITIZERS" ] && FUZZ_LINK="-fsanitize=fuzzer,address,undefined"
echo "== building libFuzzer binary (${FUZZ_LINK})"
# shellcheck disable=SC2086
"$CXX" $STD -O1 -g "$FUZZ_LINK" -DURL_UTIL_LIBFUZZER $DEFINES $INCLUDES \
  $SRCS "${WORK}/ada-fuzz.o" -o "${OUT_DIR}/fuzzer"

# The fuzzer binary must be libFuzzer's: -runs=1 exits 0 and prints its
# banner (build-js-fuzz-direct.sh explains the shadowed-main failure this
# catches).
echo "== main-identity smoke: fuzzer binary must be libFuzzer"
smoke_log="${WORK}/fuzz-smoke.log"
if ! "${OUT_DIR}/fuzzer" -runs=1 -max_len=64 >"$smoke_log" 2>&1 ||
  ! grep -q "INFO: Running with entropic power schedule" "$smoke_log"; then
  echo "ERROR: the fuzzer binary is not a working libFuzzer binary. Output:" >&2
  cat "$smoke_log" >&2
  exit 1
fi

echo "== built: ${OUT_DIR}/replay ${OUT_DIR}/fuzzer"
