#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# Is critical CSS really inlined on an ordinary page?  The page states a
# lifetime and has two stylesheets on its own site.  The setup is the
# documented Docker one, with browser analysis on and nothing forced.
#
#   WORKER_IMAGE=... NGINX_IMAGE=... tools/critical-css-check/run.sh
#
# The images are those of docker/Dockerfile.worker* and Dockerfile.nginx*, or
# published ones.  Results go to OUT_DIR (default: a new temporary folder).

set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
: "${WORKER_IMAGE:?set WORKER_IMAGE}" "${NGINX_IMAGE:?set NGINX_IMAGE}"
export WORKER_IMAGE NGINX_IMAGE
export COMPOSE_PROJECT_NAME="${COMPOSE_PROJECT_NAME:-critical-css-check-$$}"
OUT_DIR="${OUT_DIR:-$(mktemp -d)}"
mkdir -p "$OUT_DIR"

# shellcheck disable=SC2329  # called by the trap
cleanup() { docker compose down --remove-orphans -v >/dev/null 2>&1 || true; }
trap cleanup EXIT
docker compose up -d

started=no
for _ in $(seq 60); do
  case "$(docker compose logs worker 2>/dev/null)" in *'Chrome started'*) started=yes; break ;; esac
  sleep 1
done
if [ "$started" = no ]; then
  echo "FAIL the worker's browser did not start within 60 seconds"
  docker compose logs --no-color worker 2>&1 | tee "$OUT_DIR/worker.log" | tail -n 100
  echo "results: $OUT_DIR"
  exit 1
fi

rc=0
docker run --rm --name "${COMPOSE_PROJECT_NAME}-visitor" \
  --network "${COMPOSE_PROJECT_NAME}_default" \
  -v "$PWD/check.mjs:/check.mjs:ro" -v "$OUT_DIR:/out" \
  mcr.microsoft.com/playwright:v1.58.2-noble bash -c \
  'mkdir -p /tmp/pw && cd /tmp/pw && npm install --no-audit --no-fund --silent playwright@1.58.2 >/dev/null && node /check.mjs' || rc=$?
docker compose logs --no-color worker > "$OUT_DIR/worker.log" 2>&1 || true
if [ "$rc" -ne 0 ]; then
  grep -oE '"message":"[^"]*(Critical-CSS|Critical CSS|Async-CSS|Sub-resource|Chrome exited|sandbox|inline budget)[^"]*"' \
    "$OUT_DIR/worker.log" | sort | uniq -c || true
fi
echo "results: $OUT_DIR"
exit "$rc"
