#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# Tests docker/lib-nginx-conf.sh: how the nginx and combined images turn
# PAGESPEED_SERVER_NAME, PAGESPEED_TRUST_X_FORWARDED_PROTO and
# PAGESPEED_HTML_MAX_AGE into their nginx config, and which values they refuse.
# Runs the shell code against deploy/nginx.conf.example; needs no Docker.
#
# Usage:  bash tools/ci/test_nginx_env.sh

set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
lib="$root/docker/lib-nginx-conf.sh"
template="$root/deploy/nginx.conf.example"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
failures=0
pass() { echo "  ok    $*"; }
fail() { failures=$((failures + 1)); echo "  FAIL  $*"; }

# envsubst comes with the images, not with every machine that runs this.
if ! command -v envsubst >/dev/null 2>&1; then
  mkdir -p "$tmp/bin"
  # shellcheck disable=SC2016
  printf '%s\n' '#!/bin/sh' \
    'exec sed -e "s/\${BACKEND_HOST}/$BACKEND_HOST/" -e "s/\${BACKEND_PORT}/$BACKEND_PORT/"' \
    > "$tmp/bin/envsubst"
  chmod +x "$tmp/bin/envsubst"
  PATH="$tmp/bin:$PATH"
fi

# run [VAR=VALUE...]: render the template as an entrypoint does. The config is
# in $tmp/conf, everything printed in $out; returns the exit status.
run() {
  : > "$tmp/conf"
  # shellcheck disable=SC2016
  out="$(env -i PATH="$PATH" BACKEND_HOST=origin BACKEND_PORT=8081 "$@" bash -c '
    set -euo pipefail
    . "$1"
    ps_nginx_env_check
    ps_render_nginx_conf "$2" "$3"
    ps_nginx_env_unused "$3"
  ' _ "$lib" "$template" "$tmp/conf" 2>&1)"
}

# has REGEX | lacks REGEX: a line of the rendered config, comments included.
has() { grep -qE "$1" "$tmp/conf"; }

echo "== nothing set: only the backend is filled in"
if run && [ -z "$out" ] \
  && diff <(sed -e 's/\${BACKEND_HOST}:\${BACKEND_PORT}/origin:8081/' "$template") "$tmp/conf" >/dev/null; then
  pass "the config is the template with the backend"
else
  fail "the config differs from the template: $out"
fi
if run PAGESPEED_SERVER_NAME= PAGESPEED_TRUST_X_FORWARDED_PROTO=false PAGESPEED_HTML_MAX_AGE= \
  && diff <(sed -e 's/\${BACKEND_HOST}:\${BACKEND_PORT}/origin:8081/' "$template") "$tmp/conf" >/dev/null; then
  pass "empty values and false change nothing"
else
  fail "empty values or false changed the config: $out"
fi

echo "== PAGESPEED_SERVER_NAME"
long="$(printf 'a%.0s' $(seq 1 60)).$(printf 'b%.0s' $(seq 1 60)).example.com"
# accepted VALUE NAMES
accepted() {
  if run "PAGESPEED_SERVER_NAME=$1" && [ -z "$out" ] \
    && grep -qxF "        server_name $2;" "$tmp/conf" \
    && ! has '^ *server_name _;' && has '^    server_names_hash_bucket_size 512;$' \
    && [ "$(grep -cE '^ *server_name ' "$tmp/conf")" = 1 ]; then
    pass "'$1' gives server_name $2"
  else
    fail "'$1': expected server_name $2, got: $out $(grep -E 'server_name' "$tmp/conf")"
  fi
}
accepted www.example.com www.example.com
accepted "example.com www.example.com" "example.com www.example.com"
accepted " example.com, www.example.com ,*.example.org " "example.com www.example.com *.example.org"
accepted localhost localhost
accepted Shop-1.Example.com Shop-1.Example.com
accepted "$long" "$long"
# shellcheck disable=SC2016
for v in _ 'example.com;' 'example.com; pagespeed off' 'a.com
b.com;' 'www.example.*' 'a.*.com' '*' '*.' '*.com' '~^www' 'example..com' '.example.com' \
  'example.com.' '-a.com' 'a-.com' 'exa_mple.com' 'http://example.com' \
  'example.com:8080' 'example.com/x' '$host' '${x}' 'a&b.com' '\1' 'a{b' 'é.com' \
  "$(printf 'a%.0s' $(seq 1 64)).com" "$(printf 'abcdefg.%.0s' $(seq 1 32))com"; do
  if run "PAGESPEED_SERVER_NAME=$v"; then
    fail "PAGESPEED_SERVER_NAME='$v' was accepted: $(grep -E 'server_name' "$tmp/conf")"
  elif [[ "$out" == *"PAGESPEED_SERVER_NAME"*"is not a host name"* ]] && [ ! -s "$tmp/conf" ]; then
    pass "'$v' is refused with the reason"
  else
    fail "'$v' failed without the reason: $out"
  fi
