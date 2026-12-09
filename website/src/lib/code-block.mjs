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

/** hast nodes for the figure that wraps a <pre>. */
function wrap(/** @type {any} */ pre) {
  const lang = pre.properties?.dataLanguage ?? pre.properties?.['data-language'];
  const label = codeLangLabel(typeof lang === 'string' ? lang : undefined);
  /** @type {any[]} */
  const head = label
    ? [
        {
          type: 'element',
          tagName: 'span',
          properties: { className: ['code-lang'] },
          children: [{ type: 'text', value: label }],
        },
      ]
    : [];
  return {
    type: 'element',
    tagName: 'figure',
    properties: { className: ['code-block'], dataLang: label || 'text' },
    children: [
      { type: 'element', tagName: 'div', properties: { className: ['code-head'] }, children: head },
      pre,
    ],
  };
}

/**
 * rehype plugin: wrap every Shiki <pre> (class astro-code) in the code-block
 * figure. Runs after Astro's syntax highlighting.
 */
export default function rehypeCodeBlocks() {
  return (/** @type {any} */ tree) => {
    const visit = (/** @type {any} */ node) => {
      if (!node.children) return;
      node.children = node.children.map((/** @type {any} */ child) => {
        // Shiki's hast names the attribute `class` (a string); parsed HTML
        // uses `className` (an array).
        const raw = child.properties?.className ?? child.properties?.class;
        const cls = Array.isArray(raw) ? raw : String(raw ?? '').split(/\s+/);
        if (child.type === 'element' && child.tagName === 'pre' && cls.includes('astro-code')) {
          return wrap(child);
        }
        visit(child);
        return child;
      });
    };
    visit(tree);
  };
}
