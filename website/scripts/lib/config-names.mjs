// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Configuration-name drift check: the matcher and the known-name sets.
 *
 * A blog post or docs page that names a configuration directive, a worker
 * flag or an ASP.NET Core option that the product does not have sends a
 * reader to a config that refuses to start (or silently does nothing). This
 * module finds such names in Markdown/MDX source and compares them with the
 * product's own lists:
 *
 *   module directives  src/data/reference/module-directives.json, generated
 *                      from the mod_pagespeed tree at the pinned tag (and
 *                      checked against it by the website-reference-drift CI
 *                      job)
 *   thin-module        src/data/reference/thin-module-directives.json,
 *   directives         generated from src/nginx/ngx_pagespeed_module.cc
 *   worker flags       src/data/reference/worker-flags.json, generated from
 *                      src/worker/main.cc (test/reference/source-parity)
 *   ASP.NET options    the public properties of the option classes in
 *                      samples/aspnetcore/src/WeAmp.PageSpeed.AspNetCore/Options/
 *
 * Recognition is deliberately conservative: a name is only checked where its
 * shape and position say what it is, so a false alarm stays rare and a hit
 * is worth reading.
 *
 *   ModPagespeedXxx        anywhere (prose, inline code, code blocks), in
 *                          any case (ModPageSpeedXxx too), compared
 *                          case-insensitively like Apache
 *   pagespeed Xxx          in code only, at the start of a statement
 *                          (nginx and IIS spelling of a module directive)
 *   pagespeed_xxx          in code only, as an nginx statement ending in
 *                          ";", or an inline code span followed by the word
 *                          "directive" (a bare `pagespeed_admin` is a URL
 *                          path, and pagespeed_* is also a metric prefix)
 *   --worker-flag          in a command line that runs the worker
 *                          (factory_worker ..., the worker image in docker
 *                          run, OPTIMIZER_OPTS=..., a compose/Helm
 *                          command or args list of a worker service), and in
 *                          an inline code span that is just a flag whose
 *                          family (first word) is a worker flag family; a
 *                          family other tools share (enable, max, cache, ...)
 *                          only when the line or section names the worker
 *   PageSpeed__A__B        anywhere (ASP.NET environment variable spelling)
 *   "PageSpeed": { ... }   keys of a JSON code block (appsettings.json)
 *   o.A.B = ...            assignments in an AddPageSpeed(o => ...) lambda
 *   `options.A.B`          inline code: options./o. paths, and a bare
 *   `Html.B`               Section.Prop for a nested option section
 *
 * A name ending in "*" or "-" (`--svg-*`, `--browser-`) names a family and
 * passes when some real flag starts with it. Intentional mentions of names
 * that do not exist (a migration table, a removed feature in a dated post)
 * live in scripts/config-names-allow.json with a reason each.
 */

import { readFileSync, readdirSync } from 'node:fs';
import path from 'node:path';

