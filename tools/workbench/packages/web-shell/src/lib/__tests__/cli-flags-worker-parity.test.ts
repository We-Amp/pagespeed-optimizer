// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// "Copy CLI Flags" against the worker's own sources, read when the test runs:
// a flag the worker does not accept keeps it from starting.
//
// Which options exist comes from the comparisons in the argument parser, not
// from the --help text: the parser is what refuses a flag, and its branch also
// shows which setting the flag changes. Only whether an option takes a value
// comes from the help text, through the parser the website's reference pages
// use, because one branch of the argument parser can serve two options.

import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, it, expect } from 'vitest';
import type { ConfigResponse } from '@pagespeed/api-client';
import { generateCliFlags, settingsWithoutCliFlag } from '../config-persistence';
import { IGNORED_SETTINGS, WORKER_CLI_FLAGS, WORKER_DEFAULTS } from '../worker-cli-flags';

const inRepo = (path: string): string =>
  fileURLToPath(import.meta.resolve(`../../../../../../../${path}`));
const read = (path: string): string => readFileSync(inRepo(path), 'utf8');

// Loaded by path: plain JavaScript that this package does not type-check.
const reference = await import(
  /* @vite-ignore */ inRepo('website/scripts/lib/reference-parsers.mjs')
);

const mainCc = read('src/worker/main.cc');

/** Option -> the code the worker runs for it. */
const branches = new Map<string, string>();
for (const source of [mainCc, read('src/worker/page_feature_flags.h')]) {
  const code: string = reference.stripComments(source);
  for (const m of code.matchAll(/\barg == "(--[a-z0-9-]+)"/g)) {
    const rest = code.slice(m.index + m[0].length);
    const end = rest.search(/\n {6}\} else if \(|\n {2}\}/);
    const body = end === -1 ? rest : rest.slice(0, end);
    branches.set(m[1], (branches.get(m[1]) ?? '') + body);
  }
}

const takesValue = new Set<string>(
  reference
    .parseWorkerUsage(mainCc)
    .filter((flag: { arg: string | null }) => flag.arg)
    .map((flag: { name: string }) => flag.name),
);

const configFileCc = read('src/worker/config_file.cc');

/** Every setting GET /v1/config reports. */
const reportedKeys = [...configFileCc.matchAll(/^\s*j\["(\w+)"\] = /gm)].map((m) => m[1]);

const workerTypes = new Map<string, string>(
  reference
    .parseConfigKeys(configFileCc, read('src/worker/worker.h'))
    .map((k: { key: string; type: string }) => [k.key, k.type]),
);

/** Settings of ConfigResponse that only a config saved earlier can hold. */
const FORMER_KEYS: Record<string, string | number | boolean> = {
  enable_browser_analysis: true,
  chrome_binary: '/opt/chrome',
  chrome_recycle_interval: 7,
  chrome_page_timeout: 7000,
  chrome_max_memory: 700,
  enable_browser_critical_css: false,
  enable_browser_lazy_loading: false,
  enable_browser_lcp_preload: false,
  enable_browser_image_sizing: false,
  browser_queue_size: 7,
  browser_profile_ttl: 700,
};

const TEXT_VALUES: Record<string, string> = {
  html_mode: 'markdown-static',
  svg_mode: 'auto',
  cache_mode: 'aggressive',
};

const keys = [...new Set([...reportedKeys, ...Object.keys(FORMER_KEYS)])];

function sampleValues(key: string): Array<string | number | boolean> {
  if (workerTypes.get(key) === 'boolean') return [true, false];
  if (typeof FORMER_KEYS[key] === 'boolean') return [true, false];
  return [FORMER_KEYS[key] ?? TEXT_VALUES[key] ?? 7];
}

/** The output for one setting that differs from its default. */
function flagsFor(key: string, value: unknown): string {
  return generateCliFlags(
    { [key]: value } as unknown as ConfigResponse,
    {} as Partial<ConfigResponse>,
  );
}

/** The arguments a POSIX shell passes on when the output is pasted into it. */
function shellArgs(output: string): string[] {
  const script = `for arg in ${output}; do printf '%s\\0' "$arg"; done`;
  const out = execFileSync('sh', ['-c', script], { encoding: 'utf8' });
  return out.split('\0').slice(0, -1);
}

/** Read the output as the worker reads its arguments. */
function parseAsWorker(output: string): Array<[string, string | null]> {
  const args = shellArgs(output);
  const parsed: Array<[string, string | null]> = [];
  for (let i = 0; i < args.length; i++) {
    const arg = args[i];
    if (!branches.has(arg)) throw new Error(`Unknown option: ${arg}`);
    if (!takesValue.has(arg)) {
      parsed.push([arg, null]);
    } else if (i + 1 < args.length) {
      parsed.push([arg, args[++i]]);
    } else {
      throw new Error(`Unknown option: ${arg} (its value is missing)`);
    }
  }
  return parsed;
}

