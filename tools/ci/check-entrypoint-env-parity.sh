#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# Environment-variable parity gate for the worker and combined entrypoints.
#
# docker/entrypoint-worker.sh (worker image) and docker/entrypoint-combined.sh
# (quick-start image) must honor the same PAGESPEED_* variables; the docs
# promise them "in the Docker images". The env -> flag mapping lives in
# docker/lib-worker-env.sh, sourced by both. This check fails when:
#   1. either entrypoint stops sourcing the shared library, or
#   2. the set of PAGESPEED_*/CACHE_SIZE/DATA_DIR variables referenced by the
#      two entrypoints (plus the libraries they source, and on the worker's
#      side docker/entrypoint-nginx.sh) differs, or
#   3. the shared mapping stops producing a flag for a variable it claims, or
#   4. an entrypoint or the systemd unit does not pass its default cache size
#      before CACHE_SIZE.
#
# Usage:  bash tools/ci/check-entrypoint-env-parity.sh
# Exit:   0 parity holds, 1 a violation was found.

set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
d="$root/docker"
rc=0

# Variable names referenced on non-comment lines of the given files.
vars_of() {
  cat "$@" | grep -vE '^[[:space:]]*#' \
    | grep -oE '\b(PAGESPEED_[A-Z0-9_]+|CACHE_SIZE|DATA_DIR)\b' | sort -u
}

for e in entrypoint-nginx.sh entrypoint-combined.sh; do
  if ! grep -qE '^[[:space:]]*\. "\$_PS_NGINX_LIB"' "$d/$e"; then
    echo "FAIL: docker/$e does not source lib-nginx-conf.sh" >&2; rc=1
  fi
done
for e in entrypoint-worker.sh entrypoint-combined.sh; do
  if ! grep -qE '^[[:space:]]*\. "\$_PS_ENV_LIB"' "$d/$e"; then
    echo "FAIL: docker/$e does not source lib-worker-env.sh" >&2; rc=1
  fi
  if ! grep -q 'ps_worker_env_args' "$d/$e"; then
    echo "FAIL: docker/$e does not call ps_worker_env_args" >&2; rc=1
  fi
done

shared=("$d/lib-worker-env.sh" "$d/lib-cache-perms.sh")
nginx_lib="$d/lib-nginx-conf.sh"
# The combined image runs nginx too, so it also honors the nginx image's own.
w="$(vars_of "$d/entrypoint-worker.sh" "$d/entrypoint-nginx.sh" "$nginx_lib" "${shared[@]}")"
c="$(vars_of "$d/entrypoint-combined.sh" "$nginx_lib" "${shared[@]}")"
if [ "$w" != "$c" ]; then
  echo "FAIL: entrypoints handle different variable sets:" >&2
  diff <(echo "$w") <(echo "$c") >&2
  rc=1
fi

# Container arguments (docker run IMAGE --flag, Helm worker.extraArgs) must
# reach the worker: each entrypoint appends "$@" to the worker's arguments.
for e in entrypoint-worker.sh entrypoint-combined.sh; do
  if ! grep -vE '^[[:space:]]*#' "$d/$e" \
      | grep -qE '(factory_worker .*|WARGS\+=\()"\$@"'; then
    echo "FAIL: docker/$e does not pass container arguments to the worker" >&2; rc=1
  fi
done

# A CACHE_SIZE no cache fits in leaves the --cache-size before it in force.
# That one must be the default the image or the package sets.
want="$(sed -n 's/^ENV CACHE_SIZE=//p' "$d/Dockerfile.worker")"
for f in docker/Dockerfile.worker.prebuilt docker/Dockerfile.combined.prebuilt \
  deploy/pagespeed-optimizer.service; do
  got="$(sed -n -E 's/^(ENV |Environment=)CACHE_SIZE=//p' "$root/$f")"
  if [ -z "$want" ] || [ "$got" != "$want" ]; then
    echo "FAIL: $f sets CACHE_SIZE=$got, docker/Dockerfile.worker $want" >&2; rc=1
  fi
