// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * The shortest time in ms that `run` took in up to three runs; it stops at the
 * first one under `limitMs`. A pause of the machine makes one run slow, code
 * that is too slow makes every run slow.
 */
export function fastestRunMs(run: () => void, limitMs: number): number {
  let fastest = Infinity;
  for (let i = 0; i < 3 && fastest >= limitMs; i++) {
    const start = performance.now();
    run();
    fastest = Math.min(fastest, performance.now() - start);
  }
  return fastest;
}
