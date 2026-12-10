// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// docs-blog-links.test.ts: the "Background reading" posts on docs pages
// (src/data/docs-blog-links.ts) name real docs pages and real, published,
// indexable posts, stay within the per-page limit, and do not repeat a post
// the page already links in its text.

import { existsSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { describe, it, expect } from 'vitest';
import { DOCS_BLOG_LINKS, MAX_DOCS_BLOG_LINKS } from '../src/data/docs-blog-links.mjs';
import {
  blogPostTitle,
  loadDocs,
  loadManifests,
  renderDocMarkdown,
} from '../src/lib/docs-markdown.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const blogDir = path.join(root, 'src/content/blog');
const docsDir = path.join(root, 'src/content/docs');

function docsFile(id: string): string | undefined {
  return ['.md', '.mdx'].map((ext) => path.join(docsDir, `${id}${ext}`)).find((f) => existsSync(f));
}

function frontmatter(file: string): string {
  const m = readFileSync(file, 'utf8').match(/^---\n([\s\S]*?)\n---/);
  return m ? m[1] : '';
}

// robots.txt Disallow rules of the catch-all group.
function disallowedPrefixes(): string[] {
  const robots = readFileSync(path.join(root, 'public/robots.txt'), 'utf8');
  const prefixes: string[] = [];
  let inStar = false;
  for (const raw of robots.split('\n')) {
    const line = raw.trim();
    const ua = line.match(/^User-agent:\s*(.+)$/i);
    if (ua) {
      inStar = ua[1].trim() === '*';
      continue;
    }
    const dis = line.match(/^Disallow:\s*(\S+)/i);
    if (inStar && dis) prefixes.push(dis[1]);
  }
  return prefixes;
}

const pairs = Object.entries(DOCS_BLOG_LINKS).flatMap(([doc, links]) =>
  links.map((link) => [doc, link.post] as const),
);

describe('docs background reading', () => {
  it.each(Object.keys(DOCS_BLOG_LINKS))('%s is a docs page', (doc) => {
    expect(docsFile(doc), `no src/content/docs/${doc}.md(x)`).toBeDefined();
  });

  it.each(Object.entries(DOCS_BLOG_LINKS))(
    `%s has at most ${MAX_DOCS_BLOG_LINKS} entries, none twice`,
    (_doc, links) => {
      expect(links.length).toBeGreaterThan(0);
      expect(links.length).toBeLessThanOrEqual(MAX_DOCS_BLOG_LINKS);
      expect(new Set(links.map((l) => l.post)).size).toBe(links.length);
    },
  );

  it.each(pairs)('%s -> %s is a published, indexable post', (_doc, post) => {
    const file = path.join(blogDir, `${post}.md`);
    expect(existsSync(file), `no src/content/blog/${post}.md`).toBe(true);
    const fm = frontmatter(file);
    expect(fm).not.toMatch(/^draft:\s*true/m);
    expect(fm).not.toMatch(/^noindex:\s*true/m);
    const url = `/blog/${post}/`;
    for (const prefix of disallowedPrefixes()) {
      expect(url.startsWith(prefix), `robots.txt disallows ${prefix}`).toBe(false);
    }
  });

  it('the blog post route never marks a post noindex', () => {
    const route = readFileSync(path.join(root, 'src/pages/blog/[slug].astro'), 'utf8');
    expect(route).not.toMatch(/\bnoindex\b/);
  });

  it.each(pairs)('%s does not already link %s in its text', (doc, post) => {
    const body = readFileSync(docsFile(doc)!, 'utf8');
    expect(body).not.toContain(`/blog/${post}/`);
  });

  it('the Markdown twin carries the same posts, in order', () => {
    const manifests = loadManifests();
    const docs = new Map(loadDocs().map((d) => [d.slug, d]));
    for (const [doc, links] of Object.entries(DOCS_BLOG_LINKS)) {
      const md = renderDocMarkdown(docs.get(doc)!, manifests);
      const section = md.split('\n## Background reading\n')[1];
      expect(section, `${doc}.md has no Background reading section`).toBeDefined();
      const items = section.trim().split('\n');
      expect(items).toEqual(
        links.map(
          (l) =>
            `- [${blogPostTitle(l.post)}](https://modpagespeed.com/blog/${l.post}/)${l.experimental ? ' (experimental)' : ''}: ${l.why}`,
        ),
      );
    }
  });

  it('a page without entries has no Background reading section in its twin', () => {
    const doc = loadDocs().find((d) => d.slug === 'getting-started')!;
    expect(DOCS_BLOG_LINKS['getting-started']).toBeUndefined();
    expect(renderDocMarkdown(doc, loadManifests())).not.toContain('## Background reading');
  });

  it('every entry has a one-line reason', () => {
    for (const links of Object.values(DOCS_BLOG_LINKS)) {
      for (const link of links) {
        expect(link.why.trim().length).toBeGreaterThan(0);
        expect(link.why).not.toMatch(/\n/);
        expect(link.why).not.toContain('—');
      }
    }
  });
});
