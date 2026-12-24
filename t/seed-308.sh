#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.

# Seed the volumes for t/308-page-reuse.t.
# Called by tools/run-test-nginx.sh or the test's BEGIN block.
# Supports both local (bazel-bin/) and Docker (SEED_TEST_CACHE env var).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SEED="${SEED_TEST_CACHE:-${REPO_ROOT}/bazel-bin/tools/seed_test_cache}"

if [ ! -x "$SEED" ]; then
  echo "Error: seed_test_cache not found at $SEED"
  exit 1
fi

SITE=(--site_listen "0.0.0.0:${TEST_NGINX_SERVER_PORT:-${TEST_NGINX_PORT:-1984}}"
  --site_names 'localhost')

dir=/tmp/pspage-308
vol="${dir}/cache.vol"
mkdir -p "$dir"
rm -f "${vol}"* "${vol%.vol}"-*.vol
"$SEED" "${SITE[@]}" --cache "$vol" --create_only

# Entries as an earlier version stored them, and one that no version stores.
page() {  # page URL [seed options...]
  local url="$1"
  shift
  "$SEED" "${SITE[@]}" --cache "$vol" --url "$url" --host localhost \
    --scheme http --content_type html --mask 0x08 \
    --content "<html><body>stored copy</body></html>" "$@"
}
page /old/plain
page /old/private --origin_cc "private, max-age=600" --origin_etag '"v1"'
page /old/hints
"$SEED" "${SITE[@]}" --cache "$vol" --url /old/hints --host localhost \
  --scheme http --mask 0x1C --content "/hint.css"

# A Markdown copy counts as current while its hash is the page's live one.
hash=$(printf 'ef%.0s' $(seq 32))
markdown() {  # markdown URL [seed options for the page...]
  page "$@"
  "$SEED" "${SITE[@]}" --cache "$vol" --url "$1" --host localhost --scheme http \
    --mask 0x3C --content_hex "$hash"
  "$SEED" "${SITE[@]}" --cache "$vol" --url "$1" --host localhost --scheme http \
    --mask 0x7C --content_type other --origin_ct text/markdown \
    --origin_html_hash "$hash" --content "# markdown"
}
markdown /old/md
markdown /old/md-nocache --origin_cc "no-cache"
markdown /old/md-fresh --origin_cc "max-age=600"

# Past the lifetime its origin stated, once this script is done.
page /old/expired --origin_cc "max-age=2"
# Stored by a version that did not look at what the page says itself.
page /old/nonce --origin_etag '"v1"' --content "<html><head><meta \
http-equiv='Content-Security-Policy' content=\"script-src 'nonce-abc'\">\
</head><body>stored copy</body></html>"
sleep 3
