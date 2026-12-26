#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 We-Amp B.V.
#
# Test for match_debian_packages in tools/sbom/dep-scan.sh: in an Ubuntu image
# the packages from Debian are matched against Debian's data. Uses the pinned
# syft and grype and the pinned database, over a made-up package list; `docker`
# is a stand-in, there is no image.
#
# Run (GRYPE_DB_CACHE_DIR provisioned by tools/sbom/provision-grype-db.sh):
#   GRYPE_DB_AUTO_UPDATE=false GRYPE_DB_VALIDATE_AGE=false \
#     tools/ci/test_dep_scan_debian.sh

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SCRIPT="${HERE}/../sbom/dep-scan.sh"

WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}"' EXIT

BIN="${WORK}/bin"
mkdir -p "${BIN}"
REAL_SYFT="$(command -v syft)"
REAL_GRYPE="$(command -v grype)"
export REAL_SYFT REAL_GRYPE

# `syft <image> <options>` writes the package list ${FAKE_PACKAGES} in the
# formats that the options ask for.
cat > "${BIN}/syft" <<'SYFT'
#!/usr/bin/env bash
[ "$1" = version ] && exec "${REAL_SYFT}" version
shift
exec "${REAL_SYFT}" convert "${FAKE_PACKAGES}" "$@"
SYFT
# The first scan always works; the one of the Debian packages fails with
# FAKE_DEBIAN_FAILS=1.
cat > "${BIN}/grype" <<'GRYPE'
#!/usr/bin/env bash
case "${FAKE_DEBIAN_FAILS:-}$*" in 1sbom:*.debian.json*) exit 1 ;; esac
exec "${REAL_GRYPE}" "$@"
GRYPE
cat > "${BIN}/docker" <<'DOCKER'
#!/usr/bin/env bash
[ "$1 $2 $3" = "image inspect modpagespeed/worker:latest" ]
DOCKER
chmod +x "${BIN}"/*

# packages <file> <chromium version>
packages() {
  jq -n --arg chromium "$2" '
    def deb($name; $version; $maintainer):
      {id: $name, name: $name, version: $version, type: "deb",
       foundBy: "dpkg-db-cataloger", language: "", locations: [], licenses: [], cpes: [],
       purl: "pkg:deb/ubuntu/\($name)@\($version | @uri)?arch=amd64&distro=ubuntu-24.04",
       metadataType: "dpkg-db-entry",
       metadata: {package: $name, source: "", version: $version, sourceVersion: "",
                  architecture: "amd64", maintainer: $maintainer, installedSize: 1, files: []}};
    {artifacts: [
       deb("made-up-ubuntu"; "1.0-1build1"; "Ubuntu Developers <ubuntu-devel-discuss@lists.ubuntu.com>"),
       deb("made-up-apt"; "2.8.4ubuntu0.1"; "APT Development Team <deity@lists.debian.org>"),
       deb("chromium"; $chromium; "Debian Chromium Team <chromium@packages.debian.org>"),
       deb("made-up-debian"; "1:2.1.5-2"; "A Developer <someone@debian.org>"),
       deb("made-up-llvm"; "1:20.1.8~++20250804-1~exp1"; "LLVM Packaging Team <pkg-llvm-team@lists.alioth.debian.org>"),
       deb("made-up-sixth"; "3.0-1+deb12u1"; "A Developer <someone@example.org>")],
     artifactRelationships: [], files: [],
     source: {id: "made-up", name: "made-up", version: "1", type: "directory", metadata: {path: "/"}},
     distro: {prettyName: "Ubuntu 24.04 LTS", name: "Ubuntu", id: "ubuntu", idLike: ["debian"],
              version: "24.04", versionID: "24.04", versionCodename: "noble"},
     descriptor: {name: "syft", version: "1.44.0"},
     schema: {version: "16.1.3", url: "https://raw.githubusercontent.com/anchore/syft/main/schema/json/schema-16.1.3.json"}}
  ' > "$1"
}
packages "${WORK}/old.json" "150.0.7871.100-1~deb12u1"
# Newer than any fix, so that a new database does not change the result.
packages "${WORK}/new.json" "9999.0.0.0-1~deb12u1"

fails=0
check() {  # <name> <command...>
  local name="$1"
  shift
  if "$@"; then
    echo "ok   ${name}"
  else
    echo "FAIL ${name}"
    sed 's/^/     /' "${WORK}/log" | tail -n 30
    fails=$((fails + 1))
  fi
}
# scan <package list>: sets rc and row, the summary line of the image.
scan() {
  rc=0
  FAKE_PACKAGES="$1" OUT_DIR="${WORK}/out" PATH="${BIN}:${PATH}" \
    bash "${SCRIPT}" --images --fail-on medium --surfaces image >"${WORK}/log" 2>&1 || rc=$?
  row="$(grep '^| modpagespeed-worker-latest | image |' "${WORK}/out/SUMMARY.md" || true)"
}
has() { [[ "$1" == *"$2"* ]]; }

scan "${WORK}/old.json"
check "an old Chromium fails the gate" [ "${rc}" -eq 1 ]
check "and is in the report" \
  grep -q 'chromium@150.0.7871.100-1~deb12u1 CVE-' "${WORK}/log"

scan "${WORK}/new.json"
check "a new Chromium passes" [ "${rc}" -eq 0 ]
check "the packages from Debian are found by origin, not by name" \
  grep -q '2 package(s) matched against Debian 12' "${WORK}/log"
other="$(grep '| image, other origin |' "${WORK}/out/SUMMARY.md" || true)"
check "packages from elsewhere have a row" has "${other}" \
  "| 2 | not covered: made-up-llvm 1:20.1.8~++20250804-1~exp1, made-up-sixth 3.0-1+deb12u1 |"

FAKE_DEBIAN_FAILS=1
export FAKE_DEBIAN_FAILS
scan "${WORK}/new.json"
check "a failed Debian scan fails the gate" [ "${rc}" -eq 1 ]
check "and its row says so" has "${row}" "**scan failed**"

# The release in dep-scan.sh is the one the images install from.
check "install-chromium.sh installs from Debian 12" \
  grep -q 'debian bookworm main' "${HERE}/../../docker/install-chromium.sh"
check "dep-scan.sh matches against Debian 12" grep -q '^DEBIAN_RELEASE=12 ' "${SCRIPT}"

[ "${fails}" -eq 0 ] || { echo "FAILED: ${fails} case(s)"; exit 1; }
echo "PASS"
