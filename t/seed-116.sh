#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Pre-create EMPTY cache volumes for t/116-webbotauth-key-sources.t tests.
# Since #1319 the nginx module opens the cache resolve-only (volume_size=0)
# and cannot cold-create a volume, so the tests need volumes that exist but
# hold no entries.
# Called by tools/run-test-nginx.sh or the test's BEGIN block.
# Supports both local (bazel-bin/) and Docker (SEED_TEST_CACHE env var).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"

# Allow override via environment (used by docker-test-nginx.sh)
SEED="${SEED_TEST_CACHE:-${REPO_ROOT}/bazel-bin/tools/seed_test_cache}"

if [ ! -x "$SEED" ]; then
  echo "Error: seed_test_cache not found at $SEED"
  echo "  Local: bazel build //tools:seed_test_cache"
  echo "  Docker: set SEED_TEST_CACHE env var"
  exit 1
fi

# Entries go to the keyspace of the Test::Nginx server block the test
# requests reach: its listener and its server names.
SITE=(--site_listen "0.0.0.0:${TEST_NGINX_SERVER_PORT:-${TEST_NGINX_PORT:-1984}}"
  --site_names 'localhost')

# The test file creates a directory of its own for each run and passes it
# here as TEST_NGINX_WBA116_DIR (its BEGIN block runs this script). Run on
# its own, as the harness scripts run every seed script up front, there is
# nothing to seed yet.
DIR="${TEST_NGINX_WBA116_DIR:-}"
if [ -z "$DIR" ]; then
  echo "seed-116: TEST_NGINX_WBA116_DIR is not set; t/116 seeds its own volumes"
  exit 0
fi

# As for t/103, the volumes live in subdirectories that the test's perl
# prologue populates with the shared config and warmed key store: one per
# order the two key directories are configured in, one for two directories
# on one host, and two for a single directory.
seed_volumes() {
  local name="$1" count="$2" n vol
  mkdir -p "${DIR}/${name}"
  for n in $(seq 1 "$count"); do
    vol="${DIR}/${name}/test-ps-116-${name}-${n}.vol"
    "$SEED" "${SITE[@]}" --cache "$vol" --create_only
  done
}
seed_volumes ab 6
seed_volumes ba 6
seed_volumes same 3
seed_volumes one 2
seed_volumes old 2
