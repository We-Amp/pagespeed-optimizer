#!/bin/bash

# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

# CI check: Validate the Helm chart, and keep the Compose recipe's default
# image tag in lockstep with the chart's appVersion.
# Requires: helm CLI installed (the Compose lockstep check itself needs none).
# Library: source this file and call check_helm_compose_lockstep; the
# self-test tools/ci/test_check_helm.sh does, over scratch copies.

# check_helm_chart_app_version CHART_YAML -> prints appVersion; 1 if unreadable.
# The value may be bare, single-quoted or double-quoted (all valid YAML), with
# or without a trailing comment.
check_helm_chart_app_version() {
  local v
  v=$(grep -E '^appVersion:' "$1" 2>/dev/null | head -1 \
    | sed -E "s/^appVersion:[[:space:]]*//; s/[[:space:]]+#.*$//; s/[[:space:]]+$//; s/^\"(.*)\"$/\1/; s/^'(.*)'$/\1/")
  [ -n "$v" ] || return 1
  printf '%s\n' "$v"
}

# check_helm_compose_lockstep CHART_YAML COMPOSE_YML ENV_EXAMPLE
#   -> 0 in lockstep, 1 otherwise; every finding is an ERROR: line on stdout.
#
# The Compose recipe pins the same images as the chart, and its default tag
# must be the chart's appVersion: the worker and nginx images publish version
# tags only, so a default of `latest` (or a stale version) fails to pull.
# Each image needs exactly one uncommented `image:` line, in the
# `${PAGESPEED_VERSION:-<appVersion>}` form; a commented-out image line, or
# the header comment's `docker tag` examples, name the images too and are
# read past, so they can neither satisfy nor fail the check. Every
# PAGESPEED_VERSION line of the env example must agree, not just the first,
# and its value may be quoted either way.
check_helm_compose_lockstep() {
  local chart="$1" compose="$2" env_example="$3"
  local app_version image lines count tag env_values v bad=0
  app_version=$(check_helm_chart_app_version "$chart") || {
    echo "ERROR: cannot read appVersion from $chart"
    return 1
  }
  for image in worker nginx; do
    lines=$(grep -E "^[[:space:]]*image:[[:space:]]*ghcr\.io/we-amp/pagespeed-${image}:" "$compose" 2>/dev/null || true)
    count=$(printf '%s\n' "$lines" | awk 'NF { n++ } END { print n + 0 }')
    tag=$(printf '%s\n' "$lines" \
      | sed -n -E 's/^[[:space:]]*image:[[:space:]]*ghcr\.io\/we-amp\/pagespeed-[a-z]+:\$\{PAGESPEED_VERSION:-([^}]*)\}[[:space:]]*$/\1/p')
    if [ "$count" != 1 ] || [ -z "$tag" ]; then
      echo "ERROR: $compose must carry exactly one uncommented 'image: ghcr.io/we-amp/pagespeed-${image}:\${PAGESPEED_VERSION:-$app_version}' line (found $count uncommented image line(s) for pagespeed-${image})"
      bad=1
    elif [ "$tag" != "$app_version" ]; then
      echo "ERROR: $compose defaults pagespeed-${image} to $tag; the chart appVersion is $app_version"
      bad=1
    fi
  done
  env_values=$(grep -E '^#?[[:space:]]*PAGESPEED_VERSION=' "$env_example" 2>/dev/null \
    | sed -E "s/^[^=]*=//; s/[[:space:]]+#.*$//; s/[[:space:]]+$//; s/^\"(.*)\"$/\1/; s/^'(.*)'$/\1/" || true)
  if [ -z "$env_values" ]; then
    echo "ERROR: $env_example has no PAGESPEED_VERSION= line (expected PAGESPEED_VERSION=$app_version, commented out or not)"
    bad=1
  else
    while IFS= read -r v; do
      if [ "$v" != "$app_version" ]; then
        echo "ERROR: $env_example sets PAGESPEED_VERSION=${v:-<empty>}; the chart appVersion is $app_version"
        bad=1
      fi
    done <<EOF
$env_values
EOF
  fi
  if [ "$bad" = 0 ]; then
    echo "OK: Compose defaults to $app_version (= appVersion) in $compose and $env_example"
  fi
  return "$bad"
}

