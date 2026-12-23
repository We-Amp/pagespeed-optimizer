// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Left-nav configuration for the workbench console SPA.
 *
 * Items are rendered in order. A `separator: true` flag draws a divider
 * above the item. Routes themselves live under `src/routes/` and remain
 * reachable by URL even when their nav entry is hidden.
 */
export interface NavItem {
  label: string;
  href: string;
  description: string;
  /** Show a divider above this item. */
  separator?: boolean;
}

export const navItems: NavItem[] = [
  { label: 'Dashboard', href: '', description: 'Overview and stats' },
  {
    label: 'Configuration',
    href: '/config',
    description: 'Worker settings',
  },
  { label: 'URLs', href: '/urls', description: 'Cached URL inspector' },
  { label: 'Savings', href: '/savings', description: 'Bandwidth savings' },
  {
    label: 'Metrics',
    href: '/metrics',
    description: 'All counters and stats',
  },
  // Logs is hidden from the nav until its UX is finalized. The route
  // (`/logs`) remains reachable by URL. The guard in
  // `__tests__/nav-items.test.ts` prevents accidental re-introduction —
  // update it if you re-enable the entry.
  // { label: 'Logs', href: '/logs', description: 'Real-time log stream' },
  {
    label: 'About',
    href: '/about',
    description: 'Version & system info',
    separator: true,
  },
];
