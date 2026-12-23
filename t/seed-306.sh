#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.

# Seed cache for t/306-client-directives.t: /tmp/test-ps-306.vol holds, under
# numbered URLs so that every test has its own, fresh pages (/page-N) and
# stylesheets (/file-N).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"

SEED="${SEED_TEST_CACHE:-${REPO_ROOT}/bazel-bin/tools/seed_test_cache}"

if [ ! -x "$SEED" ]; then
  echo "Error: seed_test_cache not found at $SEED"
  echo "  Local: bazel build //tools:seed_test_cache"
  echo "  Docker: set SEED_TEST_CACHE env var"
  exit 1
fi

vol=/tmp/test-ps-306.vol
rm -f "${vol}"* "${vol%.vol}"-*.vol
key=(--site_listen "0.0.0.0:${TEST_NGINX_SERVER_PORT:-${TEST_NGINX_PORT:-1984}}"
  --site_names localhost --cache "$vol" --host localhost --scheme http
  --mask 0x08)
for n in $(seq 1 20); do
  "$SEED" "${key[@]}" --url "/page-$n" --content_type html \
    --origin_cc "public, max-age=600" --content "stored"
  "$SEED" "${key[@]}" --url "/file-$n" --content_type css \
    --origin_cc "public, max-age=600" --content "stored"
done
