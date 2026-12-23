#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# Shared PAGESPEED_* environment -> factory_worker flag mapping.
#
# Sourced by docker/entrypoint-worker.sh (worker image) and
# docker/entrypoint-combined.sh (quick-start image) so both images honor the
# same variables with the same semantics.  Add a new variable HERE, not in an
# entrypoint; tools/ci/check-entrypoint-env-parity.sh fails when the two
# entrypoints stop handling the same set.
#
# ps_worker_env_args fills the global array PS_ENV_ARGS; the caller appends it
# to its argument list.  Variables that are not flags (DATA_DIR, CACHE_SIZE,
# PAGESPEED_API_*, tokens, PAGESPEED_ADOPT_VOLUME, PAGESPEED_BROWSER_SANDBOX)
# are handled by the entrypoints, lib-cache-perms.sh or the worker itself.

ps_worker_env_args() {
  PS_ENV_ARGS=()

  # What the worker does with HTML: off | markdown-static | markdown-rendered | full.
  [ -n "${PAGESPEED_HTML_MODE:-}" ] && PS_ENV_ARGS+=(--html-mode "$PAGESPEED_HTML_MODE")
  [ "${PAGESPEED_API_READ_OPEN:-false}" = "true" ] && PS_ENV_ARGS+=(--api-read-open)
  [ -n "${PAGESPEED_CONSOLE_DIR:-}" ] && PS_ENV_ARGS+=(--console-dir "$PAGESPEED_CONSOLE_DIR")

  # Browser analysis.
  [ "${PAGESPEED_ENABLE_BROWSER_ANALYSIS:-false}" = "true" ] && PS_ENV_ARGS+=(--enable-browser-analysis)
  [ "${PAGESPEED_ALLOW_PRIVATE_URLS:-false}" = "true" ] && PS_ENV_ARGS+=(--allow-private-urls)

  # Agent optimize: markdown content-negotiation render + /llms.txt index.
  # Gated additionally by --enable-browser-analysis; the operator flags alone enable it.
  [ "${PAGESPEED_AGENT_OPTIMIZE:-false}" = "true" ] && PS_ENV_ARGS+=(--agent-optimize)
  [ "${PAGESPEED_AGENT_OPTIMIZE_LLMS_TXT:-false}" = "true" ] && PS_ENV_ARGS+=(--agent-optimize-llms-txt)
  [ -n "${PAGESPEED_AGENT_RENDER_PRIVATE_ORIGINS:-}" ] && PS_ENV_ARGS+=(--agent-render-private-origins "$PAGESPEED_AGENT_RENDER_PRIVATE_ORIGINS")

  # Web Bot Auth: observe-only RFC 9421 crawler verification.
  # The worker rejects non-https key-directory URLs at startup.
  [ "${PAGESPEED_WEB_BOT_AUTH:-false}" = "true" ] && PS_ENV_ARGS+=(--web-bot-auth)
  if [ -n "${PAGESPEED_WEB_BOT_AUTH_KEY_DIRECTORIES:-}" ]; then
    local wba_dirs wba_dir
    IFS=',' read -r -a wba_dirs <<< "$PAGESPEED_WEB_BOT_AUTH_KEY_DIRECTORIES"
    for wba_dir in "${wba_dirs[@]}"; do
      if [ -n "$wba_dir" ]; then
        PS_ENV_ARGS+=(--web-bot-auth-key-directory "$wba_dir")
      fi
    done
  fi
  [ -n "${PAGESPEED_WEB_BOT_AUTH_VERIFIED_BOTS:-}" ] && PS_ENV_ARGS+=(--web-bot-auth-verified-bots "$PAGESPEED_WEB_BOT_AUTH_VERIFIED_BOTS")
  # Verified-crawl counter mode: off | private | public.  The worker rejects
  # anything else at startup.
  [ -n "${PAGESPEED_WEB_BOT_AUTH_PUBLIC_COUNTER:-}" ] && PS_ENV_ARGS+=(--web-bot-auth-public-counter "$PAGESPEED_WEB_BOT_AUTH_PUBLIC_COUNTER")

  # RSL-CAP enforcement (experimental): validate Authorization:License
  # capability tokens and return 401/402/pass (status codes only).  Off by
  # default.  The worker rejects non-https key-directory URLs at startup.
  [ "${PAGESPEED_RSL_CAP_ENFORCEMENT:-false}" = "true" ] && PS_ENV_ARGS+=(--rsl-cap-enforcement)
  if [ -n "${PAGESPEED_RSL_CAP_KEY_DIRECTORIES:-}" ]; then
    local rsl_dirs rsl_dir
    IFS=',' read -r -a rsl_dirs <<< "$PAGESPEED_RSL_CAP_KEY_DIRECTORIES"
    for rsl_dir in "${rsl_dirs[@]}"; do
      if [ -n "$rsl_dir" ]; then
        PS_ENV_ARGS+=(--rsl-cap-key-directory "$rsl_dir")
      fi
    done
  fi
  [ -n "${PAGESPEED_RSL_CAP_REQUESTED_LICENSE:-}" ] && PS_ENV_ARGS+=(--rsl-cap-requested-license "$PAGESPEED_RSL_CAP_REQUESTED_LICENSE")
  [ -n "${PAGESPEED_RSL_CAP_REQUESTED_SCOPE:-}" ] && PS_ENV_ARGS+=(--rsl-cap-requested-scope "$PAGESPEED_RSL_CAP_REQUESTED_SCOPE")
  [ -n "${PAGESPEED_RSL_CAP_ISSUER:-}" ] && PS_ENV_ARGS+=(--rsl-cap-issuer "$PAGESPEED_RSL_CAP_ISSUER")

  # Async CSS / FOUC sufficiency gate.
  [ "${PAGESPEED_NO_ASYNC_CSS:-false}" = "true" ] && PS_ENV_ARGS+=(--no-async-css)
  [ -n "${PAGESPEED_ASYNC_CSS_MIN_COVERAGE:-}" ] && PS_ENV_ARGS+=(--async-css-min-coverage "$PAGESPEED_ASYNC_CSS_MIN_COVERAGE")
  [ -n "${PAGESPEED_ASYNC_CSS_MIN_DEFERRED_BYTES:-}" ] && PS_ENV_ARGS+=(--async-css-min-deferred-bytes "$PAGESPEED_ASYNC_CSS_MIN_DEFERRED_BYTES")

  # Page features that are off by default because they can change a page.
  [ "${PAGESPEED_ENABLE_IMAGE_DIMENSIONS:-false}" = "true" ] && PS_ENV_ARGS+=(--enable-image-dimensions)
  # Needs browser analysis.
  [ "${PAGESPEED_ENABLE_SCRIPT_DEFERRAL:-false}" = "true" ] && PS_ENV_ARGS+=(--enable-script-deferral)

  # Image/SVG processing.
  [ "${PAGESPEED_PROACTIVE_IMAGE_VARIANTS:-false}" = "true" ] && PS_ENV_ARGS+=(--proactive-image-variants)
  [ -n "${PAGESPEED_SVG_MODE:-}" ] && PS_ENV_ARGS+=(--svg-mode "$PAGESPEED_SVG_MODE")
  return 0
}
