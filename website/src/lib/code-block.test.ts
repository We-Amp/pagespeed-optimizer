// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { describe, it, expect } from 'vitest';
import { createMarkdownProcessor } from '@astrojs/markdown-remark';
import rehypeCodeBlocks, { codeLangLabel, inferCodeLabel } from './code-block.mjs';

describe('code block', () => {
  it('labels languages, and leaves plain text unlabelled', () => {
    expect(codeLangLabel('bash')).toBe('shell');
    expect(codeLangLabel('nginx')).toBe('nginx');
    expect(codeLangLabel('csharp')).toBe('C#');
    expect(codeLangLabel('text')).toBe('');
    expect(codeLangLabel(undefined)).toBe('');
    expect(codeLangLabel('vcl')).toBe('VCL');
  });

  it('infers a label for a block without a language from its first code line', () => {
    expect(inferCodeLabel('ModPagespeedEnableFilters rewrite_css')).toBe('Apache');
    expect(inferCodeLabel('pagespeed EnableFilters rewrite_css;')).toBe('nginx');
    expect(inferCodeLabel('pagespeed EnableFilters rewrite_css')).toBe('IIS');
    expect(inferCodeLabel('<script data-pagespeed-no-defer>')).toBe('HTML');
    expect(inferCodeLabel('Accept: image/avif')).toBe('text');
    // Comments and blank lines are skipped.
    expect(inferCodeLabel('# turn it on\n\npagespeed on;')).toBe('nginx');
    expect(inferCodeLabel('// note\nModPagespeed on')).toBe('Apache');
  });

  it('wraps a highlighted Markdown code block in the figure with a head row', async () => {
    const md = await createMarkdownProcessor({
      shikiConfig: { themes: { light: 'github-light', dark: 'github-dark' }, defaultColor: false },
      rehypePlugins: [rehypeCodeBlocks],
    });
    const { code } = await md.render('```nginx\npagespeed on;\n```\n\n```\nplain\n```\n');
    expect(code).toMatch(
      /^<figure class="code-block code-block-line" data-lang="nginx"><div class="code-head"><span class="code-lang">nginx<\/span><\/div><pre class="astro-code/,
    );
    expect(code).toContain(
      '<figure class="code-block code-block-line" data-lang="text"><div class="code-head"><span class="code-lang">text</span></div><pre',
    );
  });

  it('keeps a multi-line block as a head row over the code', async () => {
    const md = await createMarkdownProcessor({
      shikiConfig: { themes: { light: 'github-light', dark: 'github-dark' }, defaultColor: false },
      rehypePlugins: [rehypeCodeBlocks],
    });
    const { code } = await md.render('```nginx\npagespeed on;\npagespeed off;\n```\n');
    expect(code).toMatch(/^<figure class="code-block" data-lang="nginx">/);
  });

  it('leaves out a label that repeats the platform section around the block', async () => {
    const md = await createMarkdownProcessor({
      shikiConfig: { themes: { light: 'github-light', dark: 'github-dark' }, defaultColor: false },
      rehypePlugins: [rehypeCodeBlocks],
    });
    const section = (label: string, body: string) =>
      `<div data-platform="x" data-platform-label="${label}">\n\n${body}\n\n</div>\n\n`;
    const { code } = await md.render(
      section('nginx', '```nginx\npagespeed on;\n```') +
        section('IIS', '```\npagespeed on\n```') +
        section('Apache', '```bash\nsudo a2enmod pagespeed\n```') +
        '```nginx\npagespeed on;\n```\n',
    );
    const heads = [...code.matchAll(/<div class="code-head">(.*?)<\/div>/g)].map((m) => m[1]);
    expect(heads).toEqual([
      '',
      '',
      '<span class="code-lang">shell</span>',
      '<span class="code-lang">nginx</span>',
    ]);
  });
});
