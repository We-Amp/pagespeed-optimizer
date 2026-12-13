// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// code-block.mjs: the one code block. Markdown code (docs, blog, how-it-works,
// filter topics) and the CodeBlock component on hand-written pages render the
// same markup:
//
//   <figure class="code-block" data-lang="nginx">
//     <div class="code-head"><span class="code-lang">nginx</span></div>
//     <pre class="astro-code ...">...</pre>
//   </figure>
//
// The head row carries the language label, and the copy button that the
// layout script docks there (BaseLayout), so the button never covers code or
// sits on the scroll fade. The chrome (frame, padding, 13px in the docs and
// 14px elsewhere) is in global.css under `.code-block`.

/** Display label per Shiki language id; unknown ids show as written. */
const LABELS = {
  bash: 'shell',
  sh: 'shell',
  shell: 'shell',
  shellscript: 'shell',
  zsh: 'shell',
  console: 'shell',
  powershell: 'PowerShell',
  ps1: 'PowerShell',
  nginx: 'nginx',
  apache: 'Apache',
  apacheconf: 'Apache',
  json: 'JSON',
  yaml: 'YAML',
  yml: 'YAML',
  html: 'HTML',
  xml: 'XML',
  css: 'CSS',
  js: 'JavaScript',
  javascript: 'JavaScript',
  ts: 'TypeScript',
  typescript: 'TypeScript',
  csharp: 'C#',
  cs: 'C#',
  cshtml: 'Razor',
  razor: 'Razor',
  cpp: 'C++',
  c: 'C',
  http: 'HTTP',
  ini: 'INI',
  toml: 'TOML',
  dockerfile: 'Dockerfile',
  diff: 'diff',
  vcl: 'VCL',
  sql: 'SQL',
  python: 'Python',
  py: 'Python',
};

/** The label for a language id, or '' for plain text. */
export function codeLangLabel(/** @type {string | undefined} */ lang) {
  const id = (lang ?? '').toLowerCase();
  if (!id || id === 'text' || id === 'plaintext' || id === 'txt' || id === 'plain') return '';
  return /** @type {Record<string, string>} */ (LABELS)[id] ?? id;
}

/**
 * The label for a block written without a language, from its first line that
 * is not blank or a comment: an Apache directive, an nginx directive (ends in
 * a semicolon), an IIS directive (the nginx form without one), HTML, or text.
 */
export function inferCodeLabel(/** @type {string} */ code) {
  const line =
    code
      .split('\n')
      .map((l) => l.trim())
      .find((l) => l && !l.startsWith('#') && !l.startsWith('//')) ?? '';
  if (/^ModPagespeed/.test(line)) return 'Apache';
  if (/^pagespeed\b/.test(line)) return /;\s*$/.test(line) ? 'nginx' : 'IIS';
  if (line.startsWith('<')) return 'HTML';
  return 'text';
}

/** The head-row label of a block: its language, or one inferred from the code. */
export function codeBlockLabel(/** @type {string | undefined} */ lang, /** @type {string} */ code) {
  return codeLangLabel(lang) || inferCodeLabel(code);
}

/** The text of a hast node. */
function textOf(/** @type {any} */ node) {
  if (node.type === 'text') return node.value;
  return (node.children ?? []).map(textOf).join('');
}

/**
 * hast nodes for the figure that wraps a <pre>; a one-line block gets the
 * compact one-row form (code-block-line). `platform` is the label of the
 * platform section around the block (data-platform-label), if any: that
 * section already names the platform above the block, so a head-row label
 * that only repeats it is left out (the row and its copy button stay).
 */
function wrap(/** @type {any} */ pre, /** @type {string | null} */ platform) {
  const lang = pre.properties?.dataLanguage ?? pre.properties?.['data-language'];
  const label = codeBlockLabel(typeof lang === 'string' ? lang : undefined, textOf(pre));
  const shown = platform && platform.toLowerCase() === label.toLowerCase() ? '' : label;
  /** @type {any[]} */
  const head = shown
    ? [
        {
          type: 'element',
          tagName: 'span',
          properties: { className: ['code-lang'] },
          children: [{ type: 'text', value: shown }],
        },
      ]
    : [];
  return {
    type: 'element',
    tagName: 'figure',
    properties: {
      className: textOf(pre).replace(/\n+$/, '').includes('\n')
        ? ['code-block']
        : ['code-block', 'code-block-line'],
      dataLang: label,
    },
    children: [
      { type: 'element', tagName: 'div', properties: { className: ['code-head'] }, children: head },
      pre,
    ],
  };
}

const DIV_TAG = /<div\b([^>]*)>|<\/div\s*>/gi;
const PLATFORM_LABEL = /\bdata-platform-label=(?:"([^"]*)"|'([^']*)')/i;

/**
 * rehype plugin: wrap every Shiki <pre> (class astro-code) in the code-block
 * figure. Runs after Astro's syntax highlighting, before raw HTML is parsed:
 * a platform section written as HTML in Markdown is still an opening and a
 * closing raw node around the block, so the walk keeps a stack of the <div>
 * tags it has passed (and of real elements, for MDX) to know the section.
 */
export default function rehypeCodeBlocks() {
  return (/** @type {any} */ tree) => {
    /** @type {(string | null)[]} */
    const divs = [];
    const platform = () => [...divs].reverse().find((l) => l !== null) ?? null;
    const visit = (/** @type {any} */ node) => {
      if (!node.children) return;
      node.children = node.children.map((/** @type {any} */ child) => {
        if (child.type === 'raw') {
          for (const m of String(child.value).matchAll(DIV_TAG)) {
            if (m[0].startsWith('</')) divs.pop();
            else {
              const l = PLATFORM_LABEL.exec(m[1] ?? '');
              divs.push(l ? (l[1] ?? l[2] ?? '') : null);
            }
          }
          return child;
        }
        // Shiki's hast names the attribute `class` (a string); parsed HTML
        // uses `className` (an array).
        const raw = child.properties?.className ?? child.properties?.class;
        const cls = Array.isArray(raw) ? raw : String(raw ?? '').split(/\s+/);
        if (child.type === 'element' && child.tagName === 'pre' && cls.includes('astro-code')) {
          return wrap(child, platform());
        }
        const own = child.properties?.dataPlatformLabel;
        if (typeof own === 'string') divs.push(own);
        visit(child);
        if (typeof own === 'string') divs.pop();
        return child;
      });
    };
    visit(tree);
  };
}
