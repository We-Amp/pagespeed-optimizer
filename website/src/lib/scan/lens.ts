// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Pure formatting for the tool lens: the box a tool page shows above the
// tiles, with the findings of one check from the same scan the checker runs.
// No DOM here. Every row reads a field the scan already returns; nothing is
// inferred that the scan did not measure:
//
//   robots-txt            report.access.crawlerRules (the RFC 9309 reading of
//                         robots.txt for "/") and report.agentSignals.contentSignals
//   llms-txt              report.access.llmsTxt (did /llms.txt answer with a 2xx),
//                         report.agentSignals.markdown and .link
//   json-ld               report.signals (read from the page after JavaScript
//                         runs) and the two metadata categories of the grade
//   markdown-negotiation  report.agentSignals.markdown and .link (one GET with
//                         Accept: text/markdown, headers only)

import { crawlerRulesLine } from './airead';

export const TOOLS = ['robots-txt', 'llms-txt', 'json-ld', 'markdown-negotiation'] as const;
export type Tool = (typeof TOOLS)[number];

export const isTool = (v: unknown): v is Tool =>
  typeof v === 'string' && (TOOLS as readonly string[]).includes(v);

export type RowState = 'good' | 'attention' | 'info' | 'unknown';

export interface LensRow {
  label: string;
  value: string;
  state: RowState;
}

export interface CrawlerEntry {
  name: string;
  group: 'training' | 'answer';
  blocked: boolean;
}

export interface LensModel {
  tool: Tool;
  heading: string;
  /** One sentence that sums up the finding. */
  summary: string;
  rows: LensRow[];
  /** robots-txt only: every crawler the scan read rules for. */
  crawlers: CrawlerEntry[];
  /** What this check does not measure. */
  limits: string;
}

// eslint-disable-next-line @typescript-eslint/no-explicit-any
type Report = Record<string, any>;

export const HEADINGS: Record<Tool, string> = {
  'robots-txt': 'AI crawlers in robots.txt',
  'llms-txt': 'llms.txt',
  'json-ld': 'Structured data',
  'markdown-negotiation': 'Markdown on request',
};

export const LIMITS: Record<Tool, string> = {
  'robots-txt':
    'It reads the rules in /robots.txt for the home page (/) only. It does not test whether a crawler obeys them, and some fetchers that act for a person state that they may not.',
  'llms-txt':
    'It checks that /llms.txt answers with a success status. It does not read or validate what the file says, and a site that answers every address with a page counts as having one.',
  'json-ld':
    'It reads the page after JavaScript runs. It lists what is there; it does not check the data against schema.org rules or against the text on the page, and a JSON-LD block that does not parse still counts as present.',
  'markdown-negotiation':
    'It requests this one page once with Accept: text/markdown and reads only the response headers, not the Markdown itself.',
};

const names = (v: unknown): string[] =>
  Array.isArray(v) ? v.filter((x): x is string => typeof x === 'string') : [];
const yesNo = (v: unknown, yes: string, no: string, unknown = 'not checked'): string =>
  v === true ? yes : v === false ? no : unknown;
const stateOf = (v: unknown, goodWhen: boolean): RowState =>
  v === true || v === false ? (v === goodWhen ? 'good' : 'attention') : 'unknown';

function robotsLens(r: Report): Omit<LensModel, 'tool' | 'heading' | 'limits'> {
  const cr = r.access?.crawlerRules;
  const rows: LensRow[] = [];
  const crawlers: CrawlerEntry[] = [];
  const line = crawlerRulesLine(r);
  if (cr && typeof cr === 'object' && cr.parsed === true) {
    for (const group of ['training', 'answer'] as const) {
      for (const name of names(cr[group]?.blocked)) crawlers.push({ name, group, blocked: true });
      for (const name of names(cr[group]?.allowed)) crawlers.push({ name, group, blocked: false });
    }
    crawlers.sort((a, b) =>
      a.group === b.group ? a.name.localeCompare(b.name) : a.group === 'training' ? -1 : 1,
    );
    const count = (group: 'training' | 'answer') => {
      const blocked = names(cr[group]?.blocked).length;
      const total = blocked + names(cr[group]?.allowed).length;
      return { blocked, total };
    };
    const t = count('training');
    const a = count('answer');
    rows.push(
      {
        label: 'Training crawlers blocked',
        value: `${t.blocked} of ${t.total}`,
        state: t.blocked ? 'attention' : 'good',
      },
      {
        label: 'Search and user-triggered crawlers blocked',
        value: `${a.blocked} of ${a.total}`,
        state: a.blocked ? 'attention' : 'good',
      },
      {
        label: 'Rule for every other crawler (*)',
        value: cr.wildcardBlocksAll === true ? 'blocks the home page' : 'does not block it',
        state: cr.wildcardBlocksAll === true ? 'attention' : 'info',
      },
    );
    const maps = Array.isArray(cr.sitemaps) ? cr.sitemaps.length : 0;
    rows.push({
      label: 'Sitemap lines',
      value: maps ? String(maps) : 'none',
      state: 'info',
    });
  } else {
    rows.push({
      label: 'robots.txt',
      value:
        r.access?.robotsFound === true
          ? 'found'
          : r.access?.robotsFound === false
            ? 'not found'
            : 'not checked',
      state: 'info',
    });
  }
  const cs = r.agentSignals?.contentSignals;
  if (cs && cs.robotsFetched === true) {
    const signals = Object.entries(cs.signals ?? {})
      .filter(([, v]) => v === 'yes' || v === 'no')
      .map(([k, v]) => `${k}=${v}`);
    rows.push({
      label: 'Content-Signal',
      value: cs.present === true ? signals.join(', ') || 'present, no known signal' : 'none',
      state: 'info',
    });
  }
  const verdict = r.categories?.['Crawler access']?.verdict;
  return {
    summary:
      line || (typeof verdict === 'string' ? verdict : 'The scan returned no robots.txt reading.'),
    rows,
    crawlers,
  };
}

