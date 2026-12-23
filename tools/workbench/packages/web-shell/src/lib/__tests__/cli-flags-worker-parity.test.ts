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
const reportedKeys = [
  ...new Set([...configFileCc.matchAll(/\bj\["(\w+)"\]\s*=\s/g)].map((m) => m[1])),
];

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

/** Where the worker's name for a setting is not the name of the key. */
const WORKER_NAMES: Record<string, string> = {
  html_mode: 'cli_html_mode',
  disable_html: 'cli_disable_html',
  enable_image_dimensions: 'image_dimensions',
  disable_image_dimensions: 'image_dimensions',
  enable_script_deferral: 'script_deferral',
  disable_script_deferral: 'script_deferral',
  enable_browser_analysis: 'enabled',
  chrome_page_timeout: 'chrome_page_timeout_ms',
  chrome_max_memory: 'chrome_max_memory_mb',
  browser_profile_ttl: 'browser_profile_ttl_seconds',
};

/** The settings only the config file can change. */
const NO_FLAG = ['avif_speed', 'cache_mode', 'enable_font_preload', 'no_quality_cap'];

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
    // What the sources hold today. Fewer means the patterns above miss some,
    // or that the worker dropped one on purpose: then lower the number.
    expect(branches.size).toBeGreaterThanOrEqual(132);
    expect(takesValue.size).toBeGreaterThanOrEqual(83);
    expect(reportedKeys.length).toBeGreaterThanOrEqual(63);
    expect(branches.has('--jpeg-quality')).toBe(true);
    expect(takesValue.has('--jpeg-quality')).toBe(true);
    expect(takesValue.has('--disable-css')).toBe(false);
  });

  it.each(keys)('%s', (key) => {
    // A former disable_... name is carried over to its enable_... setting.
    const former =
      key.startsWith('disable_') &&
      reportedKeys.includes(key.replace('disable_', 'enable_'));
    let flags = 0;
    for (const value of sampleValues(key)) {
      for (const [flag, arg] of parseAsWorker(flagsFor(key, value))) {
        flags++;
        // The worker's branch for the flag sets this very setting...
        const body = branches.get(flag)!;
        const assigned = [
          ...body.matchAll(
            /(?:config\.(?:browser_analysis\.)?|\*|\b(?=cli_))(\w+) =\s+(true|false)?|&config\.(\w+)/g,
          ),
        ].map((m) => ({ name: m[1] ?? m[3], to: m[2] }));
        const names = new Set(assigned.map(({ name }) => name));
        if (names.has('cli_html_mode')) {
          // The one branch that serves two options.
          expect(names).toEqual(new Set(['cli_disable_html', 'cli_html_mode']));
          expect(flag).toBe(`--${key.replaceAll('_', '-')}`);
        } else {
          expect([...names], flag).toEqual([WORKER_NAMES[key] ?? key]);
          // ...and reads a value only if one was written.
          expect(body.includes('argv[++'), `${flag} takes a value`).toBe(arg !== null);
        }
        // ...to this value.
        if (arg !== null) {
          expect(arg).toBe(String(value));
        } else {
          expect(assigned.map((m) => m.to)).toContain(String(former ? !value : value));
        }
      }
    }
    if (NO_FLAG.includes(key) || IGNORED_SETTINGS.has(key)) expect(flags).toBe(0);
    else expect(flags, `flags for ${key}`).toBeGreaterThan(0);
  });

  it('names exactly the settings no flag can change', () => {
    const flagChanges = (key: string) =>
      [...branches.values()].some((body) =>
        new RegExp(`config\\.(browser_analysis\\.)?${key}\\b`).test(body),
      );
    const reported = Object.fromEntries(reportedKeys.map((key) => [key, 7]));
    const left = settingsWithoutCliFlag(reported as unknown as ConfigResponse, {});
    expect(left.sort()).toEqual(NO_FLAG);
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
    expect(Object.keys(config).sort()).toEqual([...reportedKeys].sort());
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
    '=chrome',
    '--no-lcp-preload',
  ])('passes %j through a shell unchanged', (path) => {
    const flags = flagsFor('chrome_binary', path);
    expect(parseAsWorker(flags)).toEqual([['--chrome-binary', path]]);
  });

  it('quotes a leading = sign, which zsh expands', () => {
    expect(flagsFor('chrome_binary', '=chrome')).toBe("--chrome-binary '=chrome'");
  });
});