describe('CLI flags the worker accepts', () => {
  it('finds the options and settings in the worker sources', () => {
    expect(branches.size).toBeGreaterThan(100);
    expect(takesValue.size).toBeGreaterThan(50);
    expect(reportedKeys.length).toBeGreaterThan(60);
    expect(branches.has('--jpeg-quality')).toBe(true);
    expect(takesValue.has('--jpeg-quality')).toBe(true);
    expect(takesValue.has('--disable-css')).toBe(false);
  });

  it.each(keys)('%s', (key) => {
    // A former disable_... name is carried over to its enable_... setting.
    const former =
      key.startsWith('disable_') &&
      reportedKeys.includes(key.replace('disable_', 'enable_'));
    for (const value of sampleValues(key)) {
      for (const [flag, arg] of parseAsWorker(flagsFor(key, value))) {
        // The flag changes this setting, and to this value.
        const assigned = [
          ...branches.get(flag)!.matchAll(/&config\.(\w+)|(\w+) =\s+(true|false)?/g),
        ]
          .map((m) => ({ name: m[1] ?? m[2], to: m[3] }))
          .filter(
            ({ name }) =>
              name.includes(key) ||
              key.endsWith(name) ||
              (key === 'enable_browser_analysis' && name === 'enabled'),
          );
        expect(assigned, `${flag} sets ${key}`).not.toEqual([]);
        if (arg !== null) {
          expect(arg).toBe(String(value));
        } else {
          expect(assigned.map((m) => m.to)).toContain(String(former ? !value : value));
        }
      }
    }
  });

  it('names exactly the settings no flag can change', () => {
    const flagChanges = (key: string) =>
      [...branches.values()].some((body) =>
        new RegExp(`config\\.(browser_analysis\\.)?${key}\\b`).test(body),
      );
    const reported = Object.fromEntries(reportedKeys.map((key) => [key, 7]));
    const left = settingsWithoutCliFlag(reported as unknown as ConfigResponse, {});
    expect(left.sort()).toEqual([
      'avif_speed',
      'cache_mode',
      'enable_font_preload',
      'no_quality_cap',
    ]);
    expect(left.filter(flagChanges)).toEqual([]);
  });

  it('compares with the defaults of the worker', () => {
    const html = /kDefaultHtmlMode = HtmlMode::k(\w+)/.exec(
      read('src/worker/html_mode.h'),
    );
    const expected: Record<string, unknown> = {
      html_mode: html?.[1].toLowerCase(),
    };
    for (const { key, type, default: value } of reference.parseConfigKeys(
      configFileCc,
      read('src/worker/worker.h'),
    )) {
      if (value === null || !reportedKeys.includes(key)) continue;
      if (type === 'boolean') expected[key] = value === 'true';
      else if (type === 'string') expected[key] = value;
      else expected[key] = Math.fround(Number(value));
    }
    expect(WORKER_DEFAULTS).toEqual(expected);
  });

  it('writes nothing for a worker with its default settings', () => {
    const config = {
      ...WORKER_DEFAULTS,
      disable_html: false,
      disable_image_dimensions: true,
      disable_script_deferral: true,
    } as unknown as ConfigResponse;
    expect(Object.keys(config).sort()).toEqual([...new Set(reportedKeys)].sort());
    expect(generateCliFlags(config, WORKER_DEFAULTS)).toBe('');
    expect(settingsWithoutCliFlag(config, WORKER_DEFAULTS)).toEqual([]);
  });

  it('leaves out only a value that is the default of the worker', () => {
    for (const [key, value] of Object.entries(WORKER_DEFAULTS)) {
      const flag = WORKER_CLI_FLAGS[key];
      if (typeof flag !== 'object') continue;
      if (!flag.on) expect(value, key).toBe(true);
      if (!flag.off) expect(value, key).toBe(false);
    }
  });

  it('skips only settings the worker calls ignored', () => {
    const help: Array<{ name: string; description: string }> =
      reference.parseWorkerUsage(mainCc);
    for (const key of IGNORED_SETTINGS) {
      const name = key.replace('enable_', 'no_').replaceAll('_', '-');
      const flag = help.find((f) => f.name === `--${name}`);
      if (flag) expect(flag.description).toMatch(/deprecated and ignored/i);
      else expect(configFileCc).toContain(`${key} is deprecated and ignored`);
    }
  });

  it.each([
    '/opt/my browser/chrome',
    "/opt/it's/chrome",
    '/opt/$HOME/`id`/chrome',
    '/opt/a;b|c&d/chrome',
    '/opt/two\nlines/chrome',
    '/opt/"x"\\y/*/chrome',
    '~/chrome',
    '',
  ])('passes %j through a shell unchanged', (path) => {
    const flags = flagsFor('chrome_binary', path);
    expect(parseAsWorker(flags)).toEqual([['--chrome-binary', path]]);
  });
});