/** Markers that make a command line a worker invocation. */
const WORKER_COMMAND_RE = /(?:^|[\s/"'=(])(factory_worker(?:\.exe)?)(?=$|[\s"')])/;
const WORKER_IMAGE_RE = /\bpagespeed-worker(?::[\w.-]+)?(?=$|[\s"'])/;
const OPTIMIZER_OPTS_RE = /\bOPTIMIZER_OPTS=/;
const FLAG_RE = /(?<![\w-])(--(?:\[no-\])?[a-z0-9][a-z0-9-]*\*?)/g;

// ---------------------------------------------------------------------------
// Known names
// ---------------------------------------------------------------------------

/** Expand `--[no-]name` into its two spellings. */
export function expandFlag(name) {
  const m = /^--\[no-\](.+)$/.exec(name);
  return m ? [`--${m[1]}`, `--no-${m[1]}`] : [name];
}

/** The family of a flag: its first word after `--` and an optional `no-`. */
export function flagFamily(flag) {
  const bare = flag
    .replace(/^--/, '')
    .replace(/^\[no-\]/, '')
    .replace(/^no-/, '');
  return bare.split('-')[0];
}

/**
 * Public settable properties per class, from C# source text. Returns
 * Map<className, Map<propertyName, typeName>>.
 */
export function parseCsharpOptionClasses(sources) {
  const classes = new Map();
  for (const src of sources) {
    const classRe = /\bclass\s+(\w+)[^{]*\{/g;
    let cm;
    const starts = [];
    while ((cm = classRe.exec(src)) !== null) starts.push({ name: cm[1], at: cm.index });
    starts.forEach((c, i) => {
      const body = src.slice(c.at, i + 1 < starts.length ? starts[i + 1].at : src.length);
      const props = new Map();
      const propRe =
        /\bpublic\s+(?!const\b|static\b|sealed\b|class\b|enum\b)(?:required\s+)?([\w.<>?[\], ]+?)\s+([A-Z]\w*)\s*\{\s*(?:get|set|init)\b/g;
      let pm;
      while ((pm = propRe.exec(body)) !== null) props.set(pm[2], pm[1].replace(/\?$/, '').trim());
      classes.set(c.name, props);
    });
  }
  return classes;
}

/** Load every known-name set from the tree rooted at the website directory. */
export function loadKnownNames(websiteRoot) {
  const ref = (f) =>
    JSON.parse(readFileSync(path.join(websiteRoot, 'src/data/reference', f), 'utf8'));
  const moduleDirectives = new Map();
  for (const d of ref('module-directives.json').directives) {
    moduleDirectives.set(d.name.toLowerCase(), d.name);
  }
  const thin = new Set(ref('thin-module-directives.json').directives.map((d) => d.name));
  const flags = new Set(ref('worker-flags.json').flags.flatMap((f) => expandFlag(f.name)));
  const optionsDir = path.join(
    websiteRoot,
    '..',
    'samples/aspnetcore/src/WeAmp.PageSpeed.AspNetCore/Options',
  );
  const csFiles = readdirSync(optionsDir).filter((f) => f.endsWith('.cs'));
  const aspnet = parseCsharpOptionClasses(
    csFiles.map((f) => readFileSync(path.join(optionsDir, f), 'utf8')),
  );
  const chromeSwitches = parseChromeSwitches(
    readFileSync(path.join(websiteRoot, '..', CHROME_PROCESS_SOURCE), 'utf8'),
  );
  return makeKnown({ moduleDirectives, thin, flags, aspnet, chromeSwitches });
}

/**
 * The worker launches Chromium for browser analysis with a fixed set of
 * Chrome switches (src/browser/chrome_process.cc). Docs that explain that
 * launch name them in inline code; they are Chrome's flags, not the worker's,
 * so the bare-flag rule skips them.
 */
export const CHROME_PROCESS_SOURCE = 'src/browser/chrome_process.cc';
export function parseChromeSwitches(src) {
  return new Set([...src.matchAll(/"(--[a-z][a-z0-9-]*)/g)].map((m) => m[1]));
}

/**
 * Build the lookup object from raw sets (also used by the unit tests).
 *
 * @param {{
 *   moduleDirectives: Iterable<string> | Map<string, string>,
 *   thin: Iterable<string>,
 *   flags: Iterable<string>,
 *   aspnet?: Map<string, Map<string, string>>,
 *   chromeSwitches?: Iterable<string>,
 * }} sets
 */
export function makeKnown({ moduleDirectives, thin, flags, aspnet, chromeSwitches }) {
  const modMap =
    moduleDirectives instanceof Map
      ? moduleDirectives
      : new Map([...moduleDirectives].map((n) => [n.toLowerCase(), n]));
  const flagSet = new Set(flags);
  const families = new Set([...flagSet].map(flagFamily));
  return {
    moduleDirectives: modMap,
    thin: new Set(thin),
    flags: flagSet,
    flagFamilies: families,
    aspnet: aspnet ?? new Map(),
    chromeSwitches: new Set(chromeSwitches ?? []),
    aspnetRoot: 'PageSpeedOptions',
  };
}

/** Total number of names the check compares against, per kind. */
export function knownCounts(known) {
  let aspnet = 0;
  for (const props of known.aspnet.values()) aspnet += props.size;
  return {
    module: known.moduleDirectives.size,
    thin: known.thin.size,
    flag: known.flags.size,
    aspnet,
  };
}

// ---------------------------------------------------------------------------
// Markdown segmentation
// ---------------------------------------------------------------------------

/**
 * @typedef {{ line: number, text: string }} SourceLine
 * @typedef {{ line: number, lang: string, section: string, lines: SourceLine[] }} CodeBlock
 */

/**
 * Split Markdown/MDX source into prose lines and fenced code blocks.
 * Returns { prose: [{line, text, section}], blocks: [{line, lang, section, lines: [{line, text}]}] }.
 * Line numbers are 1-based; `section` is the text of the nearest h1/h2
 * heading above. Front matter counts as prose (it renders).
 *
 * @param {string} src
 * @returns {{ prose: Array<SourceLine & { section: string }>, blocks: CodeBlock[] }}
 */
export function segmentMarkdown(src) {
  const lines = src.split(/\r?\n/);
  const prose = [];
  const blocks = [];
  let open = null;
  let section = '';
  lines.forEach((text, i) => {
    const line = i + 1;
    if (open) {
      const close = new RegExp(
        `^\\s*${open.fence[0] === '`' ? '`' : '~'}{${open.fence.length},}\\s*$`,
      );
      if (close.test(text)) {
        blocks.push(open.block);
        open = null;
      } else {
        open.block.lines.push({ line, text });
      }
      return;
    }
    const fm = /^\s*(`{3,}|~{3,})\s*([\w+-]*)/.exec(text);
    if (fm) {
      open = { fence: fm[1], block: { line, lang: fm[2].toLowerCase(), section, lines: [] } };
      return;
    }
    const heading = /^#{1,2}\s+(.*)$/.exec(text);
    if (heading) section = heading[1];
    prose.push({ line, text, section });
  });
  if (open) blocks.push(open.block);
  return { prose, blocks };
}

/** Inline code spans of one prose line: [{text, after}] (after = rest of line). */
export function inlineSpans(text) {
  const out = [];
  const re = /(`+)([\s\S]*?[^`])\1(?!`)/g;
  let m;
  while ((m = re.exec(text)) !== null) {
    out.push({ text: m[2].trim(), after: text.slice(m.index + m[0].length) });
  }
  return out;
}

// ---------------------------------------------------------------------------
// Name extraction
// ---------------------------------------------------------------------------

// Apache directive names are case-insensitive, so ModPageSpeedX names the same
// directive as ModPagespeedX; the comparison is case-insensitive too.
function moduleApacheNames(text) {
  const out = [];
  for (const m of text.matchAll(/(?<![\w])ModPage[sS]peed([A-Z]\w*)/g)) out.push(m[1]);
  return out;
}

/** `pagespeed Xxx` at the start of a statement in a code line. */
function moduleNginxNames(text) {
  const out = [];
  for (const m of text.matchAll(/(?:^|[;{}]|^\s*-)\s*"?pagespeed\s+([A-Z][A-Za-z0-9]*)\b/g)) {
    out.push(m[1]);
  }
  return out;
}

/** `pagespeed_xxx ...;` nginx statements in a code line. */
function thinStatementNames(text) {
  const out = [];
  for (const m of text.matchAll(/(?:^|[;{}])\s*(pagespeed_[a-z0-9_]+)\b[^;#{}]*;/g)) out.push(m[1]);
  return out;
}

/** Flags in the worker part of one logical command line. */
export function workerFlagsInCommand(text) {
  let rest = null;
  const cmd = WORKER_COMMAND_RE.exec(text);
  const img = WORKER_IMAGE_RE.exec(text);
  const opts = OPTIMIZER_OPTS_RE.exec(text);
  const hits = [
    cmd && cmd.index + cmd[0].length,
    img && img.index + img[0].length,
    opts && opts.index + opts[0].length,
  ].filter((x) => x !== null && x !== undefined);
  if (hits.length === 0) return [];
  rest = text.slice(Math.min(...hits));
  // The worker's arguments end at the next shell separator.
  rest = rest.split(/\s(?:\||&&|\|\||;)\s|[;|](?=\s)/)[0];
  return [...rest.matchAll(FLAG_RE)].map((m) => m[1]);
}

/** Join shell (`\`) and PowerShell (backtick) continuation lines. */
function logicalLines(lines) {
  const out = [];
  let cur = null;
  for (const { line, text } of lines) {
    if (cur) {
      cur.text += ' ' + text.trim();
    } else {
      cur = { line, text };
    }
    if (/(?:\\|\s`)\s*$/.test(text)) {
      cur.text = cur.text.replace(/(?:\\|`)\s*$/, '');
      continue;
    }
    out.push(cur);
    cur = null;
  }
  if (cur) out.push(cur);
  return out;
}

/**
 * Worker flags in YAML: the `command:`/`args:` values of a block that runs
 * the worker (it names the worker image or binary, or a service called
 * worker). Returns [{line, name}].
 */
function yamlWorkerFlags(block) {
  const all = block.lines.map((l) => l.text).join('\n');
  if (!/pagespeed-worker|factory_worker|^\s{2}worker:\s*$/m.test(all)) return [];
  const out = [];
  let keyIndent = -1;
  for (const { line, text } of block.lines) {
    const indent = text.search(/\S/);
    if (indent === -1) continue;
    const key = /^(\s*)(?:-\s+)?(command|args):/.exec(text);
    if (key) {
      keyIndent = key[1].length;
    } else if (keyIndent >= 0 && indent <= keyIndent) {
      keyIndent = -1;
    }
    if (keyIndent >= 0) {
      for (const m of text.matchAll(FLAG_RE)) out.push({ line, name: m[1] });
    }
  }
  return out;
}

/** Strip // and /* *\/ comments outside strings, and trailing commas. */
export function stripJsonComments(src) {
  let out = '';
  let inStr = false;
  for (let i = 0; i < src.length; i++) {
    const c = src[i];
    if (inStr) {
      out += c;
      if (c === '\\') out += src[++i] ?? '';
      else if (c === '"') inStr = false;
    } else if (c === '"') {
      inStr = true;
      out += c;
    } else if (c === '/' && src[i + 1] === '/') {
      while (i < src.length && src[i] !== '\n') i++;
      out += '\n';
    } else if (c === '/' && src[i + 1] === '*') {
      i += 2;
      while (i < src.length && !(src[i] === '*' && src[i + 1] === '/')) i++;
      i++;
    } else {
      out += c;
    }
  }
  return out.replace(/,(\s*[}\]])/g, '$1');
}

/**
 * Does a dotted option path exist under PageSpeedOptions? Binding is
 * case-insensitive. A path that continues below a non-class property (a
 * dictionary or list value) is not ours to judge and passes.
 */
export function resolveAspnetPath(known, parts) {
  let cls = known.aspnet.get(known.aspnetRoot);
  for (const part of parts) {
    if (!cls) return true;
    const hit = [...cls.entries()].find(([k]) => k.toLowerCase() === part.toLowerCase());
    if (!hit) return false;
    cls = known.aspnet.get(hit[1]);
  }
  return true;
}

function aspnetJsonPaths(block) {
  const raw = block.lines.map((l) => l.text).join('\n');
  if (!/"PageSpeed"\s*:/.test(raw)) return [];
  let doc;
  try {
    doc = JSON.parse(stripJsonComments(raw));
  } catch {
    return [];
  }
  const root = doc && typeof doc === 'object' ? doc.PageSpeed : undefined;
  if (!root || typeof root !== 'object' || Array.isArray(root)) return [];
  const out = [];
  const walk = (obj, prefix) => {
    for (const [k, v] of Object.entries(obj)) {
      out.push({ path: [...prefix, k], leaf: !(v && typeof v === 'object' && !Array.isArray(v)) });
      if (v && typeof v === 'object' && !Array.isArray(v)) walk(v, [...prefix, k]);
    }
  };
  walk(root, []);
  const lineOf = (key) => {
    const hit = block.lines.find((l) => l.text.includes(`"${key}"`));
    return hit ? hit.line : block.line;
  };
  return out.map((p) => ({ line: lineOf(p.path[p.path.length - 1]), parts: p.path }));
}

/** Assignments to the options object inside an AddPageSpeed(o => ...) lambda. */
function aspnetLambdaPaths(block) {
  const raw = block.lines.map((l) => l.text).join('\n');
  const out = [];
  const lamRe = /AddPageSpeed\s*(\()\s*(\w+)\s*=>/g;
  let lam;
  while ((lam = lamRe.exec(raw)) !== null) {
    // The lambda ends where the AddPageSpeed( call's parenthesis closes.
    const open = lam.index + lam[0].indexOf('(');
    let depth = 0;
    let end = raw.length;
    for (let i = open; i < raw.length; i++) {
      if (raw[i] === '(') depth++;
      else if (raw[i] === ')' && --depth === 0) {
        end = i;
        break;
      }
    }
    const body = raw.slice(open, end);
    const re = new RegExp(`(?<![\\w.])${lam[2]}((?:\\.[A-Z]\\w*)+)\\s*=(?!=)`, 'g');
    for (const m of body.matchAll(re)) {
      const lineIdx = raw.slice(0, open + m.index).split('\n').length - 1;
      out.push({ line: block.lines[lineIdx].line, parts: m[1].slice(1).split('.') });
    }
  }
  return out;
}

/**
 * The WeAmp.PageSpeed.Sidecar package binds the same "PageSpeed" section
 * with its own options (Sidecar, Domains, AdminAuth, ...), from source that
 * is not in this repository. Its sections and examples are not checked: a
 * section whose heading names the sidecar, and any JSON block or path that
 * reaches into a Sidecar key.
 */
const SIDECAR_RE = /sidecar/i;

/**
 * Flag families that other tools share with the worker (Chrome's
 * --enable-features, Node's --max-old-space-size, curl's --max-time, apt's
 * --allow-*, docker's --log-*). A lone inline flag of one of these families
 * is only checked when the line or its section names the worker.
 */
export const GENERIC_FLAG_FAMILIES = new Set([
  'allow',
  'api',
  'cache',
  'connection',
  'console',
  'content',
  'disable',
  'enable',
  'help',
  'host',
  'html',
  'image',
  'log',
  'max',
  'num',
  'read',
  'security',
  'service',
  'shutdown',
  'target',
  'version',
  'web',
]);
const WORKER_CONTEXT_RE = /\bworker\b|factory_worker/i;

/**
 * Option paths written in inline code: `options.Html.EnableLazyLoad`,
 * `o.Worker.SocketPath`, or a bare `Section.Prop` whose Section is one of the
 * nested option sections (Cache, Html, Worker, Console). Returns path parts
 * below PageSpeedOptions, or null.
 */
export function aspnetInlinePath(span, known) {
  const viaVar = /^(?:options|o)\.([A-Z]\w*(?:\.[A-Z]\w*)+)$/.exec(span);
  if (viaVar) return viaVar[1].split('.');
  const bare = /^([A-Z]\w*)\.([A-Z]\w*)$/.exec(span);
  if (bare) {
    const root = known.aspnet.get(known.aspnetRoot);
    const type = root?.get(bare[1]);
    if (type && known.aspnet.has(type)) return [bare[1], bare[2]];
  }
  return null;
}
const isSidecarPath = (parts) => parts.some((p) => SIDECAR_RE.test(p));

function aspnetEnvPaths(text) {
  // One greedy \w+ (linear), split on the "__" separator afterwards.
  return [...text.matchAll(/\bPageSpeed__(\w+)/g)].map((m) => m[1].split('__'));
}

/**
 * Every checkable mention in one file's source:
 * [{line, kind: 'module'|'thin'|'flag'|'aspnet', name, where: 'prose'|'inline'|'block'}].
 */
export function extractMentions(src, known) {
  const { prose, blocks } = segmentMarkdown(src);
  const out = [];
  const add = (line, kind, name, where) => out.push({ line, kind, name, where });

  for (const { line, text, section } of prose) {
    const outside = text.replace(/(`+)[\s\S]*?[^`]\1(?!`)/g, ' ');
    for (const n of moduleApacheNames(outside)) add(line, 'module', n, 'prose');
    const aspnetOk = !SIDECAR_RE.test(section);
    for (const p of aspnetEnvPaths(outside)) {
      if (aspnetOk && !isSidecarPath(p)) add(line, 'aspnet', p.join('.'), 'prose');
    }
    for (const span of inlineSpans(text)) {
      const t = span.text;
      for (const n of moduleApacheNames(t)) add(line, 'module', n, 'inline');
      for (const n of moduleNginxNames(t)) add(line, 'module', n, 'inline');
      for (const n of thinStatementNames(t)) add(line, 'thin', n, 'inline');
      const bareThin = /^(pagespeed_[a-z0-9_]+)$/.exec(t);
      if (bareThin && /^\s*(?:\|\s*)?(?:\w+\s+){0,2}directive/i.test(span.after)) {
        add(line, 'thin', bareThin[1], 'inline');
      }
      for (const p of aspnetEnvPaths(t)) {
        if (aspnetOk && !isSidecarPath(p)) add(line, 'aspnet', p.join('.'), 'inline');
      }
      const optPath = aspnetInlinePath(t, known);
      if (optPath && aspnetOk && !isSidecarPath(optPath)) {
        add(line, 'aspnet', optPath.join('.'), 'inline');
      }
      const cmdFlags = workerFlagsInCommand(t);
      if (cmdFlags.length > 0) {
        for (const f of cmdFlags) add(line, 'flag', f, 'inline');
      } else {
        const bare = /^(--(?:\[no-\])?[a-z0-9][a-z0-9-]*\*?)(?:[ =][^`]*)?$/.exec(t);
        const family = bare && flagFamily(bare[1]);
        if (
          bare &&
          known.flagFamilies.has(family) &&
          !known.chromeSwitches.has(bare[1]) &&
          (!GENERIC_FLAG_FAMILIES.has(family) || WORKER_CONTEXT_RE.test(`${text}\n${section}`))
        ) {
          add(line, 'flag', bare[1], 'inline');
        }
      }
    }
  }

  for (const block of blocks) {
    const aspnetOk = !SIDECAR_RE.test(block.section);
    for (const { line, text } of block.lines) {
      for (const n of moduleApacheNames(text)) add(line, 'module', n, 'block');
      for (const n of moduleNginxNames(text)) add(line, 'module', n, 'block');
      for (const n of thinStatementNames(text)) add(line, 'thin', n, 'block');
      for (const p of aspnetEnvPaths(text)) {
        if (aspnetOk && !isSidecarPath(p)) add(line, 'aspnet', p.join('.'), 'block');
      }
    }
    const yamlFlags = /^ya?ml$/.test(block.lang) ? yamlWorkerFlags(block) : [];
    for (const f of yamlFlags) add(f.line, 'flag', f.name, 'block');
    if (yamlFlags.length === 0) {
      for (const { line, text } of logicalLines(block.lines)) {
        for (const f of workerFlagsInCommand(text)) add(line, 'flag', f, 'block');
      }
    }
    if (aspnetOk) {
      const json = aspnetJsonPaths(block);
      if (!json.some((p) => isSidecarPath(p.parts))) {
        for (const p of json) add(p.line, 'aspnet', p.parts.join('.'), 'block');
      }
      for (const p of aspnetLambdaPaths(block)) {
        if (!isSidecarPath(p.parts)) add(p.line, 'aspnet', p.parts.join('.'), 'block');
      }
    }
  }
  return out;
}

/** Is this mention a name the product has? */
export function isKnown(mention, known) {
  const { kind, name } = mention;
  if (kind === 'module') return known.moduleDirectives.has(name.toLowerCase());
  if (kind === 'thin') return known.thin.has(name);
  if (kind === 'flag') {
    const names = expandFlag(name);
    return names.every((n) => {
      if (n.endsWith('*') || n.endsWith('-')) {
        const prefix = n.replace(/\*$/, '');
        return [...known.flags].some((f) => f.startsWith(prefix) && f !== prefix);
      }
      return known.flags.has(n);
    });
  }
  if (kind === 'aspnet') return resolveAspnetPath(known, name.split('.'));
  return true;
}

/**
 * Findings for one file: unknown mentions not covered by the allowlist.
 * `allow` is the parsed allowlist; `used` (a Set) collects the allowlist
 * entries that matched, so the caller can report stale ones.
 */
export function checkSource(relPath, src, known, allow = [], used = new Set()) {
  const findings = [];
  for (const m of extractMentions(src, known)) {
    if (isKnown(m, known)) continue;
    const entry = allow.find(
      (a) =>
        a.file === relPath &&
        a.kind === m.kind &&
        (a.name === m.name ||
          (m.kind === 'module' && a.name.toLowerCase() === m.name.toLowerCase())),
    );
    if (entry) {
      used.add(entry);
      continue;
    }
    findings.push({ file: relPath, ...m });
  }
  return findings;
}

/** Validate allowlist entries; returns a list of problems (strings). */
export function validateAllowlist(entries) {
  const problems = [];
  const kinds = new Set(['module', 'thin', 'flag', 'aspnet']);
  entries.forEach((e, i) => {
    const where = `entry ${i} (${e.file ?? '?'} ${e.name ?? '?'})`;
    if (typeof e.file !== 'string' || !e.file) problems.push(`${where}: missing "file"`);
    if (!kinds.has(e.kind))
      problems.push(`${where}: "kind" must be one of ${[...kinds].join(', ')}`);
    if (typeof e.name !== 'string' || !e.name) problems.push(`${where}: missing "name"`);
    if (typeof e.reason !== 'string' || e.reason.trim().length < 20) {
      problems.push(`${where}: "reason" must say why the mention is intentional`);
    }
  });
  return problems;
}
