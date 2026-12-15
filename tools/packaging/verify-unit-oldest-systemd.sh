#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# `systemd-analyze verify` of the shipped unit on the OLDEST systemd any
# package target ships: Ubuntu 22.04, systemd 249 (the glibc 2.34 floor of
# the deb/rpm leaves Debian 12, Ubuntu 22.04/24.04 and EL9/EL10; the others
# carry 252 or later).  The package-install rig boots Debian 12, Ubuntu 24.04
# and AlmaLinux 9, so without this a directive or value that 249 does not
# know would only be noticed on a customer host -- and systemd does not refuse
# such a unit, it logs "ignoring" and runs without the setting.
#
#   verify-unit-oldest-systemd.sh            run in a throwaway container
#   verify-unit-oldest-systemd.sh --inside   (what the container runs)
#
# Verified postures, each with the files from deploy/ the packages ship:
#   the unit alone; the unit + the browser-analysis drop-in (the default
#   install); the unit + the browser drop-in + the syscall-filter opt-out.
# A planted unknown key and a bad OOMPolicy= value are verified too and must
# be reported, so a reader that went blind cannot pass.
set -euo pipefail

IMAGE="ubuntu:22.04@sha256:b000e69a50ff940390233025e7a337fb8469b509e2334fa4d018ac30f3e18cdb"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"

if [[ "${1:-}" != "--inside" ]]; then
  exec docker run --rm -v "$REPO:/repo:ro" "$IMAGE" \
    bash /repo/tools/packaging/verify-unit-oldest-systemd.sh --inside
fi

export DEBIAN_FRONTEND=noninteractive
# The archive can fail or stall on a busy runner: the CI apt helper retries
# the index download, and the install is retried the same way the PR tier's
# toolchain install is.
APT_RETRY_ATTEMPTS=4 APT_RETRY_DELAY='10 30 60' bash /repo/tools/ci/apt-robust.sh update >/dev/null
retry() { "$@" && return 0; for d in 10 30 60; do echo "WARN: '$*' failed; retrying in ${d}s" >&2; sleep "$d"; "$@" && return 0; done; echo "ERROR: '$*' failed after 4 attempts" >&2; return 1; }
retry apt-get -qq -y install --no-install-recommends systemd >/dev/null
# shellcheck source=/dev/null
echo "=== $(. /etc/os-release && echo "$PRETTY_NAME"), $(systemctl --version | head -1) ==="

UNIT=/etc/systemd/system/pagespeed-optimizer.service
DROPINS="$UNIT.d"
install -D -m 0644 /repo/deploy/pagespeed-optimizer.service "$UNIT"
# verify checks that ExecStart= names an executable; the binary itself is
# not under test here.  The account the package's sysusers.d drop-in would
# create is made too, so a missing User=/Group= is never what is reported.
install -D -m 0755 /dev/null /usr/bin/pagespeed-optimizer
getent group pagespeed >/dev/null || groupadd --system pagespeed
getent passwd pagespeed >/dev/null \
  || useradd --system --gid pagespeed --no-create-home --shell /usr/sbin/nologin pagespeed

# What systemd says about the unit's own directives.  verify exits 0 for an
# unknown key or an unparsable value, so the text is the assertion.  Only
# lines systemd ties to a line of the unit or of one of its drop-ins
# ("<file>:<line>: ...") count: messages about the container itself (not
# booted with systemd, a unit named in Before= that is not installed) name
# no such line and cannot fail the check.
warnings() {
  SYSTEMD_COLORS=0 systemd-analyze verify "$UNIT" 2>&1 \
    | grep -E "^${UNIT//./\\.}(\.d/[^:]+)?:[0-9]+: " || true
}

fails=0
expect_clean() { # label
  local w; w="$(warnings)"
  if [[ -z "$w" ]]; then echo "ok: $1"; else
    echo "FAIL: $1 -- systemd 249 reported:" >&2
    printf '%s\n' "$w" | sed 's/^/  /' >&2
    fails=$((fails + 1))
  fi
}

expect_clean "the unit alone"
install -D -m 0644 /repo/deploy/pagespeed-optimizer-browser-analysis.conf \
  "$DROPINS/20-browser-analysis.conf"
expect_clean "the unit + the browser-analysis drop-in (default install)"
install -D -m 0644 /repo/deploy/pagespeed-optimizer-syscall-filter-off.conf \
  "$DROPINS/90-syscall-filter-off.conf"
expect_clean "the unit + the browser drop-in + the syscall-filter opt-out"

# Negative control: the same reader must see a planted mistake.
printf '[Service]\nOOMPolicy=bogus\nRigUnknownKey=1\n' > "$DROPINS/zz-rig-planted.conf"
PLANTED="$(warnings)"
if [[ "$PLANTED" == *bogus* && "$PLANTED" == *RigUnknownKey* ]]; then
  echo "ok: a planted bad value and unknown key are both reported"
else
  echo "FAIL: the planted mistakes were not reported; got: ${PLANTED:-nothing}" >&2
  fails=$((fails + 1))
fi

if [[ "$fails" -gt 0 ]]; then
  echo "verify-unit-oldest-systemd: $fails FAILURE(S)" >&2
  exit 1
fi
echo "verify-unit-oldest-systemd: all checks passed"
