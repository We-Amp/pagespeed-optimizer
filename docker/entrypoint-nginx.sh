#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# Production entrypoint for the mod_pagespeed nginx image.
#
# Performs environment variable substitution on the nginx config
# template, then starts nginx.

set -euo pipefail

# PAGESPEED_SERVER_NAME, PAGESPEED_TRUST_X_FORWARDED_PROTO and
# PAGESPEED_HTML_MAX_AGE: see docker/lib-nginx-conf.sh.
_PS_NGINX_LIB="$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/lib-nginx-conf.sh"
[ -f "$_PS_NGINX_LIB" ] || _PS_NGINX_LIB=/docker/lib-nginx-conf.sh
# shellcheck source=docker/lib-nginx-conf.sh
. "$_PS_NGINX_LIB"
ps_nginx_env_check

# If a template exists and the config file is writable, render it.
# When nginx.conf is volume-mounted as :ro, skip template rendering.
if [ -f /etc/nginx/nginx.conf.template ] && [ -w /etc/nginx/nginx.conf ]; then
    ps_render_nginx_conf /etc/nginx/nginx.conf.template /etc/nginx/nginx.conf
fi
ps_nginx_env_unused /etc/nginx/nginx.conf

# Self-heal nginx cache ownership before dropping privileges. The proxy cache
# (e.g. the PSI cache backing /analyze) lives on a persisted volume mounted at
# /var/cache/nginx. Two situations leave it unwritable by the worker, which
# runs as the `nginx` user via `user nginx;`:
#   * the volume is created fresh and owned by root, or
#   * a rebuild changes the image's `nginx` UID, orphaning subdirs created by
#     the old UID (mode 0700) — the exact cause of the 2026-06-12 /analyze
#     outage, where UID drifted 101 -> 999 and cache writes failed with
#     `open() ... (13: Permission denied)` -> 500 -> 503.
# This entrypoint runs as root, so chown to the worker user by NAME (resolves
# to whatever UID this image assigns) on every start. The cache is small and
# bounded, so the recursive chown is cheap.
if [ -d /var/cache/nginx ]; then
    chown -R nginx:nginx /var/cache/nginx || true
fi

exec "$@"
