// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// config-names.test.ts: the matcher behind `npm run check:names`
// (scripts/check-config-names.mjs, scripts/lib/config-names.mjs): which
// directive, flag and option names it recognises in Markdown, where it
// deliberately looks away, how the allowlist applies, and that the known-name
// sets it loads are the real ones. Also checks the ASP.NET Core settings page
// against the option classes it documents.

import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { describe, expect, it } from 'vitest';
import {
  checkSource,
  expandFlag,
  extractMentions,
  isKnown,
  loadKnownNames,
  makeKnown,
  parseCsharpOptionClasses,
  resolveAspnetPath,
  segmentMarkdown,
  stripJsonComments,
  validateAllowlist,
  workerFlagsInCommand,
} from '../scripts/lib/config-names.mjs';

const WEBSITE_ROOT = fileURLToPath(new URL('..', import.meta.url));

const CS = `
public sealed class PageSpeedOptions
{
    public bool Enabled { get; set; } = true;
    public HtmlProcessingOptions Html { get; set; } = new();
    public List<string> ExcludePaths { get; set; } = [];
    public const string SectionName = "PageSpeed";
}
public sealed class HtmlProcessingOptions
{
    public bool EnableLazyLoad { get; set; } = true;
    public string? SocketPath
    {
        get { return null; }
    }
}`;

const known = makeKnown({
  moduleDirectives: ['EnableFilters', 'FileCachePath', 'MapRewriteDomain'],
  thin: ['pagespeed', 'pagespeed_cache_path', 'pagespeed_disallow'],
  flags: [
    '--cache-size',
    '--max-html-size',
    '--disable-css',
    '--svg-mode',
    '--svg-preset',
    '--enable-browser-analysis',
    '--no-async-css',
    '--[no-]agent-optimize-respect-ai-directives',
  ].flatMap(expandFlag),
  aspnet: parseCsharpOptionClasses([CS]),
  chromeSwitches: ['--disable-gpu'],
});

const unknownIn = (src: string) =>
  checkSource('x.md', src, known).map((f) => `${f.kind}:${f.name}:${f.where}`);

describe('module directives', () => {
  it('flags an unknown ModPagespeedXxx in prose, inline code and code blocks', () => {
    const src = [
      'Set ModPagespeedCacheSizeMb to 100.',
      'Use `ModPagespeedEnableFilterz rewrite_css`.',
      '```apache',
      'ModPagespeedNoSuchThing on',
      'ModPagespeedEnableFilters rewrite_css',
      '```',
    ].join('\n');
    expect(unknownIn(src)).toEqual([
      'module:CacheSizeMb:prose',
      'module:EnableFilterz:inline',
      'module:NoSuchThing:block',
    ]);
  });

  it('matches Apache directive names case-insensitively, like Apache does', () => {
    expect(unknownIn('`ModPagespeedFILECACHEPATH /x`')).toEqual([]);
  });

  it('reads the ModPageSpeedX spelling too (Apache does), but not the product name', () => {
    expect(unknownIn('`ModPageSpeedFileCachePath /x` and ModPageSpeedBar')).toEqual([
      'module:Bar:prose',
    ]);
    expect(unknownIn('ModPageSpeed 2.0, ModPagespeed on and kModPagespeedFoo')).toEqual([]);
  });

  it('checks `pagespeed Xxx` only in code, at the start of a statement', () => {
    const src = [
      'The pagespeed Bogus prose mention is not a statement.',
      '`pagespeed Bogus on;`',
      '```nginx',
      'server { pagespeed FileCachePath /x; pagespeed Nope on; }',
      '    pagespeed EnableFilters rewrite_css;',
      '    pagespeed on;',
      '```',
    ].join('\n');
    expect(unknownIn(src)).toEqual(['module:Bogus:inline', 'module:Nope:block']);
  });

  it('accepts the fetch directives from the generated reference', () => {
    const real = loadKnownNames(WEBSITE_ROOT);
    for (const name of ['CustomFetchHeader', 'MapOriginDomain', 'MapProxyDomain']) {
      expect(isKnown({ kind: 'module', name }, real), name).toBe(true);
    }
  });
});

