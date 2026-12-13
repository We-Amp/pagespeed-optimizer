// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The tool pages under /ai-readability/: one focused check each, running the
// same scan as the checker and showing that check's findings first. This list
// feeds the links from the checker and the hub, and the structured data of
// each tool page. Each page owns the "checker / test" query in its title;
// the matching "how to" query belongs to the post or docs page it links to.

import type { Tool } from '../lib/scan/lens';
import { ORGANIZATION_REF } from './organization';

export interface ToolEntry {
  tool: Tool;
  path: string;
  /** The tool's name, as a link text and the WebApplication name. */
  name: string;
  /** The short name used in the "Also check" row. */
  short: string;
  /** One line for a list of the tools. */
  blurb: string;
  /** The bookmarklet's link text: the bookmark's name. */
  bookmark: string;
}

export const AI_READABILITY_TOOLS: readonly ToolEntry[] = [
  {
    tool: 'robots-txt',
    short: 'robots.txt',
    path: '/ai-readability/robots-txt/',
    name: 'robots.txt checker for AI crawlers',
    blurb: 'which AI crawlers the robots.txt of a site lets fetch its home page.',
    bookmark: 'Check robots.txt for AI crawlers',
  },
  {
    tool: 'llms-txt',
    short: 'llms.txt',
    path: '/ai-readability/llms-txt/',
    name: 'llms.txt checker',
    blurb: 'whether a site answers at /llms.txt.',
    bookmark: 'Check llms.txt',
  },
  {
    tool: 'json-ld',
    short: 'JSON-LD',
    path: '/ai-readability/json-ld/',
    name: 'JSON-LD checker for AI',
    blurb: 'which JSON-LD types are in the HTML and which appear only after JavaScript.',
    bookmark: 'Check JSON-LD',
  },
  {
    tool: 'markdown-negotiation',
    short: 'Markdown',
    path: '/ai-readability/markdown-negotiation/',
    name: 'Markdown for AI agents checker',
    blurb: 'whether a page returns Markdown when asked with Accept: text/markdown.',
    bookmark: 'Check Markdown for agents',
  },
];

export const toolEntry = (tool: Tool): ToolEntry =>
  AI_READABILITY_TOOLS.find((t) => t.tool === tool)!;

export interface FaqEntry {
  q: string;
  a: string;
}

/** WebApplication and FAQPage nodes for a tool page; the layout adds BreadcrumbList. */
export function toolJsonLd(
  tool: Tool,
  description: string,
  featureList: string[],
  faq: FaqEntry[],
): Record<string, unknown>[] {
  const entry = toolEntry(tool);
  return [
    {
      '@context': 'https://schema.org',
      '@type': 'WebApplication',
      name: entry.name,
      applicationCategory: 'UtilitiesApplication',
      operatingSystem: 'Any',
      url: `https://modpagespeed.com${entry.path}`,
      offers: { '@type': 'Offer', price: '0', priceCurrency: 'EUR' },
      description,
      publisher: ORGANIZATION_REF,
      isPartOf: {
        '@type': 'WebApplication',
        name: 'AI Readability Checker',
        url: 'https://modpagespeed.com/ai-readability/',
      },
      featureList,
    },
    {
      '@context': 'https://schema.org',
      '@type': 'FAQPage',
      mainEntity: faq.map((entry) => ({
        '@type': 'Question',
        name: entry.q,
        acceptedAnswer: { '@type': 'Answer', text: entry.a },
      })),
    },
  ];
}
