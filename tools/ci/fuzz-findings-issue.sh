#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
#
# fuzz-findings-issue.sh - keep a fuzz lane's tracking issue open until
# CLEAN_NIGHTS consecutive clean nights, without keeping any fuzz unit
# anywhere but the encrypted evidence. The count lives in the issue body, as
# the marker `<!-- clean-nights: N -->`.
#
#   fuzz-findings-issue.sh LABEL TITLE FINDINGS_MD HINT CLEAN_NIGHTS
#   fuzz-findings-issue.sh --self-test
#
#   FINDINGS_MD non-empty -> the issue is created or updated with the
#                            findings (tools/sbom/post-findings-issue.sh)
#                            and the count is reset to 0.
#   FINDINGS_MD empty     -> with an open issue, the count goes up by one; at
#                            CLEAN_NIGHTS the issue is closed (through
#                            post-findings-issue.sh), before that the body is
#                            updated with the new count. With no open issue,
#                            nothing happens.
# A maintainer may close the issue by hand at any time.
#
# Needs gh and GH_TOKEN with issues: write. DRY_RUN=1 makes every write a
# no-op that is echoed instead (post-findings-issue.sh does the same).

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

marker() { printf '<!-- clean-nights: %s -->' "$1"; }

run() {
  local label="$1" title="$2" findings="$3" hint="$4" need="$5"
  local repo="${GITHUB_REPOSITORY:?GITHUB_REPOSITORY unset}"
  local POST="${POST_FINDINGS_ISSUE:-${SCRIPT_DIR}/../sbom/post-findings-issue.sh}"
  case "$need" in ''|*[!0-9]*|0) echo "CLEAN_NIGHTS must be a positive integer" >&2; return 2 ;; esac

  if [ -s "$findings" ] && grep -q '[^[:space:]]' "$findings"; then
    local body
    body="$(mktemp)"
    { cat "$findings"; echo; marker 0; echo; } > "$body"
    bash "$POST" "$label" "$title" "$body" "$hint"
    local rc=$?
    rm -f "$body"
    return "$rc"
  fi

  local existing
  existing="$(gh issue list --repo "$repo" --label "$label" --state open \
    --json number --jq '.[0].number // empty' 2>/dev/null || true)"
  if [ -z "$existing" ]; then
    echo "clean, and no open \`${label}\` issue: nothing to do" >&2
    return 0
  fi
  local old n
  old="$(gh issue view "$existing" --repo "$repo" --json body --jq '.body' 2>/dev/null)" || {
    echo "::warning::could not read issue #${existing}; leaving it open" >&2
    return 0
  }
  n="$(printf '%s' "$old" | sed -n 's/.*<!-- clean-nights: \([0-9][0-9]*\) -->.*/\1/p' | tail -1)"
  n=$(( ${n:-0} + 1 ))
  if [ "$n" -ge "$need" ]; then
    # post-findings-issue.sh closes the open issue on an empty findings file.
    local empty
    empty="$(mktemp)"
    bash "$POST" "$label" "$title" "$empty" "$hint"
    local rc=$?
    rm -f "$empty"
    return "$rc"
  fi
  local new
  if printf '%s' "$old" | grep -q '<!-- clean-nights: [0-9]* -->'; then
    new="$(printf '%s' "$old" | sed "s/<!-- clean-nights: [0-9]* -->/$(marker "$n")/")"
  else
    new="$(printf '%s\n\n%s' "$old" "$(marker "$n")")"
  fi
  new="$(printf '%s' "$new" | sed '/^_Clean nights since the last finding: /d')"
  new="$(printf '%s\n\n_Clean nights since the last finding: %s of %s; the issue closes after %s._' "$new" "$n" "$need" "$need")"
  if [ "${DRY_RUN:-0}" = 1 ]; then
    echo "DRY: gh issue edit ${existing} (clean night ${n} of ${need})" >&2
  else
    gh issue edit "$existing" --repo "$repo" --body "$new" >/dev/null || return 1
  fi
  echo "issue #${existing}: clean night ${n} of ${need}, left open" >&2
}