# Sourced as a library: stop here, leaving the caller's shell options alone.
if [ "${BASH_SOURCE[0]}" != "$0" ]; then
  return 0
fi

set -euo pipefail

CHART_DIR="deploy/helm/pagespeed"

if [ ! -d "$CHART_DIR" ]; then
  echo "ERROR: $CHART_DIR not found"
  exit 1
fi

echo "=== Compose default image tag tracks appVersion ==="
check_helm_compose_lockstep "$CHART_DIR/Chart.yaml" deploy/docker-compose.yml deploy/.env.example
app_version=$(check_helm_chart_app_version "$CHART_DIR/Chart.yaml")
echo ""

if ! command -v helm &>/dev/null; then
  # Locally a missing helm is a skip; in CI (CHECK_HELM_REQUIRED=1) it is a
  # failure, so the gate cannot pass without having run.
  if [ "${CHECK_HELM_REQUIRED:-0}" = "1" ]; then
    echo "ERROR: helm not installed and CHECK_HELM_REQUIRED=1"
    exit 1
  fi
  echo "SKIP: helm not installed"
  exit 0
fi

echo "=== Helm lint ==="
helm lint "$CHART_DIR"

echo ""
echo "=== Helm template (default values) ==="
helm template pagespeed-test "$CHART_DIR" > /dev/null
echo "OK: default values template renders"

echo ""
echo "=== Helm template (custom values) ==="
helm template pagespeed-test "$CHART_DIR" \
  --set worker.cacheSize=1073741824 \
  --set ingress.enabled=true \
  --set ingress.hosts[0].host=example.com \
  --set ingress.hosts[0].paths[0].path=/ \
  --set ingress.hosts[0].paths[0].pathType=Prefix \
  > /dev/null
echo "OK: custom values template renders"

echo ""
echo "=== Helm lockstep: worker and nginx share ONE image tag ==="
rendered=$(helm template pagespeed-test "$CHART_DIR")
worker_tag=$(echo "$rendered" | grep 'pagespeed-worker:' | head -1 | sed -E 's/.*pagespeed-worker:([^"[:space:]]+).*/\1/')
nginx_tag=$(echo "$rendered" | grep 'pagespeed-nginx:' | head -1 | sed -E 's/.*pagespeed-nginx:([^"[:space:]]+).*/\1/')
echo "  worker=$worker_tag nginx=$nginx_tag appVersion=$app_version"
if [ -z "$worker_tag" ] || [ "$worker_tag" != "$nginx_tag" ]; then
  echo "ERROR: worker ($worker_tag) and nginx ($nginx_tag) image tags differ — lockstep broken"
  exit 1
fi
if [ "$worker_tag" != "$app_version" ]; then
  echo "ERROR: default image tag ($worker_tag) does not track appVersion ($app_version)"
  exit 1
fi
echo "OK: both images pinned to $worker_tag (= appVersion)"

echo ""
echo "=== Helm guard: legacy per-image tag is rejected (no silent split) ==="
if helm template pagespeed-test "$CHART_DIR" --set worker.image.tag=9.9.9 >/dev/null 2>&1; then
  echo "ERROR: --set worker.image.tag should FAIL (it would allow a worker/nginx split) but rendered"
  exit 1
fi
echo "OK: worker.image.tag override is rejected loud"

echo ""
echo "=== Helm guard: the pod shares one PID namespace ==="
# The pod keeps every cache writer in one PID namespace (as the compose files
# do) with the pause container as PID 1; see the comment in deployment.yaml.
if ! helm template pagespeed-test "$CHART_DIR" | grep -qE '^ +shareProcessNamespace: true$'; then
  echo "ERROR: the rendered pod does not set shareProcessNamespace: true"
  exit 1
fi
echo "OK: shareProcessNamespace: true"

echo ""
echo "=== Helm: the worker's default memory limit fits its threads ==="
# One thread per CPU of the limit, at least two; 700Mi per thread plus 300Mi
# (see worker.resources in values.yaml). The worker is the first container.
limits=$(echo "$rendered" | awk '/^ *limits:$/ { on = 1 } on { print } on && /^ *memory:/ { exit }')
cpus=$(echo "$limits" | sed -n -E 's/^ *cpu: "?([0-9]+)"?$/\1/p')
memory=$(echo "$limits" | sed -n -E 's/^ *memory: ([0-9]+)Gi$/\1/p')
if [ -z "$cpus" ] || [ -z "$memory" ]; then
  echo "ERROR: cannot read the worker's default limits (whole CPUs, memory in Gi)"
  exit 1
