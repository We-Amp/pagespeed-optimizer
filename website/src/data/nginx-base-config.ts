// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * The base nginx configuration per install type, for generated and per-audit
 * snippets. The two nginx modules take different directives, and each rejects
 * the other's: a package install (`nginx-module-pagespeed`) knows
 * `pagespeed <Directive>`, the nginx in the Docker images knows `pagespeed_…`.
 * test/psi-snippets.test.ts keeps both blocks equal to the install guides.
 *
 * Kept apart from psi-mps-mapping.ts, which the scan pages load on demand.
 */

/**
 * The server block lines of /docs/getting-started/. An `EnableFilters` line
 * goes below them: without a FileCachePath, nginx refuses `pagespeed on;`.
 */
export const PACKAGE_NGINX_BASE = `pagespeed on;
pagespeed FileCachePath /var/cache/ngx_pagespeed;
pagespeed DaemonSocketPath /run/pagespeed-optimizer/notify.sock;
pagespeed DaemonVolumePath /var/cache/pagespeed-optimizer/v4/cache;`;

/** The nginx.conf lines of /docs/installation-docker/ (pagespeed-nginx image). */
export const DOCKER_NGINX_BASE = `pagespeed on;
pagespeed_cache_path /shared/cache.vol;`;
