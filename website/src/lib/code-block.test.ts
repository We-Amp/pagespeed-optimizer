// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { describe, it, expect } from 'vitest';
import { createMarkdownProcessor } from '@astrojs/markdown-remark';
import rehypeCodeBlocks, { codeLangLabel } from './code-block.mjs';

describe('code block', () => {
  it('labels languages, and leaves plain text unlabelled', () => {
    expect(codeLangLabel('bash')).toBe('shell');
    expect(codeLangLabel('nginx')).toBe('nginx');
    expect(codeLangLabel('csharp')).toBe('C#');
    expect(codeLangLabel('text')).toBe('');
    expect(codeLangLabel(undefined)).toBe('');
    expect(codeLangLabel('vcl')).toBe('VCL');
  });

  it('wraps a highlighted Markdown code block in the figure with a head row', async () => {
    const md = await createMarkdownProcessor({
      shikiConfig: { themes: { light: 'github-light', dark: 'github-dark' }, defaultColor: false },
      rehypePlugins: [rehypeCodeBlocks],
    });
    const { code } = await md.render('```nginx\npagespeed on;\n```\n\n```\nplain\n```\n');
    expect(code).toMatch(
      /^<figure class="code-block" data-lang="nginx"><div class="code-head"><span class="code-lang">nginx<\/span><\/div><pre class="astro-code/,
    );
    expect(code).toContain(
      '<figure class="code-block" data-lang="text"><div class="code-head"></div><pre',
    );
  });
});