describe('thin-module directives', () => {
  it('flags an unknown pagespeed_xxx nginx statement', () => {
    const src = [
      '```nginx',
      'pagespeed_enable_mmap_directory on;',
      'pagespeed_cache_path /x;',
      '```',
    ].join('\n');
    expect(unknownIn(src)).toEqual(['thin:pagespeed_enable_mmap_directory:block']);
  });

  it('flags an inline statement, and a bare name only when called a directive', () => {
    expect(unknownIn('Add `pagespeed_mmap on;` to the server block.')).toEqual([
      'thin:pagespeed_mmap:inline',
    ]);
    expect(unknownIn('| `pagespeed_cachepath` | nginx directive |')).toEqual([
      'thin:pagespeed_cachepath:inline',
    ]);
  });

  it('ignores admin paths and metric names', () => {
    const src = [
      'Open `pagespeed_admin` or `/pagespeed_global_admin/`.',
      'The `pagespeed_cache_entries` gauge counts entries.',
      '```',
      'pagespeed_cache_entries 1234',
      'location /pagespeed_admin { allow 127.0.0.1; }',
      '```',
    ].join('\n');
    expect(unknownIn(src)).toEqual([]);
  });
});

describe('worker flags', () => {
  it('reads flags after factory_worker, the worker image and OPTIMIZER_OPTS', () => {
    expect(workerFlagsInCommand('factory_worker --cache-size 1 --bogus')).toEqual([
      '--cache-size',
      '--bogus',
    ]);
    expect(
      workerFlagsInCommand(
        'docker run --rm --add-host x ghcr.io/we-amp/pagespeed-worker:2.11.0 --svg-mode auto',
      ),
    ).toEqual(['--svg-mode']);
    expect(workerFlagsInCommand('OPTIMIZER_OPTS="--api-socket --x"')).toEqual([
      '--api-socket',
      '--x',
    ]);
    expect(workerFlagsInCommand('ps aux | grep factory_worker')).toEqual([]);
    expect(workerFlagsInCommand('factory_worker --cache-size 1 | grep --color x')).toEqual([
      '--cache-size',
    ]);
    expect(workerFlagsInCommand('curl --max-time 5 http://x/')).toEqual([]);
  });

  it('joins continuation lines in a code block', () => {
    const src = [
      '```bash',
      'factory_worker \\',
      '  --cache-size 1 \\',
      '  --denoise-everything',
      '```',
    ].join('\n');
    expect(unknownIn(src)).toEqual(['flag:--denoise-everything:block']);
  });

  it('reads a compose command of a worker service, and nothing else in the block', () => {
    const src = [
      '```yaml',
      'services:',
      '  worker:',
      '    image: ghcr.io/we-amp/pagespeed-worker:2.11.0',
      '    command: >',
      '      --cache-size 1',
      '      --svg-modes auto',
      '    healthcheck:',
      '      test: ["CMD", "curl", "--fail", "http://x/"]',
      '```',
    ].join('\n');
    expect(unknownIn(src)).toEqual(['flag:--svg-modes:block']);
  });

  it('checks a bare inline flag only when its family is a worker family', () => {
    expect(unknownIn('Set `--svg-moode auto`.')).toEqual(['flag:--svg-moode:inline']);
    // Other tools' flags: apt, docker, curl, helm.
    expect(
      unknownIn('Run with `--allowerasing`, `--rm`, `--max-time 5`, `--reuse-values`.'),
    ).toEqual([]);
  });

  it('checks a generic family (enable, max, cache, ...) only in worker context', () => {
    // Chrome and Node flags that share a family with worker flags.
    expect(
      unknownIn('Chrome takes `--enable-features=Foo`; Node takes `--max-old-space-size=4096`.'),
    ).toEqual([]);
    expect(unknownIn('Size it with `--cache-sise`.')).toEqual([]);
    // The same names, on a line or in a section about the worker.
    expect(unknownIn('Start the worker with `--cache-sise` and `--max-old-space-size=1`.')).toEqual(
      ['flag:--cache-sise:inline', 'flag:--max-old-space-size:inline'],
    );
    expect(unknownIn('## Run factory_worker\n\nSet `--enable-everything`.')).toEqual([
      'flag:--enable-everything:inline',
    ]);
    expect(unknownIn('The worker takes `--max-html-size 10`.')).toEqual([]);
  });

  it('skips the Chrome switches the worker passes to Chromium', () => {
    expect(unknownIn('The worker runs Chrome with `--disable-gpu`.')).toEqual([]);
    expect(unknownIn('The worker runs Chrome with `--disable-gpus`.')).toEqual([
      'flag:--disable-gpus:inline',
    ]);
  });

  it('accepts a family wildcard only when a real flag has that prefix', () => {
    expect(unknownIn('The `--svg-*` flags and the `--svg-` family.')).toEqual([]);
    expect(unknownIn('The `--savedata-*` flags.')).toEqual([]); // family unknown here: not checked
    expect(unknownIn('The worker `--cache-foo-*` flags.')).toEqual(['flag:--cache-foo-*:inline']);
    expect(unknownIn('The `--svg-foo-*` flags.')).toEqual(['flag:--svg-foo-*:inline']);
  });

  it('expands --[no-]name into both spellings', () => {
    expect(expandFlag('--[no-]x')).toEqual(['--x', '--no-x']);
    expect(
      unknownIn(
        '`--agent-optimize-respect-ai-directives` and `--no-agent-optimize-respect-ai-directives`',
      ),
    ).toEqual([]);
  });
});

