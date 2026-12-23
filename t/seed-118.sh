#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Files and cache volumes for t/118-keep-last-settings.t.
#
# Without an argument (the test's BEGIN block, or tools/run-test-nginx.sh): the
# directories in their first state.  As "seed-118.sh rsl" or "seed-118.sh open",
# beside a running nginx: sends the requests of that test and changes the
# published settings between them.
# Supports both local (bazel-bin/) and Docker (SEED_TEST_CACHE env var).
set -euo pipefail

BASE=/tmp/pskeep-118
PORT="${TEST_NGINX_SERVER_PORT:-${TEST_NGINX_PORT:-1984}}"

# publish <dir>: replaces the settings with stdin in one step.
publish() {
  cat > "$BASE/$1/new"
  mv -f "$BASE/$1/new" "$BASE/$1/pagespeed-shared.conf"
}

config() {
  printf 'version=1\nweb_bot_auth=%s\n' "$1"
  printf 'web_bot_auth_directory_hosts=keys.example.com\n'
  printf 'web_bot_auth_shared_directory_hosts=\n'
  printf 'rsl_cap_directory_hosts=keys.example.com\n'
  printf 'rsl_cap_shared_directory_hosts=\n'
  printf 'rsl_cap_enforcement=%s\n' "$2"
}

# request <dir> <label>: one line with the status and the verdict header, more
# than a second after the previous one, so that nginx has looked at the file.
request() {
  sleep 1.3
  perl -MIO::Socket::INET -e '
    my $s = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $ARGV[0],
                                  Timeout => 5) or die "connect: $!";
    print $s "GET /t HTTP/1.1\r\nHost: localhost\r\nSignature: sig1=:AAAA:\r\n"
      . "Connection: close\r\n\r\n";
    my $answer = do { local $/; <$s> };
    my ($status) = $answer =~ m{^HTTP/1\.1 (\d+)};
    my ($header) = $answer =~ m{^(x-verified-bot: [^\r]*)}mi;
    print join(" ", $ARGV[1], $status, defined $header ? lc $header : ()), "\n";
    ' "$PORT" "$2" >> "$BASE/$1/results"
}

case "${1:-}" in
  rsl)
    : > "$BASE/rsl/results"
    sleep 1
    request rsl whole
    config false true | head -c -3 | publish rsl
    request rsl cut
    request rsl cut
    rm -f "$BASE/rsl/pagespeed-shared.conf"
    request rsl gone
    config false false | sed 's/^version=1$/version=999/' | publish rsl
    touch -r "$BASE/rsl/pagespeed-shared.conf" "$BASE/rsl/time"
    request rsl newer
    request rsl newer
    config false false > "$BASE/rsl/new"
    touch -r "$BASE/rsl/time" "$BASE/rsl/new"
    mv -f "$BASE/rsl/new" "$BASE/rsl/pagespeed-shared.conf"
    request rsl repaired
    # The lines of this run only: the log is the next test's by then.
    perl -MIO::Socket::INET -e '
      my $s = IO::Socket::INET->new(PeerAddr => "127.0.0.1",
                                    PeerPort => $ARGV[0]) or die "connect: $!";
      print $s "GET /errlog HTTP/1.1\r\nHost: localhost\r\n"
        . "Connection: close\r\n\r\n";
      my $log = do { local $/; <$s> };
      for my $text ("is incomplete or damaged; keeping", "is not there; keeping",
                    "to the same release; keeping", "using defaults") {
        my $count = () = $log =~ /\Q$text\E/g;
        print "$text: $count\n";
      }' "$PORT" > "$BASE/rsl/count"
    exit 0
    ;;
  open)
    : > "$BASE/open/results"
    sleep 1
    # Cut off before the value of web_bot_auth.
    config true false | head -c 20 | publish open
    request open opened
    request open later
    echo 7 > "$BASE/open/cache.vol.gen"
    request open purged
    request open later
    exit 0
    ;;
esac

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
mkdir -p "$BASE/rsl" "$BASE/open"
for dir in rsl open; do
  "$SEED" --site_listen "0.0.0.0:$PORT" --site_names 'localhost' \
    --cache "$BASE/$dir/cache.vol" --create_only
done
config false true | publish rsl
config true false | publish open
