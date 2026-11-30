#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Pre-create EMPTY cache volumes for t/305-rewritten-request-key.t: every test
# starts from a volume with no entries, so its MISS/HIT assertions stay
# deterministic on repeated prove invocations.
# Supports both local (bazel-bin/) and Docker (SEED_TEST_CACHE env var).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"

SEED="${SEED_TEST_CACHE:-${REPO_ROOT}/bazel-bin/tools/seed_test_cache}"

if [ ! -x "$SEED" ]; then
  echo "Error: seed_test_cache not found at $SEED"
  echo "  Local: bazel build //tools:seed_test_cache"
  echo "  Docker: set SEED_TEST_CACHE env var"
  exit 1
fi

SITE=(--site_listen "0.0.0.0:${TEST_NGINX_SERVER_PORT:-${TEST_NGINX_PORT:-1984}}"
  --site_names 'localhost')

for n in $(seq 1 22); do
  vol="/tmp/test-ps-305-${n}.vol"
  rm -f "${vol}"* "${vol%.vol}"-*.vol
  "$SEED" "${SITE[@]}" --cache "$vol" --create_only
done

# t/305 TEST 14: an entry under the key a directory index has always used,
# the index file's own path.
"$SEED" "${SITE[@]}" \
  --cache /tmp/test-ps-305-14.vol \
  --url "/ix/index.html" \
  --host "localhost" \
  --scheme http \
  --content "seeded" \
  --content_type css \
  --mask 0x08