fi
threads=$((cpus > 2 ? cpus : 2))
if [ $((memory * 1024)) -lt $((threads * 700 + 300)) ]; then
  echo "ERROR: ${memory}Gi is too little for $threads threads: they need $((threads * 700 + 300))Mi"
  exit 1
fi
echo "OK: ${memory}Gi for $threads threads"

echo ""
echo "=== Helm: worker.cacheSize reaches the worker as written ==="
values_file=$(mktemp)
trap 'rm -f "$values_file"' EXIT
# check_cache_size CACHE_SIZE SIZE_LIMIT WANT, both as in a values file; WANT is
# the rendered CACHE_SIZE, or "refused".
check_cache_size() {
  local got
  printf 'worker:\n  cacheSize: %s\ncache:\n  sizeLimit: %s\n' "$1" "$2" > "$values_file"
  if got=$(helm template pagespeed-test "$CHART_DIR" -f "$values_file" 2>&1); then
    got=$(echo "$got" | sed -n '/name: CACHE_SIZE/{n;s/.*value: "\(.*\)"$/\1/p;}')
  elif [[ "$got" == *"must be smaller than cache.sizeLimit"* ]]; then
    got=refused
  fi
  if [ "$got" != "$3" ]; then
    echo "ERROR: worker.cacheSize $1 with cache.sizeLimit $2: expected $3, got: $got"
    exit 1
  fi
  echo "OK: worker.cacheSize $1, cache.sizeLimit $2: $3"
}
check_cache_size '"1073741824"' 1536Mi 1073741824
check_cache_size 4294967296 6Gi 4294967296
check_cache_size 2Gi 3Gi 2Gi
check_cache_size 1G 1100M 1G
check_cache_size 512Mi 1.5Gi 512Mi
check_cache_size 1Gi 1610612736 1Gi
check_cache_size 2G '""' 2G
# Kubernetes reads a limit of 0 as no limit.
check_cache_size 1G 0 1G
check_cache_size 1G '"0"' 1G
check_cache_size 1G 0Mi 1G
echo ""
echo "=== Helm guard: a cache that does not fit its volume is refused ==="
check_cache_size 2G 1536Mi refused
check_cache_size 1536Mi 1536Mi refused
check_cache_size 1G 1G refused
# The optimizer reads 1G as 2^30 bytes, Kubernetes 1050M as 1050 * 10^6.
check_cache_size 1G 1050M refused
check_cache_size 4294967296 1536Mi refused
check_cache_size '"2147483648"' 2147483648 refused

echo ""
echo "=== Helm: nginx.htmlMaxAge reaches nginx, and nothing is set without it ==="
# check_html_max_age HTML_MAX_AGE WANT, the value as in a values file; WANT is
# the rendered PAGESPEED_HTML_MAX_AGE, "unset" or "refused".
check_html_max_age() {
  local got
  printf 'nginx:\n  htmlMaxAge: %s\n' "$1" > "$values_file"
  if got=$(helm template pagespeed-test "$CHART_DIR" -f "$values_file" 2>&1); then
    if [[ "$got" == *PAGESPEED_HTML_MAX_AGE* ]]; then
      got=$(echo "$got" | sed -n '/name: PAGESPEED_HTML_MAX_AGE/{n;s/.*value: "\(.*\)"$/\1/p;}')
    else
      got="unset"
    fi
  elif [[ "$got" == *"nginx.htmlMaxAge"*"must be a whole number of seconds"* ]]; then
    got=refused
  fi
  if [ "$got" != "$2" ]; then
    echo "ERROR: nginx.htmlMaxAge $1: expected $2, got: $got"
    exit 1
  fi
  echo "OK: nginx.htmlMaxAge $1: $2"
}
if [[ "$rendered" == *PAGESPEED_HTML_MAX_AGE* ]]; then
  echo "ERROR: the default values set PAGESPEED_HTML_MAX_AGE"
  exit 1