function markdownRows(r: Report): LensRow[] {
  const as = r.agentSignals;
  const md = as?.status === 'ok' && as.markdown?.probed === true ? as.markdown : null;
  return [
    {
      label: 'Markdown on request (Accept: text/markdown)',
      value: md
        ? yesNo(md.negotiated, 'returned Markdown', 'returned something else')
        : 'not checked',
      state: md ? stateOf(md.negotiated, true) : 'unknown',
    },
    {
      label: 'Markdown alternate in the Link header',
      value: as?.link ? yesNo(as.link.markdownAlternate, 'advertised', 'none') : 'not checked',
      state: 'info',
    },
  ];
}

function llmsLens(r: Report): Omit<LensModel, 'tool' | 'heading' | 'limits' | 'crawlers'> {
  const found = r.access?.llmsTxt;
  return {
    summary:
      found === true
        ? 'This site answers at /llms.txt.'
        : found === false
          ? 'This site has no /llms.txt: the address did not answer with a success status.'
          : 'The scan did not check /llms.txt.',
    rows: [
      {
        label: '/llms.txt',
        value: yesNo(found, 'answers', 'not found'),
        state: found === true ? 'good' : found === false ? 'info' : 'unknown',
      },
      ...markdownRows(r),
    ],
  };
}

const FLAGS: [key: string, label: string][] = [
  ['hasOG', 'Open Graph tags'],
  ['canonical', 'Canonical link'],
  ['metaDescription', 'Meta description'],
  ['author', 'Author'],
  ['published', 'Publication date'],
  ['modified', 'Modification date'],
];
const MAX_TYPES = 10;

function jsonLdLens(r: Report): Omit<LensModel, 'tool' | 'heading' | 'limits' | 'crawlers'> {
  const s = r.signals;
  if (!s || typeof s !== 'object') {
    return { summary: 'The scan returned no structured data reading.', rows: [] };
  }
  const types = names(s.jsonLdTypes);
  const shown = types.slice(0, MAX_TYPES).join(', ');
  const more = types.length > MAX_TYPES ? ` and ${types.length - MAX_TYPES} more` : '';
  const rows: LensRow[] = [
    {
      label: 'JSON-LD',
      value: s.hasJsonLd === true ? (types.length ? `${shown}${more}` : 'found, no @type') : 'none',
      state: s.hasJsonLd === true ? 'good' : 'attention',
    },
    ...FLAGS.map(([key, label]) => ({
      label,
      value: yesNo(s[key], 'found', 'none'),
      state: stateOf(s[key], true),
    })),
  ];
  for (const name of ['Structured data', 'Citation readiness']) {
    const c = r.categories?.[name];
    if (c && typeof c.score === 'number' && typeof c.max === 'number') {
      rows.push({ label: `${name} (grade)`, value: `${c.score}/${c.max}`, state: 'info' });
    }
  }
  const count = types.length;
  return {
    summary:
      s.hasJsonLd === true
        ? count
          ? `The page carries JSON-LD with ${count === 1 ? '1 type' : `${count} types`}.`
          : 'The page carries JSON-LD without a type the scan could read.'
        : 'The page carries no JSON-LD.',
    rows,
  };
}

function markdownLens(r: Report): Omit<LensModel, 'tool' | 'heading' | 'limits' | 'crawlers'> {
  const as = r.agentSignals;
  const md = as?.status === 'ok' && as.markdown?.probed === true ? as.markdown : null;
  if (!md) {
    return {
      summary: 'The Markdown request did not complete, so there is no reading for this page.',
      rows: markdownRows(r),
    };
  }
  const rows = markdownRows(r);
  rows.push(
    {
      label: 'Status of the answer',
      value: Number.isInteger(md.httpStatus) ? String(md.httpStatus) : 'unknown',
      state: 'info',
    },
    {
      label: 'Content-Type of the answer',
      value: typeof md.contentType === 'string' && md.contentType ? md.contentType : 'none',
      state: 'info',
    },
    {
      label: 'Vary: Accept',
      value: yesNo(md.varyAccept, 'yes', 'no', 'no Vary header'),
      state: md.negotiated === true ? stateOf(md.varyAccept, true) : 'info',
    },
  );
  if (Number.isSafeInteger(md.xMarkdownTokens)) {
    rows.push({ label: 'x-markdown-tokens', value: String(md.xMarkdownTokens), state: 'info' });
  }
  return {
    summary:
      md.negotiated === true
        ? md.varyAccept === true
          ? 'This page returns Markdown when asked for it, and says so in Vary: Accept.'
          : 'This page returns Markdown when asked for it, but the answer does not carry Vary: Accept, so a shared cache can mix the two versions.'
        : 'This page did not return Markdown when asked for it (Accept: text/markdown).',
    rows,
  };
}

/** The lens for one tool, from a scan report. */
export function lensModel(tool: Tool, report: Report): LensModel {
  const base = { tool, heading: HEADINGS[tool], limits: LIMITS[tool], crawlers: [] };
  switch (tool) {
    case 'robots-txt':
      return { ...base, ...robotsLens(report) };
    case 'llms-txt':
      return { ...base, ...llmsLens(report) };
    case 'json-ld':
      return { ...base, ...jsonLdLens(report) };
    case 'markdown-negotiation':
      return { ...base, ...markdownLens(report) };
  }
}
