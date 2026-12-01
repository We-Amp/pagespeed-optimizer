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
# The issue is the open one with LABEL and exactly TITLE. The lookup is
# tried three times (LOOKUP_RETRY_SLEEP seconds apart, default 5). A lookup
# that still fails, or a failed read or write, emits a warning and exits
# non-zero, so the report step fails rather than report a change that did
# not happen (post-findings-issue.sh does the same). In a dry run
# (DRY_RUN=1) a failed lookup or read is a warning and exit 0, so an API
# blip never turns a pull request red.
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

  local existing="" tries=3 try looked_up=0 fail_rc=1
  if [ "${DRY_RUN:-0}" = 1 ]; then
    tries=1
    fail_rc=0
  fi
  for ((try = 1; try <= tries; try++)); do
    if existing="$(FINDINGS_TITLE="$title" gh issue list --repo "$repo" --label "$label" --state open \
      --limit 100 --json number,title --jq 'map(select(.title == env.FINDINGS_TITLE))[0].number // empty')"; then
      looked_up=1
      break
    fi
    [ "$try" -lt "$tries" ] && sleep "${LOOKUP_RETRY_SLEEP:-5}"
  done
  if [ "$looked_up" != 1 ]; then
    echo "::warning::could not look up the open \`${label}\` issue; nothing was changed" >&2
    return "$fail_rc"
  fi
  if [ -z "$existing" ]; then
    echo "clean, and no open \`${label}\` issue: nothing to do" >&2
    return 0
  fi
  local old n
  old="$(gh issue view "$existing" --repo "$repo" --json body --jq '.body')" || {
    echo "::warning::could not read issue #${existing}; nothing was changed" >&2
    return "$fail_rc"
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
    gh issue edit "$existing" --repo "$repo" --body "$new" >/dev/null || {
      echo "::warning::could not update issue #${existing}" >&2
      return 1
    }
  fi
  echo "issue #${existing}: clean night ${n} of ${need}, left open" >&2
}

self_test() {
  local tmp fails=0
  tmp="$(mktemp -d)"
  trap 'rm -rf "$tmp"' RETURN
  mkdir -p "$tmp/bin"
  # A fake gh. One issue: open while $FAKE/open exists, titled $FAKE/title,
  # body in $FAKE/body. `issue list` answers only for that title
  # (FINDINGS_TITLE, as both scripts pass it to the --jq filter). A file
  # $FAKE/fail-<verb> makes that verb fail.
  cat > "$tmp/bin/gh" <<'FAKEGH'
#!/usr/bin/env bash
verb="$2"
[ -f "$FAKE/fail-$verb" ] && exit 1
# $FAKE/flaky-<verb> holds how many more calls of that verb fail.
if [ -f "$FAKE/flaky-$verb" ]; then
  left="$(cat "$FAKE/flaky-$verb")"
  if [ "$left" -gt 0 ]; then
    echo $((left - 1)) > "$FAKE/flaky-$verb"
    exit 1
  fi
fi
case "$1 $verb" in
  "label create") ;;
  "issue list")
    if [ -f "$FAKE/open" ] && [ "$(cat "$FAKE/title")" = "${FINDINGS_TITLE:-}" ]; then echo 7; fi ;;
  "issue view") cat "$FAKE/body" ;;
  "issue edit"|"issue create")
    while [ $# -gt 0 ]; do
      case "$1" in
        --body) printf '%s' "$2" > "$FAKE/body" ;;
        --title) printf '%s' "$2" > "$FAKE/title" ;;
      esac
      shift
    done
    touch "$FAKE/open"
    echo "$verb" >> "$FAKE/log" ;;
  "issue comment") ;;
  "issue close") rm -f "$FAKE/open"; echo closed >> "$FAKE/log" ;;
