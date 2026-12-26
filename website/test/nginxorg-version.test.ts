// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { describe, expect, it } from 'vitest';
import {
  checkGuide,
  expectedVersion,
  packagedVersion,
  publishedVersions,
} from '../scripts/check-nginxorg-version.mjs';

const lines = [
  "It is built for nginx.org's stable nginx, 1.30.7, on Debian 13",
  'names (`<version>+ngx1.30.7~trixie`; on Enterprise Linux',
  'the package requires `nginx = 2:1.30.7`)',
  'FROM nginx:1.30.7',
  "| Native module for nginx.org's nginx (`nginx-module-pagespeed-nginxorg`) | 1.30.7 (stable) |",
  '| Stock nginx on Debian 13 | 1.26.3 |',
];

describe('check-nginxorg-version', () => {
  it('reads the one default version of the package build', () => {
    expect(packagedVersion('local ngx="${NGINXORG_VERSION:-1.30.7}"')).toBe('1.30.7');
    expect(() => packagedVersion('nothing here')).toThrow();
    expect(() =>
      packagedVersion('${NGINXORG_VERSION:-1.30.7} ${NGINXORG_VERSION:-1.30.8}'),
    ).toThrow();
  });

  it('knows the versions published later for the same module release only', () => {
    const tags =
      'v2.13.0\nnginxorg-v2.13.0-ngx1.30.10-r2\nnginxorg-v2.13.0-ngx1.30.8\nnginxorg-v2.12.0-ngx1.30.11\n';
    expect(publishedVersions('1.30.7', 'v2.13.0', tags)).toEqual(['1.30.7', '1.30.8', '1.30.10']);
  });

  it('takes the version of the guide only when it is published', () => {
    const published = ['1.30.7', '1.30.10'];
    const guide = (v: string) => `nginx.org's stable nginx, ${v}, on Debian 13`;
    expect(expectedVersion(guide('1.30.7'), published)).toBe('1.30.7');
    expect(expectedVersion(guide('1.30.10'), published)).toBe('1.30.10');
    expect(expectedVersion(guide('1.30.11'), published)).toBe('1.30.10');
    expect(expectedVersion('nothing', published)).toBe('1.30.10');
  });

  it('accepts a guide that names the packaged version', () => {
    expect(checkGuide(lines.join('\n'), '1.30.7')).toEqual([]);
  });

  it.each([0, 1, 2, 3, 4])('refuses another version on line %i', (i) => {
    const stale = lines.map((l, n) => (n === i ? l.replace('1.30.7', '1.30.6') : l));
    const problems = checkGuide(stale.join('\n'), '1.30.7');
    expect(problems).toHaveLength(1);
    expect(problems[0]).toMatch(new RegExp(`^${i + 1}: .*1\\.30\\.6`));
  });

  it.each([0, 1, 2, 3, 4])('refuses a guide without the form on line %i', (i) => {
    expect(checkGuide(lines.filter((_, n) => n !== i).join('\n'), '1.30.7')).toHaveLength(1);
  });
});
