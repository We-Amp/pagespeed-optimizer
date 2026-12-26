#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# How the nginx and combined images fill in their nginx config from the
# environment. Sourced by docker/entrypoint-nginx.sh and
# docker/entrypoint-combined.sh; tested by tools/ci/test_nginx_env.sh.
#
#   PAGESPEED_SERVER_NAME              the host names of the site, separated by
#       spaces or commas; a name may be a wildcard such as "*.example.com",
#       not "*.com", but only when every name under it is yours. They replace
#       the "_" in server_name. Give only names of your own site, and only when
#       they point to it.
#   PAGESPEED_TRUST_X_FORWARDED_PROTO  true switches on
#       pagespeed_trust_x_forwarded_proto, for a proxy in front that takes
#       HTTPS. Do this only when that proxy always sets X-Forwarded-Proto
#       itself and visitors cannot reach nginx around it.
#   PAGESPEED_HTML_MAX_AGE             seconds for pagespeed_html_max_age.
#
# Empty or unset leaves the template as it is. Every value is checked before it
# is written into the config.

# Checks the three variables and exits with the reason when one is wrong. Sets
# PS_SERVER_NAMES (separated by single spaces), PS_TRUST_PROTO and
# PS_HTML_MAX_AGE for the functions below.
ps_nginx_env_check() {
  local LC_ALL=C name label='[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?'
  local -a names=()
  PS_HTML_MAX_AGE="${PAGESPEED_HTML_MAX_AGE:-}"
  if [ -n "$PS_HTML_MAX_AGE" ] && ! [[ "$PS_HTML_MAX_AGE" =~ ^[0-9]{1,9}$ ]]; then
    echo "PAGESPEED_HTML_MAX_AGE must be a whole number of seconds (at most 9 digits), not '$PS_HTML_MAX_AGE'" >&2
    exit 1
  fi
  case "${PAGESPEED_TRUST_X_FORWARDED_PROTO:-}" in
    ""|false) PS_TRUST_PROTO="" ;;
    true) PS_TRUST_PROTO=true ;;
    *)
      echo "PAGESPEED_TRUST_X_FORWARDED_PROTO must be true or false, not '$PAGESPEED_TRUST_X_FORWARDED_PROTO'" >&2
      exit 1 ;;
  esac
  PS_SERVER_NAMES=""
  # read returns non-zero at the end of its input, which is here always.
  IFS=$' \t\n,' read -r -d '' -a names <<< "${PAGESPEED_SERVER_NAME:-}" || true
  for name in ${names[@]+"${names[@]}"}; do
    if [ "${#name}" -gt 253 ] || ! [[ "$name" =~ ^(\*(\.${label}){2,}|${label}(\.${label})*)$ ]]; then
      echo "PAGESPEED_SERVER_NAME: '$name' is not a host name. Give names such as www.example.com or *.example.com, separated by spaces, without a scheme, port or path." >&2
      exit 1
    fi
    PS_SERVER_NAMES="${PS_SERVER_NAMES:+$PS_SERVER_NAMES }$name"
  done
}

# ps_render_nginx_conf TEMPLATE CONF: only the backend address is substituted
# (nginx's own $variables stay), and the lines for the variables above.
# Everything else nginx needs comes from the worker's shared config.
ps_render_nginx_conf() {
  local -a edits=(-e '')
  if [ -n "$PS_SERVER_NAMES" ]; then
    # A long name does not fit in nginx's default hash bucket, and nginx then
    # refuses to start.
    edits+=(-e "s/^( *)server_name _;/\\1server_name $PS_SERVER_NAMES;/"
      -e 's/^http \{$/&\
    server_names_hash_bucket_size 512;/')
  fi
  if [ -n "$PS_TRUST_PROTO" ]; then
    edits+=(-e 's/^( *)# (pagespeed_trust_x_forwarded_proto on;)/\1\2/')
  fi
  if [ -n "$PS_HTML_MAX_AGE" ]; then
    edits+=(-e "s/^( *)# pagespeed_html_max_age .*/\\1pagespeed_html_max_age $PS_HTML_MAX_AGE;/")
  fi
  # shellcheck disable=SC2016
  envsubst '${BACKEND_HOST} ${BACKEND_PORT}' < "$1" | sed -E "${edits[@]}" > "$2"
}

# ps_nginx_env_unused CONF: a config of your own takes none of the variables;
# say so for each one that is set and not in it.
ps_nginx_env_unused() {
  if [ -n "$PS_SERVER_NAMES" ] && ! grep -qF "server_name $PS_SERVER_NAMES;" "$1"; then
    echo "PAGESPEED_SERVER_NAME is not used: this container runs an nginx config of your own. Set server_name there." >&2
  fi
  if [ -n "$PS_TRUST_PROTO" ] \
    && ! grep -qE '^[[:space:]]*pagespeed_trust_x_forwarded_proto[[:space:]]+on[[:space:]]*;' "$1"; then
    echo "PAGESPEED_TRUST_X_FORWARDED_PROTO is not used: this container runs an nginx config of your own. Set pagespeed_trust_x_forwarded_proto there." >&2
  fi
  if [ -n "$PS_HTML_MAX_AGE" ] \
    && ! grep -qE "^[[:space:]]*pagespeed_html_max_age[[:space:]]+${PS_HTML_MAX_AGE}[[:space:]]*;" "$1"; then
    echo "PAGESPEED_HTML_MAX_AGE is not used: this container runs an nginx config of your own. Set pagespeed_html_max_age there." >&2
  fi
  return 0
}
