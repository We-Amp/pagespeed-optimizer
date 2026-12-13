# Bundled C/C++ CVE scan

`cve_scan.py` checks every bundled C/C++ library for CVEs:

- **NVD by CPE.** It keeps CVEs published after the pinned release and drops those whose NVD affected-version ranges exclude the pin.
- **OSV.dev by pinned commit.**

Every pull request runs it offline against the committed `nvd-snapshot.json` (see `.github/workflows/pipeline-pr.yml`). `.github/workflows/nvd-snapshot-refresh.yml` rebuilds the snapshot weekly and proposes it as a pull request.

| File | Role |
|---|---|
| `cpe-map.yaml` | CPE, release date and OSV source for each bundled library |
| `cve-ignore.yaml`, `osv-ignore.yaml` | Suppressions; each is justified and tied to a pin |
| `validate-deps.py` | Fails on a library without an entry, or on a stale suppression |
| `nvd-snapshot.json` | The committed NVD and OSV mirror the per-PR scan reads |
| `cve_scan.py`, `check_snapshot_refresh.py` | The shared engine (below) |
| `engine-pin.json`, `check-engine-pin.py` | Where the engine comes from, and the drift check |

The engine's own documentation, including the matching rules and the snapshot format, is in mod_pagespeed's [`tools/dependency/README.md`](https://github.com/We-Amp/mod_pagespeed/blob/master/tools/dependency/README.md).

## The shared engine

`cve_scan.py` and `check_snapshot_refresh.py` are byte-for-byte copies of the files with the same paths in We-Amp/mod_pagespeed. Do not edit them here.

They read two names from `tools/generate-sbom.py`:

- `cpp_dep_pins()`: the bundled libraries and their pinned versions;
- `CVE_SCAN_PRODUCT`: the product name.

`engine-pin.json` records the mod_pagespeed commit the files come from and each file's SHA-256. On every pull request, `check-engine-pin.py --verify-source` fails when any of these hold:

- a file's hash is not the recorded one;
- the file at that commit in We-Amp/mod_pagespeed is not the recorded one;
- the commit is not on mod_pagespeed's `master`;
- GitHub cannot be reached.

The source repository is fixed in `check-engine-pin.py`, not read from the record.

### Re-syncing after a change in mod_pagespeed

1. Make the change in mod_pagespeed and merge it to `master`.
2. Copy both files from that merged commit:

   ```sh
   C=<merged mod_pagespeed commit>
   for f in cve_scan.py check_snapshot_refresh.py; do
     curl -fsSL "https://raw.githubusercontent.com/We-Amp/mod_pagespeed/${C}/tools/dependency/${f}" \
       -o "tools/dependency/${f}"
   done
   ```

3. In `engine-pin.json`, set `source_commit` to that commit and each file's hash to `sha256sum tools/dependency/<file>`.
4. Run `python3 tools/dependency/check-engine-pin.py --verify-source`, then `python3 test/tools/dependency/cve_scan_test.py`.
5. If the change affects the snapshot format or what the scan reads from it, rebuild the snapshot:

   ```sh
   python3 tools/dependency/cve_scan.py --refresh --build-snapshot
   ```

   It must pass `check_snapshot_refresh.py` against the previous copy.
