---
title: 'Security hardening guide'
description: 'Security guidance for mod_pagespeed: restricting admin pages, domain authorization, untrusted content, CSS/XSS, cache poisoning, HTTPS, CVE patching.'
order: 57
group: 'Operate'
lastUpdated: 2026-12-26
---

## Overview

mod_pagespeed rewrites your HTML and the resources it references. That rewriting touches a few areas with security implications in production: admin-page access, domain authorization, and the handling of untrusted content. Each is covered below.

## Restrict admin page access

The admin pages at `/pagespeed_admin/` can purge caches and reveal configuration details. The process-wide `/pagespeed_global_admin/` endpoint is at least as sensitive. Always restrict access in production. See [Admin console](/docs/admin-console/) for setup.

### Hardening admin endpoints

Gate `/pagespeed_admin` and `/pagespeed_global_admin` where the web server itself decides which page a request reaches — `location =` / `^~` on nginx, `<Location>` on Apache, the module's `InfoUrlsLocalOnly` check on IIS. A WAF or upstream filter that matches the text of the URL can be bypassed. See [Admin Console — URL-path ACLs are brittle](/docs/admin-console/#url-path-acls-are-brittle).

On nginx, the admin, statistics, console and message pages are restricted with `location` blocks. Every `server` block where the module is on or in standby includes the restriction file from the [nginx install steps](/docs/installation-module/#native-nginx-module); a block with `pagespeed off;` needs none. The file covers the two admin paths. For each other path you set, add its `location` block from [Admin Console — Setup](/docs/admin-console/#setup). After updating from 1.16.0 or earlier, replace your access rules for these pages with the ones from that example; the update does not change rules that are already in your configuration.

## Domain authorization

mod_pagespeed only fetches resources from explicitly authorized domains. This prevents it from being used as an open proxy. Authorize only domains you control. See [Domain configuration](/docs/domain-configuration/).

## Untrusted content

mod_pagespeed rewrites URLs and inlines content. If your site serves user-generated HTML (forums, CMSes), consider:

- Inline filters (`inline_css`, `inline_javascript`) will inline resources from authorized domains into the page. If a user can inject `<link>` or `<script>` tags pointing to authorized domains, the inlined content appears in the HTML response.
- Use `ForbidFilters` to disable inlining in sections serving untrusted content.

## CSS and XSS

CSS can contain `url()` references and, in older browsers, expressions. mod_pagespeed's CSS rewriting preserves these constructs. If untrusted users can inject CSS into your pages, the rewritten CSS will still contain the injected content.

## Cache poisoning

mod_pagespeed caches optimized resources keyed by URL. If an attacker can manipulate request parameters that affect page content (but not the cache key), they could potentially poison the cache. mod_pagespeed mitigates this by including relevant request properties in cache keys.

## HTTPS

mod_pagespeed verifies SSL certificates when fetching HTTPS resources. Do not disable certificate verification in production. See [HTTPS configuration](/docs/https-configuration/).

## Verify a download {#verify-a-download}

The apt and yum repositories are signed, and your package manager checks the
signature. For a file you download from a GitHub release, check it yourself. For
container images, see [Verify the images](/docs/deployment/#verify-the-images).

Download the package and `SHA256SUMS` from the same release into one directory,
then compare the checksum:

```bash
sha256sum --check --ignore-missing SHA256SUMS
```

On macOS, use `shasum -a 256 --check --ignore-missing SHA256SUMS`. This finds a
damaged download. To check that We-Amp published the file, also use one of the
methods below. Which ones you can use depends on the release:

| Release tag                                         | PGP signature | Sigstore signature | GitHub attestation | `slsa-verifier` |
| --------------------------------------------------- | ------------- | ------------------ | ------------------ | --------------- |
| `module-v…` (module packages, IIS installer)        | 2.5.0 and later | 2.9.0 and later  | 2.9.0 and later    | 2.11.0 and later |
| `nginxorg-v…` (module for nginx.org packages)       | 2.9.2 and later | no               | no                 | 2.10.0 and later |
| `optimizer-v…` (optimizer worker)                   | 2.5.1 and later | 2.6.0 and later  | 2.6.0 and later    | 2.11.0 and later |
| `v…` (NuGet packages)                               | 2.5.2 and later | no               | no                 | 2.11.0 and later |

The `module-v…` and `nginxorg-v…` releases are in
[We-Amp/mod_pagespeed](https://github.com/We-Amp/mod_pagespeed/releases), the
`optimizer-v…` and `v…` releases in
[We-Amp/pagespeed-optimizer](https://github.com/We-Amp/pagespeed-optimizer/releases).
A module release also holds copies of the `pagespeed-optimizer` packages. Verify
those as files of the optimizer release with the same version.

### PGP signature

Download `SHA256SUMS.asc` from the release and `RELEASE-SIGNING-KEY.asc` from
the root of [the repository](https://github.com/We-Amp/mod_pagespeed). Show the
key first:

```bash
gpg --show-keys --with-fingerprint RELEASE-SIGNING-KEY.asc
```

The fingerprint must be `411D EFDB 5713 51D2 B25A EFCC 9C02 B5BD CCE7 5313`.
Then check the signature and the files:

```bash
gpg --dearmor < RELEASE-SIGNING-KEY.asc > release.gpg
gpgv --keyring ./release.gpg SHA256SUMS.asc SHA256SUMS \
  && sha256sum --check --ignore-missing SHA256SUMS
```

### Sigstore signature

This needs [cosign](https://docs.sigstore.dev/) 2.4.2 or later and
`SHA256SUMS.sigstore.json` from the release. For a module release:

```bash
cosign verify-blob SHA256SUMS \
  --bundle SHA256SUMS.sigstore.json \
  --certificate-identity https://github.com/We-Amp/mod_pagespeed/.github/workflows/pipeline-release-module.yml@refs/heads/master \
  --certificate-oidc-issuer https://token.actions.githubusercontent.com \
  --certificate-github-workflow-ref refs/tags/module-v2.14.0
sha256sum --check --ignore-missing SHA256SUMS
```

Put your own version in the tag. For an optimizer release, use
`refs/tags/optimizer-v<version>` and this identity:

```text
https://github.com/We-Amp/pagespeed-optimizer/.github/workflows/pipeline-release-optimizer.yml@refs/heads/main
```

### GitHub attestation

This needs the [GitHub CLI](https://cli.github.com/), and takes the package
itself:

```bash
gh attestation verify <package file> \
  --repo We-Amp/mod_pagespeed \
  --cert-identity https://github.com/We-Amp/mod_pagespeed/.github/workflows/pipeline-release-module.yml@refs/heads/master \
  --source-ref refs/tags/module-v2.14.0
```

This checks where the package was built. Add
`--predicate-type https://spdx.dev/Document/v2.3` to check its software bill of
materials (SBOM) instead. For an optimizer package, use
`--repo We-Amp/pagespeed-optimizer` with the tag and identity from the previous
section.

### Build provenance with slsa-verifier

This needs [slsa-verifier](https://github.com/slsa-framework/slsa-verifier) and
`multiple.intoto.jsonl` from the same release:

```bash
slsa-verifier verify-artifact <package file> \
  --provenance-path multiple.intoto.jsonl \
  --source-uri github.com/We-Amp/mod_pagespeed \
  --source-tag module-v2.14.0
```

For the optimizer and NuGet releases, use
`--source-uri github.com/We-Amp/pagespeed-optimizer` and their own tag. For an
`nginxorg-v…` release, replace the `--source-tag` line with
`--source-branch master`.

## Security patches

mod_pagespeed includes patches for all known CVEs from the open-source project. We-Amp maintains an ongoing security review process. If you discover a security issue, report it to [security@modpagespeed.com](mailto:security@modpagespeed.com) or through the [security policy](/security/).

## See also

- [Admin console](/docs/admin-console/) — restricting admin access
- [Domain configuration](/docs/domain-configuration/) — domain authorization
- [HTTPS configuration](/docs/https-configuration/) — SSL/TLS setup
- [Configuring Content-Security-Policy with mod_pagespeed](/blog/mod-pagespeed-content-security-policy/) — keeping optimization CSP-safe
