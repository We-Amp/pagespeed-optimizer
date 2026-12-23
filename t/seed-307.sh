#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.

# Seed cache for t/307-html-max-age.t: /tmp/test-ps-307.vol holds a page the
# origin sent without Cache-Control (/plain), and one each with a max-age
# (/max-age) and with no-cache (/no-cache).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"

SEED="${SEED_TEST_CACHE:-${REPO_ROOT}/bazel-bin/tools/seed_test_cache}"

if [ ! -x "$SEED" ]; then
  echo "Error: seed_test_cache not found at $SEED"
  echo "  Local: bazel build //tools:seed_test_cache"
  echo "  Docker: set SEED_TEST_CACHE env var"
  exit 1
fi

vol=/tmp/test-ps-307.vol
rm -f "${vol}"* "${vol%.vol}"-*.vol
page=(--site_listen "0.0.0.0:${TEST_NGINX_SERVER_PORT:-${TEST_NGINX_PORT:-1984}}"
  --site_names localhost --cache "$vol" --host localhost --scheme http
  --mask 0x08 --content_type html --content "stored")
"$SEED" "${page[@]}" --url /plain
"$SEED" "${page[@]}" --url /max-age --origin_cc "public, max-age=600"
"$SEED" "${page[@]}" --url /no-cache --origin_cc "no-cache"
