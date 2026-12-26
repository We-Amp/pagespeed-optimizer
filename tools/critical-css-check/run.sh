#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# Is critical CSS really inlined on an ordinary page?  The page states a
# lifetime and has two stylesheets on its own site.  The setup is the
# documented Docker one, with browser analysis on and nothing forced.  Two
# cases: an nginx.conf of your own, and the config inside the image with
# PAGESPEED_SERVER_NAME.
#
#   WORKER_IMAGE=... NGINX_IMAGE=... tools/critical-css-check/run.sh
#
# The images are those of docker/Dockerfile.worker* and Dockerfile.nginx*, or
# published ones.  Results go to a folder per case in OUT_DIR (default: a new
# temporary folder).  CASES="own-config" or "image-config" runs one of them.

set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
: "${WORKER_IMAGE:?set WORKER_IMAGE}" "${NGINX_IMAGE:?set NGINX_IMAGE}"
export WORKER_IMAGE NGINX_IMAGE
project="${COMPOSE_PROJECT_NAME:-critical-css-check-$$}"
out="${OUT_DIR:-$(mktemp -d)}"

# run_case NAME PAGE_URL COMPOSE_FILE...
run_case() {
  local name="$1" url="$2" OUT_DIR="$out/$1" started=no rc=0
  shift 2
  export COMPOSE_PROJECT_NAME="$project-$name"
  COMPOSE_FILE="$(IFS=:; echo "$*")"
  export COMPOSE_FILE COMPOSE_PATH_SEPARATOR=:
  mkdir -p "$OUT_DIR"
  echo "== $name"
  docker compose up -d
  for _ in $(seq 60); do
    case "$(docker compose logs worker 2>/dev/null)" in *'Chrome started'*) started=yes; break ;; esac
    sleep 1
  done
  if [ "$started" = no ]; then
    echo "FAIL the worker's browser did not start within 60 seconds"
    docker compose logs --no-color worker 2>&1 | tee "$OUT_DIR/worker.log" | tail -n 100
    rc=1
  else
    docker run --rm --name "${COMPOSE_PROJECT_NAME}-visitor" \
      --network "${COMPOSE_PROJECT_NAME}_default" -e PAGE_URL="$url" \
      -v "$PWD/check.mjs:/check.mjs:ro" -v "$OUT_DIR:/out" \
      mcr.microsoft.com/playwright:v1.58.2-noble bash -c \
      'mkdir -p /tmp/pw && cd /tmp/pw && npm install --no-audit --no-fund --silent playwright@1.58.2 >/dev/null && node /check.mjs' || rc=$?
    docker compose logs --no-color worker > "$OUT_DIR/worker.log" 2>&1 || true
    if [ "$rc" -ne 0 ]; then
      grep -oE '"message":"[^"]*(Critical-CSS|Critical CSS|Async-CSS|Sub-resource|PAGESPEED_SERVER_NAME|Chrome exited|sandbox|inline budget)[^"]*"' \
        "$OUT_DIR/worker.log" | sort | uniq -c || true
    fi
  fi
  docker compose down --remove-orphans -v >/dev/null 2>&1 || true
  echo "results: $OUT_DIR"
  return "$rc"
}

# shellcheck disable=SC2329  # called by the trap
cleanup() { docker compose down --remove-orphans -v >/dev/null 2>&1 || true; }
trap cleanup EXIT

failed=0
for c in ${CASES:-own-config image-config}; do
  case "$c" in
    own-config) run_case "$c" http://shop.test:8080/ docker-compose.yml docker-compose.own-config.yml || failed=1 ;;
    image-config)
      run_case "$c" http://shop.test/ docker-compose.yml docker-compose.image-config.yml || failed=1 ;;
    *) echo "unknown case: $c" >&2; exit 2 ;;
  esac
done
exit "$failed"
