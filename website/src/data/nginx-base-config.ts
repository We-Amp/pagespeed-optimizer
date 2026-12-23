// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * The base nginx configuration of a package install, for generated and
 * per-audit snippets: the server block lines of /docs/getting-started/. An
 * `EnableFilters` line goes below them: without a FileCachePath, nginx refuses
 * `pagespeed on;`. test/psi-snippets.test.ts keeps the block equal to the guide.
 *
 * The nginx in the Docker images takes other directives (`pagespeed_...`), and
 * its nginx.conf already has its base lines. Each nginx rejects the
 * directives of the other.
 *
 * Kept apart from psi-mps-mapping.ts, which the scan pages load on demand.
 */
export const PACKAGE_NGINX_BASE = `pagespeed on;
pagespeed FileCachePath /var/cache/ngx_pagespeed;
pagespeed DaemonSocketPath /run/pagespeed-optimizer/notify.sock;
pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v3/cache;`;
