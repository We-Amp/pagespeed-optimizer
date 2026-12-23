// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import type { AuditMapping, Coverage } from './psi-mps-mapping';

/**
 * How far the server fixes an audit without your help. Every page that rates
 * an audit uses this: `full` is "Auto-fix", `partial` is "Partly". An audit
 * whose filters cover it but have to be switched on and tested counts as
 * partly.
 *
 * Kept apart from psi-mps-mapping.ts, which the scan pages load on demand.
 */
export function psiServerFix(m: AuditMapping): Coverage {
  return m.coverage === 'full' && m.conditional ? 'partial' : m.coverage;
}
