// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * The base nginx configuration of a package install, for generated and
 * per-audit snippets. The Docker image has its base lines in its nginx.conf. The two nginx modules take different directives, and each rejects
 * the other's: a package install (`nginx-module-pagespeed`) knows
 * `pagespeed <Directive>`, the nginx in the Docker images knows `pagespeed_…`.
 * test/psi-snippets.test.ts keeps the block equal to the install guide.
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