esac
exit 0
FAKEGH
  chmod +x "$tmp/bin/gh"
  check() {
    if [ "$2" = "$3" ]; then
      echo "ok: $1"
    else
      echo "FAIL: $1: expected [$2], got [$3]" >&2
      fails=$((fails + 1))
    fi
  }
  isopen() { if [ -f "$tmp/open" ]; then echo yes; else echo no; fi; }
  count() { grep -c "$1" "$tmp/log" 2>/dev/null || true; }
  failed() { if [ "$1" -ne 0 ]; then echo 1; else echo 0; fi; }
  local f="$tmp/findings.md" e="$tmp/empty.md" rc
  printf '### x64: 1 unit(s) need triage\n' > "$f"
  : > "$e"
  : > "$tmp/log"
  # The real post-findings-issue.sh, against the fake gh.
  export FAKE="$tmp" GITHUB_REPOSITORY=o/r LOOKUP_RETRY_SLEEP=0
  unset POST_FINDINGS_ISSUE DRY_RUN
  local p="$tmp/bin:$PATH"
  r() { PATH="$p" run L "$1" "$2" H 3 2>/dev/null >/dev/null; }

  r T "$e"
  check "clean with no issue does nothing" "no" "$(isopen)"
  r T "$f"
  check "a finding opens the issue" "yes" "$(isopen)"
  check "the count starts at 0" "1" "$(grep -c 'clean-nights: 0' "$tmp/body")"
  r T "$e"
  r T "$e"
  check "two clean nights keep it open" "yes" "$(isopen)"
  check "the count is 2" "1" "$(grep -c 'clean-nights: 2' "$tmp/body")"
  check "one count line" "1" "$(grep -c '^_Clean nights since' "$tmp/body")"
  r T "$f"
  check "a finding resets the count" "1" "$(grep -c 'clean-nights: 0' "$tmp/body")"
  check "the finding updates the open issue, no second one" "1" "$(count create)"
  r T "$e"
  r T "$e"
  check "still open after two" "yes" "$(isopen)"
  r T "$e"
  check "the third clean night closes it" "no" "$(isopen)"
  check "closed once" "1" "$(count closed)"

  # Another lane's open issue under the same label is never touched.
  r Other "$f"
  : > "$tmp/log"
  r T "$e"
  r T "$e"
  r T "$e"
  check "clean nights leave another title's issue alone" "yes" "$(isopen)"
  check "nothing was closed" "0" "$(count closed)"

  # A failed lookup fails and changes nothing: no second issue is opened.
  touch "$tmp/fail-list"
  r Other "$e"
  rc=$?
  check "a failed lookup fails (clean night)" "1" "$(failed "$rc")"
  r New "$f"
  rc=$?
  check "a failed lookup fails (findings)" "1" "$(failed "$rc")"
  check "and opens no issue" "0" "$(count create)"
  # In a dry run a failed lookup is a warning, not a failure.
  DRY_RUN=1 r New "$f"
  rc=$?
  check "a failed lookup in a dry run exits 0" "0" "$rc"
  rm -f "$tmp/fail-list"
  # A lookup that fails twice and then works is retried, in both scripts.
  echo 2 > "$tmp/flaky-list"
  r Other "$f"
  rc=$?
  check "a lookup that fails twice is retried (findings)" "0" "$rc"
  echo 2 > "$tmp/flaky-list"
  r Other "$e"
  rc=$?
  check "a lookup that fails twice is retried (clean night)" "0" "$rc"
  check "the retried lookup found the open issue, no second one" "0" "$(count create)"
  rm -f "$tmp/flaky-list"

  # A failed read or write fails the step.
  touch "$tmp/fail-edit"
  r Other "$f"
  rc=$?
  check "a failed update fails" "1" "$(failed "$rc")"
  r Other "$e"
  rc=$?
  check "a failed count update fails" "1" "$(failed "$rc")"
  rm -f "$tmp/fail-edit"
  touch "$tmp/fail-view"
  r Other "$e"
  rc=$?
  check "a failed read fails" "1" "$(failed "$rc")"
  rm -f "$tmp/fail-view"
  printf '<!-- clean-nights: 2 -->' > "$tmp/body"
  touch "$tmp/fail-close"
  r Other "$e"
  rc=$?
  check "a failed close fails" "1" "$(failed "$rc")"
  check "and the issue stays open" "yes" "$(isopen)"
  rm -f "$tmp/fail-close" "$tmp/open"
  touch "$tmp/fail-create"
  r Other "$f"
  rc=$?
  check "a failed create fails" "1" "$(failed "$rc")"
  rm -f "$tmp/fail-create"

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
