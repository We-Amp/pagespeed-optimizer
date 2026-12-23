#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Pre-create the EMPTY cache volume for t/400-error-handling.t TEST 2, and
# the directories TEST 3 (empty, no volume), TEST 4 (unreadable) and TESTS 5
# and 6 (a damaged volume) use.
# Since #1319 the nginx module opens the cache resolve-only (volume_size=0)
# and cannot cold-create a volume, so the test needs a volume that exists
# but holds no entries.
# TEST 1 deliberately points at a genuinely missing volume — it is the
# resolve-only contract test and must NOT be seeded.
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

# TEST 6 runs this script again, as "seed-400.sh repair", beside the running
# nginx.  It plays the optimizer: after one request has found the volume
# damaged, it opens it with its size, as the optimizer does when it starts,
# which makes it usable again, and stores one entry.
if [ "${1:-}" = "repair" ]; then
  sleep 2
  perl -MIO::Socket::INET -e '
    my $s = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $ARGV[0],
                                  Timeout => 5) or die "connect: $!";
    print $s "GET /t HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    print while <$s>;' "${TEST_NGINX_SERVER_PORT:-${TEST_NGINX_PORT:-1984}}"
  exec "$SEED" "${SITE[@]}" --cache /tmp/test-ps-400-repair/cache.vol \
    --url "/style.css" --host "localhost" --scheme http \
    --content "h1{color:red}" --content_type css --mask 0x08
fi

for vol in /tmp/test-ps-400-2.vol; do
  # Drop leftovers from previous runs (the volume, its .gen stamp, .small
  # sibling, and Cyclone's fingerprint-named siblings) so every run starts
  # from a genuinely empty volume and the MISS assertions stay deterministic
  # on repeated prove invocations.
  rm -f "${vol}"* "${vol%.vol}"-*.vol
  "$SEED" "${SITE[@]}" --cache "$vol" --create_only
done

# TEST 3: an existing, empty directory the module waits in (no volume yet).
rm -rf /tmp/test-ps-400-wait
mkdir -p /tmp/test-ps-400-wait

# TEST 4: a directory the web-server user cannot list.
if [ -d /tmp/test-ps-400-locked ]; then chmod 700 /tmp/test-ps-400-locked; fi
rm -rf /tmp/test-ps-400-locked
mkdir -p /tmp/test-ps-400-locked
chmod 000 /tmp/test-ps-400-locked

# TEST 7: a volume every user can access.
rm -rf /tmp/test-ps-400-open
mkdir -p /tmp/test-ps-400-open
"$SEED" "${SITE[@]}" --cache /tmp/test-ps-400-open/cache.vol --create_only
chmod 0666 /tmp/test-ps-400-open/cache-*.vol
# The module attaches by the size the optimizer publishes (the default size of
# the seed tool), and then leaves the permissions as they are.
GEN="$(sed -n 's/.*kCacheDirGeneration *= *\([0-9][0-9]*\) *;.*/\1/p' \
  "$REPO_ROOT/src/worker/shared_config.h" | head -n 1)"
printf 'version=1\ncache_dir_generation=%s\nvolume_size=1073741824\n' "$GEN" \
  > /tmp/test-ps-400-open/pagespeed-shared.conf

# TESTS 5 and 6: a volume at its real name whose content is not a volume (16
# bytes, too short for a header).
for dir in /tmp/test-ps-400-damaged /tmp/test-ps-400-repair; do
  rm -rf "$dir"
  mkdir -p "$dir"
  "$SEED" "${SITE[@]}" --cache "$dir/cache.vol" --create_only
  for f in "$dir"/cache-*.vol; do
    [ -f "$f" ] || { echo "Error: no volume to damage at $f"; exit 1; }
    printf 'damaged volume!!' > "$f"
  done
done