self_test() {
  local tmp fails=0
  tmp="$(mktemp -d)"
  trap 'rm -rf "$tmp"' RETURN
  mkdir -p "$tmp/bin"
  # A fake gh: the issue body lives in $tmp/body, the open state in $tmp/open.
  cat > "$tmp/bin/gh" <<'EOF'
#!/usr/bin/env bash
case "$1 $2" in
  "issue list") [ -f "$FAKE/open" ] && echo 7 ;;
  "issue view") cat "$FAKE/body" ;;
  "issue edit") shift 2; while [ $# -gt 0 ]; do [ "$1" = --body ] && printf '%s' "$2" > "$FAKE/body"; shift; done ;;
esac
EOF
  chmod +x "$tmp/bin/gh"
  # A fake post-findings-issue.sh: findings open/update, empty closes.
  cat > "$tmp/post.sh" <<'EOF'
#!/usr/bin/env bash
if [ -s "$3" ]; then touch "$FAKE/open"; cp "$3" "$FAKE/body"; else rm -f "$FAKE/open"; echo closed >> "$FAKE/log"; fi
EOF
  check() {
    if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1: expected [$2], got [$3]" >&2; fails=$((fails + 1)); fi
  }
  local f="$tmp/findings.md" e="$tmp/empty.md"
  printf '### x64: 1 unit(s) need triage\n' > "$f"
  : > "$e"
  export FAKE="$tmp" GITHUB_REPOSITORY=o/r POST_FINDINGS_ISSUE="$tmp/post.sh"
  local p="$tmp/bin:$PATH"
  PATH="$p" run L T "$e" H 3 2>/dev/null
  check "clean with no issue does nothing" "no" "$([ -f "$tmp/open" ] && echo yes || echo no)"
  PATH="$p" run L T "$f" H 3 2>/dev/null
  check "a finding opens the issue" "yes" "$([ -f "$tmp/open" ] && echo yes || echo no)"
  check "the count starts at 0" "1" "$(grep -c 'clean-nights: 0' "$tmp/body")"
  PATH="$p" run L T "$e" H 3 2>/dev/null
  PATH="$p" run L T "$e" H 3 2>/dev/null
  check "two clean nights keep it open" "yes" "$([ -f "$tmp/open" ] && echo yes || echo no)"
  check "the count is 2" "1" "$(grep -c 'clean-nights: 2' "$tmp/body")"
  check "one count line" "1" "$(grep -c '^_Clean nights since' "$tmp/body")"
  PATH="$p" run L T "$f" H 3 2>/dev/null
  check "a finding resets the count" "1" "$(grep -c 'clean-nights: 0' "$tmp/body")"
  PATH="$p" run L T "$e" H 3 2>/dev/null
  PATH="$p" run L T "$e" H 3 2>/dev/null
  check "still open after two" "yes" "$([ -f "$tmp/open" ] && echo yes || echo no)"
  PATH="$p" run L T "$e" H 3 2>/dev/null
  check "the third clean night closes it" "no" "$([ -f "$tmp/open" ] && echo yes || echo no)"
  check "closed once" "1" "$(grep -c closed "$tmp/log" 2>/dev/null || echo 0)"
  if [ "$fails" -eq 0 ]; then
    echo "fuzz-findings-issue self-test: all checks passed"
    return 0
  fi
  echo "fuzz-findings-issue self-test: ${fails} check(s) FAILED" >&2
  return 1
}

if [ "${1:-}" = --self-test ]; then
  self_test
  exit $?
fi
[ $# -eq 5 ] || { echo "Usage: $0 LABEL TITLE FINDINGS_MD HINT CLEAN_NIGHTS | --self-test" >&2; exit 2; }
run "$@"
