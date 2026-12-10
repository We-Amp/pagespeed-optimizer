// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Blog tags: every tag a published post carries has a static page at
// /blog/tag/<tag>/ listing the posts with that tag, so the tags on a post are
// real links and the topic chips on /blog/ work without JavaScript.

/** The topics shown as chips on the blog index, in display order. */
export const BLOG_TOPICS: ReadonlyArray<{ tag: string; label: string }> = [
  { tag: 'core-web-vitals', label: 'Core Web Vitals' },
  { tag: 'nginx', label: 'nginx' },
  { tag: 'caching', label: 'Caching' },
  { tag: 'image-optimization', label: 'Image optimization' },
  { tag: 'architecture', label: 'Architecture' },
  { tag: 'security', label: 'Security' },
  { tag: 'ai-agents', label: 'AI agents' },
  { tag: 'wordpress', label: 'WordPress' },
  { tag: 'aspnet-core', label: 'ASP.NET Core' },
];

/** The readable name of a tag: the topic label, or the tag itself. */
export function blogTagLabel(tag: string): string {
  return BLOG_TOPICS.find((t) => t.tag === tag)?.label ?? tag;
}

/** The URL of a tag's page. */
export function blogTagHref(tag: string): string {
  return `/blog/tag/${encodeURIComponent(tag)}/`;
}

/** Every tag used by the given posts, with its post count. */
export function blogTagCounts(posts: ReadonlyArray<{ data: { tags: string[] } }>) {
  const counts = new Map<string, number>();
  for (const post of posts) {
    for (const tag of new Set(post.data.tags)) counts.set(tag, (counts.get(tag) ?? 0) + 1);
  }
  return counts;
}