describe('ASP.NET Core options', () => {
  it('parses public settable properties, including a multi-line getter', () => {
    const classes = parseCsharpOptionClasses([CS]);
    expect([...classes.get('PageSpeedOptions')!.keys()]).toEqual([
      'Enabled',
      'Html',
      'ExcludePaths',
    ]);
    expect([...classes.get('HtmlProcessingOptions')!.keys()]).toEqual([
      'EnableLazyLoad',
      'SocketPath',
    ]);
  });

  it('resolves option paths case-insensitively and stops at values', () => {
    expect(resolveAspnetPath(known, ['Html', 'EnableLazyLoad'])).toBe(true);
    expect(resolveAspnetPath(known, ['html', 'enablelazyload'])).toBe(true);
    expect(resolveAspnetPath(known, ['Html', 'EnableScriptDeferal'])).toBe(false);
    expect(resolveAspnetPath(known, ['Bogus', 'X'])).toBe(false);
  });

  it('checks appsettings.json keys, with comments and trailing commas', () => {
    const src = [
      '```json',
      '{',
      '  "Logging": { "LogLevel": { "Default": "Information" } },',
      '  "PageSpeed": {',
      '    "Enabled": true, // on',
      '    "Html": { "EnableLazyLoad": true, "EnableBypass": true, },',
      '    "ExcludePaths": ["/api/"]',
      '  }',
      '}',
      '```',
    ].join('\n');
    expect(unknownIn(src)).toEqual(['aspnet:Html.EnableBypass:block']);
  });

  it('checks assignments inside the AddPageSpeed lambda only', () => {
    const src = [
      '```csharp',
      'builder.Services.AddPageSpeed(options =>',
      '{',
      '    options.Html.EnableLazyLoad = false;',
      '    options.RewriteLevel = "CoreFilters";',
      '});',
      'builder.Services.AddResponseCompression(options =>',
      '{',
      '    options.EnableForHttps = true;',
      '});',
      '```',
    ].join('\n');
    expect(unknownIn(src)).toEqual(['aspnet:RewriteLevel:block']);
  });

  it('checks option paths in inline code', () => {
    expect(
      unknownIn(
        'Set `options.Html.EnableLazyLoad`, `o.Html.SocketPath`, `Html.EnableLazyLoad`; ' +
          'not `options.Html.EnableLazyLaod`, `o.Html.Nope` or `Html.Bogus`.',
      ),
    ).toEqual([
      'aspnet:Html.EnableLazyLaod:inline',
      'aspnet:Html.Nope:inline',
      'aspnet:Html.Bogus:inline',
    ]);
    // A bare Section.Prop only for a known options section; other dotted names pass.
    expect(unknownIn('`Domains.AuthorizedDomains`, `Enabled.Foo`, `options.Enabled`')).toEqual([]);
  });

  it('leaves inline option paths in a sidecar section alone', () => {
    expect(unknownIn('## The sidecar\n\n`Html.FileCachePath` and `options.Html.Nope`')).toEqual([]);
    expect(unknownIn('`Sidecar.OriginPort` and `options.Sidecar.Mode`')).toEqual([]);
  });

  it('checks PageSpeed__ environment variables', () => {
    expect(
      unknownIn('Set `PageSpeed__Html__EnableLazyLoad=false` or PageSpeed__Html__Nope=1.'),
    ).toEqual(['aspnet:Html.Nope:prose']);
  });

  it('leaves the sidecar package alone (its options are not in this repository)', () => {
    const src = [
      '## The sidecar: WeAmp.PageSpeed.Sidecar',
      '```json',
      '{ "PageSpeed": { "RewriteLevel": "CoreFilters" } }',
      '```',
      '## Middleware',
      '```json',
      '{ "PageSpeed": { "Sidecar": { "OriginPort": 0 }, "RewriteLevel": "x" } }',
      '```',
    ].join('\n');
    expect(unknownIn(src)).toEqual([]);
  });
});

