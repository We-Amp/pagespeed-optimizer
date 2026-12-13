#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Seed the cache for t/115-vouch-hosts.t: for each server block in the test
# (its listener and server names), a /llms.txt index and a Markdown copy of
# /md under each hostname the tests ask that block for.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"

SEED="${SEED_TEST_CACHE:-${REPO_ROOT}/bazel-bin/tools/seed_test_cache}"

if [ ! -x "$SEED" ]; then
  echo "Error: seed_test_cache not found at $SEED"
  echo "  Local: bazel build //tools:seed_test_cache"
  echo "  Docker: set SEED_TEST_CACHE env var"
  exit 1
fi

port="${TEST_NGINX_SERVER_PORT:-${TEST_NGINX_PORT:-1984}}"
p_regex=$((port + 41))
p_list=$((port + 42))
p_exact=$((port + 43))
p_catchall=$((port + 44))
p_trailing=$((port + 45))
other_port=65000
[ "$p_list" = "$other_port" ] && other_port=65001

dir=/tmp/psvouch-115
vol="${dir}/cache.vol"
mkdir -p "$dir"
rm -f "${vol}"* "${vol%.vol}"-*.vol

hash=$(printf 'cd%.0s' $(seq 32))
seed_host() {  # listen names host
  local site=(--site_listen "$1" --site_names "$2")
  local key=(--cache "$vol" --host "$3" --scheme http)
  "$SEED" "${site[@]}" "${key[@]}" --url /llms.txt --content_type other \
    --mask 0x8C --content "# index for $3"
  "$SEED" "${site[@]}" "${key[@]}" --url /md --content_type html --mask 0x08 \
    --origin_cc "public, max-age=600" --content "<html><body>page</body></html>"
  "$SEED" "${site[@]}" "${key[@]}" --url /md --mask 0x3C --content_hex "$hash"
  "$SEED" "${site[@]}" "${key[@]}" --url /md --mask 0x7C --content_type other \
    --origin_ct text/markdown --origin_html_hash "$hash" \
    --content "# markdown for $3"
}

regex='~^www\.wild\.'
seed_host "127.0.0.1:${p_regex}" "$regex" www.wild.test
seed_host "127.0.0.1:${p_list}" "$regex" www.wild.test
seed_host "127.0.0.1:${p_list}" "$regex" www.wild.other.test
seed_host "127.0.0.1:${p_list}" "$regex" "www.wild.test:${p_list}"
seed_host "127.0.0.1:${p_list}" "$regex" "www.wild.test:${other_port}"
seed_host "127.0.0.1:${p_exact}" "exact.test,${regex}" exact.test
seed_host "127.0.0.1:${p_exact}" "exact.test,${regex}" www.wild.test
seed_host "127.0.0.1:${p_catchall}" "_" _
seed_host "127.0.0.1:${p_trailing}" "www.wild.*" www.wild.other.test
