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
//   llms-txt              report.access.llmsTxt (did /llms.txt answer with a 2xx
//                         and a non-empty body), report.agentSignals.markdown and .link
//   json-ld               report.seoDefects.jsonLd (the HTML as served, without
//                         JavaScript, against the page after one browser load:
//                         blocks, @type values, blocks that do not parse),
//                         report.signals (the other tags, after JavaScript) and
//                         the two metadata categories of the grade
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
    'It checks that /llms.txt answers with a success status and is not empty. It does not read or validate what the file says, and a site that answers every address with a page counts as having one.',
  'json-ld':
    'It compares the HTML as served, before any script runs, with the page after one browser load, and counts JSON-LD blocks that do not parse. It does not check the data against schema.org rules or against the text on the page.',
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
        label: 'AI training crawlers blocked',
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
        ? 'This site answers at /llms.txt with a success status. What the file says is not checked.'
        : found === false
          ? 'This site has no /llms.txt: the address did not answer with a success status, or the answer was empty.'
          : 'The scan did not check /llms.txt.',
    rows: [
      {
        label: '/llms.txt',
        value: yesNo(
          found,
          'answered with a success status; content not checked',
          'not found (an empty answer counts as none)',
        ),
        state: found === true || found === false ? 'info' : 'unknown',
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

const typeList = (types: string[]): string => {
  const more = types.length > MAX_TYPES ? ` and ${types.length - MAX_TYPES} more` : '';
  return `${types.slice(0, MAX_TYPES).join(', ')}${more}`;
};
const plural = (n: number, one: string, many: string) => `${n} ${n === 1 ? one : many}`;
const num = (v: unknown): number => (typeof v === 'number' && v > 0 ? v : 0);

interface JsonLdSide {
  blocks: number;
  invalid: number;
  types: string[];
}
const side = (v: unknown): JsonLdSide => {
  const o = (v && typeof v === 'object' ? v : {}) as Record<string, unknown>;
  return { blocks: num(o.blocks), invalid: num(o.invalid), types: names(o.types) };
};

function jsonLdLens(r: Report): Omit<LensModel, 'tool' | 'heading' | 'limits' | 'crawlers'> {
  const s = r.signals && typeof r.signals === 'object' ? r.signals : null;
  const sd = r.seoDefects;
  const compared = sd?.status === 'ok' && sd.staticCompared === true && sd.jsonLd;
  const rows: LensRow[] = [];
  let summary: string;

  if (compared) {
    const st = side(sd.jsonLd.static);
    const rd = side(sd.jsonLd.rendered);
    const renderOnly = names(sd.jsonLd.renderOnlyTypes);
    const defects = names(sd.defects);
    const jsOnly = defects.includes('jsonld-js-only');
    const invalid = Math.max(st.invalid, rd.invalid);
    rows.push({
      label: 'JSON-LD in the HTML (no JavaScript)',
      value: st.blocks
        ? st.types.length
          ? typeList(st.types)
          : plural(st.blocks, 'block, no @type', 'blocks, no @type')
        : 'none',
      state: st.blocks && st.invalid < st.blocks ? 'good' : 'attention',
    });
    const afterJs = renderOnly.length
      ? typeList(renderOnly)
      : jsOnly
        ? plural(rd.blocks, 'block', 'blocks')
        : 'none';
    rows.push({
      label: 'JSON-LD only after JavaScript',
      value: afterJs,
      state: jsOnly ? 'attention' : 'good',
    });
    rows.push({
      label: 'JSON-LD blocks that do not parse',
      value: String(invalid),
      state: invalid ? 'attention' : 'good',
    });
    const parts: string[] = [];
    if (st.blocks && !jsOnly) {
      parts.push(
        st.types.length
          ? `The HTML carries JSON-LD with ${plural(st.types.length, 'type', 'types')} before any script runs.`
          : 'The HTML carries JSON-LD before any script runs, without a type the scan could read.',
      );
    } else if (st.blocks && jsOnly) {
      parts.push(
        renderOnly.length
          ? `The HTML carries JSON-LD, but ${plural(renderOnly.length, 'type appears', 'types appear')} only after JavaScript runs.`
          : 'The HTML carries JSON-LD, but more of it appears only after JavaScript runs.',
      );
    } else if (rd.blocks) {
      parts.push(
        'The JSON-LD appears only after JavaScript runs: a crawler that does not run scripts sees none.',
      );
    } else {
      parts.push('The page carries no JSON-LD, with or without JavaScript.');
    }
    if (invalid) parts.push(`${plural(invalid, 'block does', 'blocks do')} not parse.`);
    summary = parts.join(' ');
  } else {
    // No comparison with the served HTML (the scan could not use it, or an
    // older scanner): report what the page carries after JavaScript and say so.
    const types = s ? names(s.jsonLdTypes) : [];
    rows.push({
      label: 'JSON-LD after JavaScript',
      value: s?.hasJsonLd === true ? (types.length ? typeList(types) : 'found, no @type') : 'none',
      state: s ? (s.hasJsonLd === true ? 'info' : 'attention') : 'unknown',
    });
    rows.push({
      label: 'JSON-LD in the HTML (no JavaScript)',
      value: 'not compared',
      state: 'unknown',
    });
    summary = s
      ? 'The scan could not compare the page with the HTML as served, so it cannot say whether the JSON-LD is there before JavaScript runs.'
      : 'The scan returned no structured data reading.';
  }

  if (s) {
    for (const [key, label] of FLAGS) {
      rows.push({ label, value: yesNo(s[key], 'found', 'none'), state: stateOf(s[key], true) });
    }
  }
  for (const name of ['Structured data', 'Citation readiness']) {
    const c = r.categories?.[name];
    if (c && typeof c.score === 'number' && typeof c.max === 'number') {
      rows.push({ label: `${name} (grade)`, value: `${c.score}/${c.max}`, state: 'info' });
    }
  }
  return { summary, rows };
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