done

echo "== PAGESPEED_TRUST_X_FORWARDED_PROTO"
if run PAGESPEED_TRUST_X_FORWARDED_PROTO=true && [ -z "$out" ] \
  && has '^        pagespeed_trust_x_forwarded_proto on;$'; then
  pass "true switches the directive on"
else
  fail "true: $out $(grep trust_x "$tmp/conf")"
fi
if run && ! has '^ *pagespeed_trust_x_forwarded_proto'; then
  pass "it is off by default"
else
  fail "the directive is on by default"
fi
for v in yes on 1 TRUE 'true;'; do
  if run "PAGESPEED_TRUST_X_FORWARDED_PROTO=$v"; then
    fail "PAGESPEED_TRUST_X_FORWARDED_PROTO='$v' was accepted"
  elif [[ "$out" == *"PAGESPEED_TRUST_X_FORWARDED_PROTO must be true or false"* ]]; then
    pass "'$v' is refused with the reason"
  else
    fail "'$v' failed without the reason: $out"
  fi
done

echo "== PAGESPEED_HTML_MAX_AGE"
if run PAGESPEED_HTML_MAX_AGE=300 && [ -z "$out" ] && has '^        pagespeed_html_max_age 300;$'; then
  pass "300 sets the directive"
else
  fail "300: $out"
fi
if run PAGESPEED_HTML_MAX_AGE=5m; then
  fail "PAGESPEED_HTML_MAX_AGE='5m' was accepted"
else
  pass "5m is refused"
fi

echo "== all three, and a config of your own"
if run PAGESPEED_SERVER_NAME=a.com PAGESPEED_TRUST_X_FORWARDED_PROTO=true PAGESPEED_HTML_MAX_AGE=60 \
  && has '^ *server_name a\.com;' && has '^ *pagespeed_trust_x_forwarded_proto on;' \
  && has '^ *pagespeed_html_max_age 60;' && [ -z "$out" ]; then
  pass "all three together"
else
  fail "all three together: $out"
fi
printf 'http {\n  server {\n    server_name other.com;\n  }\n}\n' > "$tmp/own"
# shellcheck disable=SC2016
out="$(env -i PATH="$PATH" PAGESPEED_SERVER_NAME=a.com PAGESPEED_TRUST_X_FORWARDED_PROTO=true \
  PAGESPEED_HTML_MAX_AGE=60 bash -c 'set -euo pipefail; . "$1"; ps_nginx_env_check; ps_nginx_env_unused "$2"' \
  _ "$lib" "$tmp/own" 2>&1)"
for v in PAGESPEED_SERVER_NAME PAGESPEED_TRUST_X_FORWARDED_PROTO PAGESPEED_HTML_MAX_AGE; do
  if [[ "$out" == *"$v is not used: this container runs an nginx config of your own."* ]]; then
    pass "$v: says that it is not used"
  else
    fail "$v: silent with a config of your own: $out"
  fi
done

echo "== both images use it"
for e in entrypoint-nginx.sh entrypoint-combined.sh; do
  for f in ps_nginx_env_check ps_render_nginx_conf ps_nginx_env_unused; do
    if grep -qE "^[[:space:]]*$f( |\$)" "$root/docker/$e"; then pass "$e calls $f"; else fail "$e does not call $f"; fi
  done
done
for f in Dockerfile.nginx Dockerfile.nginx.prebuilt Dockerfile.combined.prebuilt; do
  if grep -qxF 'COPY docker/lib-nginx-conf.sh /docker/lib-nginx-conf.sh' "$root/docker/$f"; then
    pass "$f copies the library"
  else
    fail "$f does not copy the library"
  fi
done

if [ "$failures" -gt 0 ]; then echo "$failures check(s) failed"; exit 1; fi
echo "test_nginx_env.sh: all checks passed"