describe('segmentation', () => {
  it('separates fenced blocks (backtick and tilde, indented) from prose', () => {
    const { prose, blocks } = segmentMarkdown(
      ['a', '  ```bash', '  x', '  ```', '~~~', 'y', '~~~', 'b'].join('\n'),
    );
    expect(prose.map((p) => p.text)).toEqual(['a', 'b']);
    expect(blocks.map((b) => [b.lang, b.lines.map((l) => l.text)])).toEqual([
      ['bash', ['  x']],
      ['', ['y']],
    ]);
  });

  it('reports 1-based line numbers', () => {
    const m = extractMentions('one\n\n`ModPagespeedX on`', known);
    expect(m).toEqual([{ line: 3, kind: 'module', name: 'X', where: 'inline' }]);
  });

  it('strips JSON comments without touching strings', () => {
    expect(JSON.parse(stripJsonComments('{"a": "http://x", /* c */ "b": 1, // d\n}'))).toEqual({
      a: 'http://x',
      b: 1,
    });
  });
});

describe('allowlist', () => {
  const allow = [
    {
      file: 'x.md',
      kind: 'module',
      name: 'CacheSizeMb',
      reason: 'Migration table names the old directive.',
    },
    {
      file: 'y.md',
      kind: 'module',
      name: 'Unused',
      reason: 'An entry that matches nothing at all.',
    },
  ];

  it('suppresses only the named file, kind and name, and records what it used', () => {
    const used = new Set();
    const src = 'ModPagespeedCacheSizeMb and ModPagespeedOther';
    expect(checkSource('x.md', src, known, allow, used).map((f) => f.name)).toEqual(['Other']);
    expect(checkSource('z.md', src, known, allow, new Set()).map((f) => f.name)).toEqual([
      'CacheSizeMb',
      'Other',
    ]);
    expect([...used]).toEqual([allow[0]]);
  });

  it('requires a file, a kind, a name and a reason', () => {
    expect(validateAllowlist(allow)).toEqual([]);
    expect(
      validateAllowlist([{ file: 'x.md', kind: 'bogus', name: 'X', reason: 'short' }]),
    ).toHaveLength(2);
  });

  it('the committed allowlist is valid', () => {
    const committed = JSON.parse(
      readFileSync(path.join(WEBSITE_ROOT, 'scripts/config-names-allow.json'), 'utf8'),
    );
    expect(validateAllowlist(committed.entries)).toEqual([]);
  });
});

describe('the real known-name sets', () => {
  const real = loadKnownNames(WEBSITE_ROOT);

  it('loads every source with plausible sizes', () => {
    expect(real.moduleDirectives.size).toBeGreaterThan(300);
    expect(real.thin.size).toBeGreaterThan(10);
    expect(real.flags.size).toBeGreaterThan(100);
    expect(real.aspnet.get('PageSpeedOptions')?.size).toBeGreaterThan(10);
    expect(real.chromeSwitches.has('--disable-gpu')).toBe(true);
  });

  it('knows names that drifted in the past are gone', () => {
    expect(isKnown({ kind: 'thin', name: 'pagespeed_enable_mmap_directory' }, real)).toBe(false);
    expect(isKnown({ kind: 'module', name: 'CacheSizeMb' }, real)).toBe(false);
    expect(isKnown({ kind: 'flag', name: '--cache-size' }, real)).toBe(true);
  });
});

// The ASP.NET Core settings page documents the option classes in tables, one
// per section heading (`PageSpeed`, `PageSpeed:Cache`, ...). Every option row
// must name a property of that section's class, so a renamed or removed
// option cannot stay on the reference page.
describe('aspnet-configuration.md option tables match the option classes', () => {
  const real = loadKnownNames(WEBSITE_ROOT);
  const page = readFileSync(
    path.join(WEBSITE_ROOT, 'src/content/docs/aspnet-configuration.md'),
    'utf8',
  );
  const rows: Array<{ section: string[]; name: string; line: number }> = [];
  let section: string[] | null = null;
  page.split('\n').forEach((text, i) => {
    const h = /^#{2,4}\s.*\(`PageSpeed(?::(\w+))?`\)/.exec(text);
    if (h) section = h[1] ? [h[1]] : [];
    else if (/^#{2,3}\s/.test(text)) section = null;
    const row = /^\|\s*`(\w+)`\s*\|/.exec(text);
    if (section && row) rows.push({ section, name: row[1], line: i + 1 });
  });

  it('finds the option tables', () => {
    expect(rows.length).toBeGreaterThan(25);
  });

  it('every option row names a real property', () => {
    const bad = rows
      .filter((r) => !resolveAspnetPath(real, [...r.section, r.name]))
      .map((r) => `line ${r.line}: ${[...r.section, r.name].join(':')}`);
    expect(bad).toEqual([]);
  });
});