done
for f in docker/entrypoint-worker.sh docker/entrypoint-combined.sh \
  deploy/pagespeed-optimizer.service; do
  got="$(sed -n -E 's/^ *--cache-size ([^ ]+).*/\1/p' "$root/$f" | head -1)"
  if [ "$got" != "$want" ]; then
    echo "FAIL: the first --cache-size in $f is $got, not the default $want" >&2; rc=1
  fi
done

# Behavioral: every flag-mapped variable in the library yields its flag.
out="$(env -i PATH="$PATH" bash -c '
  . "$1"
  export PAGESPEED_API_READ_OPEN=true PAGESPEED_CONSOLE_DIR=/c
  export PAGESPEED_ENABLE_BROWSER_ANALYSIS=true PAGESPEED_ALLOW_PRIVATE_URLS=true
  export PAGESPEED_AGENT_OPTIMIZE=true PAGESPEED_AGENT_OPTIMIZE_LLMS_TXT=true
  export PAGESPEED_AGENT_RENDER_PRIVATE_ORIGINS=o
  export PAGESPEED_WEB_BOT_AUTH=true PAGESPEED_WEB_BOT_AUTH_KEY_DIRECTORIES=https://a,https://b
  export PAGESPEED_WEB_BOT_AUTH_VERIFIED_BOTS=k=n
  export PAGESPEED_RSL_CAP_ENFORCEMENT=true PAGESPEED_RSL_CAP_KEY_DIRECTORIES=https://c,https://d
  export PAGESPEED_RSL_CAP_REQUESTED_LICENSE=l PAGESPEED_RSL_CAP_REQUESTED_SCOPE=s PAGESPEED_RSL_CAP_ISSUER=i
  export PAGESPEED_NO_ASYNC_CSS=true PAGESPEED_ASYNC_CSS_MIN_COVERAGE=0.2 PAGESPEED_ASYNC_CSS_MIN_DEFERRED_BYTES=9
  export PAGESPEED_ENABLE_IMAGE_DIMENSIONS=true PAGESPEED_ENABLE_SCRIPT_DEFERRAL=true
  export PAGESPEED_PROACTIVE_IMAGE_VARIANTS=true PAGESPEED_SVG_MODE=auto
  export PAGESPEED_HTML_MODE=markdown-static PAGESPEED_WEB_BOT_AUTH_PUBLIC_COUNTER=public
  ps_worker_env_args
  printf "%s\n" "${PS_ENV_ARGS[@]}"
' _ "$d/lib-worker-env.sh")"
for f in --api-read-open --console-dir --enable-browser-analysis --allow-private-urls \
  --agent-optimize --agent-optimize-llms-txt --agent-render-private-origins \
  --web-bot-auth --web-bot-auth-key-directory --web-bot-auth-verified-bots \
  --rsl-cap-enforcement --rsl-cap-key-directory --rsl-cap-requested-license \
  --rsl-cap-requested-scope --rsl-cap-issuer --no-async-css \
  --async-css-min-coverage --async-css-min-deferred-bytes \
  --enable-image-dimensions --enable-script-deferral \
  --proactive-image-variants --svg-mode --html-mode \
  --web-bot-auth-public-counter; do
  if ! printf '%s\n' "$out" | grep -qxF -- "$f"; then
    echo "FAIL: lib-worker-env.sh did not emit $f" >&2; rc=1
  fi
done
[ "$(printf '%s\n' "$out" | grep -cx -- '--web-bot-auth-key-directory')" = 2 ] \
  || { echo "FAIL: comma-separated WBA key directories not split" >&2; rc=1; }
[ "$(printf '%s\n' "$out" | grep -cx -- '--rsl-cap-key-directory')" = 2 ] \
  || { echo "FAIL: comma-separated RSL-CAP key directories not split" >&2; rc=1; }

# Nothing set -> nothing emitted.
none="$(env -i PATH="$PATH" bash -c '. "$1"; ps_worker_env_args; echo "${#PS_ENV_ARGS[@]}"' _ "$d/lib-worker-env.sh")"
[ "$none" = 0 ] || { echo "FAIL: flags emitted with no environment set" >&2; rc=1; }

[ $rc -eq 0 ] && echo "check-entrypoint-env-parity.sh: both entrypoints handle the same $(echo "$w" | wc -l | tr -d ' ') variables"
exit $rc
