#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Files and cache volumes for t/117-same-second-change.t.
#
# Without an argument (the test's BEGIN block, or tools/run-test-nginx.sh): the
# directories in their first state.  As "seed-117.sh change <dir>", beside a
# running nginx: sends one request, so that nginx has read the first state,
# and then replaces the published files the way the optimizer does, by renaming
# a new file over the old one.  Every version gets the same modification time,
# the strictest form of "written twice within one second".
# Supports both local (bazel-bin/) and Docker (SEED_TEST_CACHE env var).
set -euo pipefail

BASE=/tmp/psstamp-117
PORT="${TEST_NGINX_SERVER_PORT:-${TEST_NGINX_PORT:-1984}}"

# publish <file>: replaces it with stdin.
publish() {
  cat > "$1.tmp"
  touch -t 202401010000.00 "$1.tmp"
  mv -f "$1.tmp" "$1"
}

config() {
  printf 'version=1\nweb_bot_auth=%s\nrsl_cap_enforcement=%s\n' "$1" "$2"
  printf 'web_bot_auth_directory_hosts=keys.example.com\n'
  printf 'web_bot_auth_shared_directory_hosts=\n'
  printf 'rsl_cap_directory_hosts=keys.example.com\n'
  printf 'rsl_cap_shared_directory_hosts=\n'
}

if [ "${1:-}" = "change" ]; then
  sleep 2
  perl -MIO::Socket::INET -e '
    my $s = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $ARGV[0],
                                  Timeout => 5) or die "connect: $!";
    print $s "GET /t HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    print while <$s>;' "$PORT"
  case "$2" in
    config) config true false | publish "$BASE/config/pagespeed-shared.conf" ;;
    wba) echo "not a key file, 2" | publish "$BASE/wba/pagespeed-webbotauth-keys.conf" ;;
    rsl) echo "not a key file, 2" | publish "$BASE/rsl/pagespeed-rslcap-keys.conf" ;;
  esac
  exit 0
fi

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"

# Allow override via environment (used by docker-test-nginx.sh)
SEED="${SEED_TEST_CACHE:-${REPO_ROOT}/bazel-bin/tools/seed_test_cache}"

if [ ! -x "$SEED" ]; then
  echo "Error: seed_test_cache not found at $SEED"
  echo "  Local: bazel build //tools:seed_test_cache"
  echo "  Docker: set SEED_TEST_CACHE env var"
  exit 1
fi

rm -rf "$BASE"
mkdir -p "$BASE/config" "$BASE/wba" "$BASE/rsl"
for dir in config wba rsl; do
  "$SEED" --site_listen "0.0.0.0:$PORT" --site_names 'localhost' \
    --cache "$BASE/$dir/cache.vol" --create_only
done
# "fals" is read as off, and keeps both versions at the same size.
config fals false | publish "$BASE/config/pagespeed-shared.conf"
config true false | publish "$BASE/wba/pagespeed-shared.conf"
config false true | publish "$BASE/rsl/pagespeed-shared.conf"
echo "not a key file, 1" | publish "$BASE/wba/pagespeed-webbotauth-keys.conf"
echo "not a key file, 1" | publish "$BASE/rsl/pagespeed-rslcap-keys.conf"