fi
check_html_max_age '""' unset
# A values file of an older chart (helm upgrade --reuse-values) has no such key.
check_html_max_age null unset
check_html_max_age 300 300
check_html_max_age '"300"' 300
check_html_max_age 0 0
check_html_max_age 2592000 2592000
check_html_max_age -1 refused
check_html_max_age 1.5 refused
check_html_max_age 5m refused
check_html_max_age true refused
check_html_max_age 4294967296 refused
check_html_max_age '"300; pagespeed off"' refused

# check_env_value WHAT VARIABLE WANT VALUES: VALUES is a values file; WANT is the
# rendered value of the nginx container's VARIABLE, "unset" or "refused: TEXT".
check_env_value() {
  local got
  printf '%s\n' "$4" > "$values_file"
  if got=$(helm template pagespeed-test "$CHART_DIR" -f "$values_file" 2>&1); then
    if [[ "$got" == *"name: $2"* ]]; then
      got=$(echo "$got" | sed -n "/name: $2\$/{n;s/.*value: \"\(.*\)\"\$/\1/p;}")
    else
      got="unset"
    fi
  elif [[ "$3" == "refused: "* ]] && [[ "$got" == *"${3#refused: }"* ]]; then
    got="$3"
  fi
  if [ "$got" != "$3" ]; then
    echo "ERROR: $1: expected $3, got: $got"
    exit 1
  fi
  echo "OK: $1: $3"
}
name=PAGESPEED_SERVER_NAME
check_env_value "no site name by default" "$name" unset 'nginx: {}'
# --reuse-values with the values of an older chart: no such keys.
check_env_value "serverName null" "$name" unset 'nginx: {serverName: null, trustXForwardedProto: null}'
check_env_value "one name" "$name" www.example.com 'nginx: {serverName: www.example.com}'
check_env_value "several names" "$name" "example.com *.example.org" 'nginx: {serverName: " example.com  *.example.org "}'
check_env_value "names from the Ingress" "$name" "example.com *.example.org" \
  'ingress: {enabled: true, hosts: [{host: example.com, paths: []}, {host: "*.example.org", paths: []}]}'
check_env_value "an Ingress that is off gives no name" "$name" unset \
  'ingress: {enabled: false, hosts: [{host: example.com, paths: []}]}'
check_env_value "an Ingress rule without a host" "$name" unset \
  'ingress: {enabled: true, hosts: [{paths: []}, {host: "", paths: []}]}'
check_env_value "serverName wins over the Ingress" "$name" shop.example.com \
  '{nginx: {serverName: shop.example.com}, ingress: {enabled: true, hosts: [{host: example.com, paths: []}]}}'
for v in _ 'example.com;' '*.com' 'www.example.*' 'example.com:8080' 'https://example.com' 'a..com'; do
  check_env_value "serverName $v" "$name" "refused: is not a host name" "nginx: {serverName: \"$v\"}"
done
check_env_value "a wrong Ingress host names its source" "$name" "refused: ingress.hosts (nginx.serverName is empty" \
  'ingress: {enabled: true, hosts: [{host: "*.com", paths: []}]}'
check_env_value "a list as serverName" "$name" "refused: must be a text" 'nginx: {serverName: [example.com]}'
trust=PAGESPEED_TRUST_X_FORWARDED_PROTO
check_env_value "trustXForwardedProto is off by default" "$trust" unset 'nginx: {}'
check_env_value "trustXForwardedProto false" "$trust" unset 'nginx: {trustXForwardedProto: false}'
check_env_value "trustXForwardedProto null" "$trust" unset 'nginx: {trustXForwardedProto: null}'
check_env_value "trustXForwardedProto true" "$trust" true 'nginx: {trustXForwardedProto: true}'
check_env_value "an Ingress with TLS does not switch it on" "$trust" unset \
  'ingress: {enabled: true, tls: [{secretName: x, hosts: [example.com]}]}'
for v in '"false"' '"true"' 1 yes-please; do
  check_env_value "trustXForwardedProto $v" "$trust" "refused: must be true or false" "nginx: {trustXForwardedProto: $v}"
done

echo ""
echo "All Helm checks passed."
