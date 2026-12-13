// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// One label per commercial destination: a call to action that goes to
// /pricing/ reads "Support pricing", one that goes to /support/ reads "What
// support covers". The retired variants must not come back, and neither may the
// old blog promise of a Docker Compose deploy (the main install path is the
// signed package repositories).

import { readFileSync, readdirSync, statSync } from 'node:fs';
import { join, relative, resolve } from 'node:path';
import { describe, expect, it } from 'vitest';

const SRC = resolve(__dirname, '../src');
const RETIRED = [
  'See pricing',
  'See support pricing',
  'Support options',
  'See support plans',
  'Docker Compose in 5 minutes',
];

function astroFiles(dir: string): string[] {
  return readdirSync(dir).flatMap((name) => {
    const path = join(dir, name);
    if (statSync(path).isDirectory()) return astroFiles(path);
    return path.endsWith('.astro') ? [path] : [];
  });
}

describe('commercial call-to-action labels', () => {
  it('no page or component uses a retired label', () => {
    const hits: string[] = [];
    for (const file of astroFiles(SRC)) {
      const text = readFileSync(file, 'utf8');
      for (const label of RETIRED) {
        if (text.includes(label)) hits.push(`${relative(SRC, file)}: ${label}`);
      }
    }
    expect(hits).toEqual([]);
  });
});
