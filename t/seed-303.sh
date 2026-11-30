#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Seed cache for t/303-decoded-path-key.t: entries under the keys the module
# builds from r->uri, the percent-decoded request path.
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

VOL=/tmp/test-ps-303-1.vol

rm -f "${VOL}"* "${VOL%.vol}"-*.vol

# "/m\xC3\xBC.css": the UTF-8 bytes of "/mü.css", as r->uri holds them for a
# request of /m%C3%BC.css.
"$SEED" "${SITE[@]}" \
  --cache "$VOL" \
  --url $'/m\xC3\xBC.css' \
  --host "localhost" \
  --scheme http \
  --content "u{color:red}" \
  --content_type css \
  --mask 0x08

# "/a b.css", as r->uri holds a request of /a%20b.css.
"$SEED" "${SITE[@]}" \
  --cache "$VOL" \
  --url "/a b.css" \
  --host "localhost" \
  --scheme http \
  --content "s{color:blue}" \
  --content_type css \
  --mask 0x08

# "/d/b.css": r->uri for a request of /d/a%2F..%2Fb.css, which is not
# served from the cache (t/303 TEST 3); /d/b.css reads it (TEST 6).
"$SEED" "${SITE[@]}" \
  --cache "$VOL" \
  --url "/d/b.css" \
  --host "localhost" \
  --scheme http \
  --content "d{color:green}" \
  --content_type css \
  --mask 0x08

# "/x/y.css": r->uri for a request of /%2Fx/y.css (merge_slashes on), which
# is not served from the cache.
"$SEED" "${SITE[@]}" \
  --cache "$VOL" \
  --url "/x/y.css" \
  --host "localhost" \
  --scheme http \
  --content "x{color:teal}" \
  --content_type css \
  --mask 0x08

# "//x/y.css": r->uri for a request of /%2Fx/y.css (merge_slashes off),
# which is not served from the cache.
"$SEED" "${SITE[@]}" \
  --cache "$VOL" \
  --url "//x/y.css" \
  --host "localhost" \
  --scheme http \
  --content "xx{color:navy}" \
  --content_type css \
  --mask 0x08
