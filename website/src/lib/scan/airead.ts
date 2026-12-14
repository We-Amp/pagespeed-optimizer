// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Pure formatting for the AI readability panel: the verdict line, the grade,
// the five category rows (the arithmetic and wording are approved; change them
// on purpose), the token line, the raw-HTML Markdown, the robots.txt line and
// the "Also found" sentences. The row sentences are the site's own, built from
// the numbers in the report; the scanner's verdict strings are not shown,
// except on the crawler row of an older result. No DOM here.

import {
  agentPassCtaApplies,
  complianceFixCtaApplies,
  markdownOriginCtaApplies,
  tollboothCtaApplies,
} from './demand.mjs';
import { serverOffersApply } from './fit';
import { plural } from './plural';

interface Category {
  /** Null when the scan did not measure the category (see NOT_MEASURED_FLAG). */
  score: number | null;
  /** False when the scan did not measure the category (newer reports). */
  measured?: boolean;
  max: number;
  flag?: string;
  verdict?: string;
  detail?: any; // eslint-disable-line @typescript-eslint/no-explicit-any
}
interface Report {
  url?: string;
  grade?: string | null;
  score?: number | null;
  categories?: Record<string, Category>;
  diff?: {
    staticCleanTokens?: number;
    renderedCleanTokens?: number;
    staticMarkdown?: string;
  };
  agentVerifiability?: any; // eslint-disable-line @typescript-eslint/no-explicit-any
  signedAgentVerification?: any; // eslint-disable-line @typescript-eslint/no-explicit-any
  accessibility?: any; // eslint-disable-line @typescript-eslint/no-explicit-any
  agentSignals?: any; // eslint-disable-line @typescript-eslint/no-explicit-any
  access?: any; // eslint-disable-line @typescript-eslint/no-explicit-any
  platform?: unknown;
  metrics?: any; // eslint-disable-line @typescript-eslint/no-explicit-any
  signals?: any; // eslint-disable-line @typescript-eslint/no-explicit-any
  renderError?: unknown;
  render?: unknown;
  renderGap?: unknown;
  warnings?: unknown;
  [lens: string]: unknown;
}

// The report fields the newer scanner adds, read in one place so a rename in
// the scanner is a change here only:
//   report.render = { status: 'ok' | 'blocked' | 'failed', reliable, blockedBy, reason }
//   a category the scan did not measure: { score: null, measured: false, flag: 'not-measured' }
//   report.access.crawlerRules.summary: one display sentence for the robots.txt reading
/** The flag on a category the scan left out of the score. */
export const NOT_MEASURED_FLAG = 'not-measured';
/** The longest render reason shown; a longer one is cut. */
export const MAX_RENDER_REASON = 120;

interface RenderReading {
  reliable: boolean;
  reason: string;
}

/** The newer report's render reading, or null when the report has none (an older result). */
function renderReading(r: Report): RenderReading | null {
  const rn = r.render as { reliable?: unknown; reason?: unknown } | null | undefined;
  if (!rn || typeof rn !== 'object' || typeof rn.reliable !== 'boolean') return null;
  return { reliable: rn.reliable, reason: typeof rn.reason === 'string' ? rn.reason : '' };
}

/**
 * Why the scan doubts its render, as one short phrase from the report, or an
 * empty string. Plain text: the caller puts it in textContent.
 */
export function renderReason(r: Report | null | undefined): string {
  if (!r || typeof r !== 'object') return '';
  const rn = renderReading(r);
  if (!rn || rn.reliable) return '';
  return cutText(rn.reason, MAX_RENDER_REASON);
}

/**
 * Whether the result carries no grade: the scan could not render the page
 * reliably and so gave no letter and no score. Its rows are still shown.
 */
export function isUngraded(r: Report | null | undefined): boolean {
  if (!r || typeof r !== 'object') return false;
  const graded = typeof r.grade === 'string' && r.grade !== '' && typeof r.score === 'number';
  return !graded && renderReading(r)?.reliable === false;
}

/** In place of the score line on a result without a grade. */
export const UNGRADED_LINE =
  'No grade: without a reliable render there is nothing to compare the raw HTML against.';

/** Whether a category has a score the panel can show. */
const measured = (c: Category): c is Category & { score: number } =>
  c.measured !== false &&
  c.flag !== NOT_MEASURED_FLAG &&
  typeof c.score === 'number' &&
  Number.isFinite(c.score) &&
  typeof c.max === 'number' &&
  c.max > 0;

/** How a category row reads at a glance: never colour alone, always a word. */
export type RowState = 'pass' | 'attention' | 'fail' | 'not-measured';
export const ROW_STATE: Record<RowState, { icon: string; word: string; badge: string }> = {
  pass: { icon: '✓', word: 'Pass', badge: 'badge-success' },
  attention: { icon: '!', word: 'Attention', badge: 'badge-accent' },
  fail: { icon: '✕', word: 'Fail', badge: 'badge-accent' },
  'not-measured': { icon: '–', word: 'Not measured', badge: 'badge-neutral' },
};

/**
 * The name a visitor sees for each category. The scanner's names stay the
 * keys (the data-scan-cat attribute and the next-step targets use them).
 */
export const CATEGORY_LABEL: Record<string, string> = {
  'Content fidelity': 'Text in the raw HTML',
  'Token efficiency': 'Markup around the text',
  'Structured data': 'Metadata for machines',
  'Crawler access': 'Crawler access',
  'Citation readiness': 'Source details',
};

export interface CategoryRow {
  /** The scanner's category name: the key, never shown. */
  name: string;
  /** The name shown. */
  label: string;
  /** Pass, attention, fail or not measured. */
  state: RowState;
  /** Null when the row was not measured. */
  score: number | null;
  max: number;
  /** Bar width in percent; null when the row was not measured (no bar is drawn). */
  pct: number | null;
  /** The flag chip text, or an empty string. */
  flag: string;
  verdict: string;
  /** A factual line under the verdict; empty when there is none or it replaced the verdict. */
  note: string;
  /** True when the verdict is the scan's reading of robots.txt. */
  fromRules: boolean;
}

export interface AireadModel {
  /** Null when the result is not graded (see isUngraded). */
  grade: string | null;
  score: number | null;
  /** The tile word for the result, from the gate; see GATE_WORD. */
  word: string;
  /** One sentence that answers the page's question; shown above the score. */
  verdict: string;
  /** The score as supporting detail, or why there is none. */
  scoreLine: string;
  /** Why the scan doubts its render, from the report; empty when it does not. */
  renderReason: string;
  url: string;
  categories: CategoryRow[];
  tokenLine: string;
  rawMarkdown: string;
  /** The accessibility findings, or null when there are none to list. */
  accessibility: AccessibilityFindings | null;
  alsoFound: {
    wedge: 'tollbooth' | 'agentpass' | 'compliancefix' | 'markdown-origin';
    text: string;
    link?: { label: string; href: string };
  }[];
  /** Ungraded warnings from the scan: shown under "Also checked, not graded", never part of the grade. */
  warnings: UngradedWarning[];
}

export interface UngradedWarning {
  id: 'csr-gap' | 'search-crawlers-blocked';
  /** The short name of the finding. */
  label: string;
  /** One or two sentences. */
  text: string;
}

/**
 * The one word set for an AI readability result, used on the tile and in the
 * panel. The word comes from the two things the page is about (how much text
 * is in the raw HTML, and whether robots.txt lets the crawlers in), not from
 * the letter.
 */
export type AireadGate = 'unreliable' | 'thin' | 'hidden' | 'partly' | 'blocked' | 'readable';
export const GATE_WORD: Record<AireadGate, string> = {
  unreliable: 'Unclear',
  thin: 'Not readable',
  hidden: 'Mostly hidden',
  partly: 'Partly readable',
  blocked: 'Readable, blocked',
  readable: 'Readable',
};
/** The word for a result that carries no content reading (an older or partial result). */
export const GRADE_WORD: Record<string, string> = {
  A: 'Readable',
  B: 'Mostly readable',
  C: 'Partly readable',
  D: 'Mostly hidden',
  F: 'Not readable',
};

/** Under this share of the rendered text in the raw HTML the text counts as mostly hidden. */
const HIDDEN = 0.4;
/** From this share the text counts as being in the raw HTML. */
const IN_HTML = 0.9;
/** Under this share the raw HTML is called nearly empty. */
const NEARLY_EMPTY = 0.15;

const CONTENT = 'Content fidelity';
const TOKENS = 'Token efficiency';
const STRUCTURED = 'Structured data';
const CITATION = 'Citation readiness';
const RISK_LENS_KEYS = ['preConsentLeak', 'scriptInventory', 'seoDefects', 'responseExposure'];

/**
 * Whether the scan doubts its own browser render: a risk lens says the render
 * was blocked (a bot wall or a challenge page), or the render failed. Every
 * reading that compares the raw HTML with the render is then suspect. Keyed on
 * the fields a report carries today; a dedicated report field can replace the
 * body of this one function.
 */
export function isRenderUnreliable(r: Report | null | undefined): boolean {
  if (!r || typeof r !== 'object') return false;
  // A newer report says so itself; an older or cached one is read from its lenses.
  const rn = renderReading(r);
  if (rn) return !rn.reliable;
  if (typeof r.renderError === 'string' && r.renderError.trim() !== '') return true;
  return RISK_LENS_KEYS.some((k) => (r[k] as { status?: unknown } | null)?.status === 'blocked');
}

const num = (v: unknown): number | null => (typeof v === 'number' && Number.isFinite(v) ? v : null);

/**
 * How much of the rendered page's text the raw HTML holds, 0 to 1, or null
 * when the result does not say. From the text lengths when present, else from
 * the content score.
 */
export function contentShare(r: Report): number | null {
  const c = r.categories?.[CONTENT];
  // Not measured: no share is stated, whatever else the result holds.
  if (c && !measured(c)) return null;
  const d = c?.detail ?? {};
  const m = r.metrics ?? {};
  const fid = num(d.fidelity);
  if (fid !== null) return Math.max(0, Math.min(1, fid));
  const st = num(d.staticTextLen) ?? num(m.staticTextLen);
  const rt = num(d.renderedTextLen) ?? num(m.renderedTextLen);
  if (st !== null && rt !== null && rt > 0) return Math.max(0, Math.min(1, st / rt));
  if (c && typeof c.score === 'number' && typeof c.max === 'number' && c.max > 0) {
    return Math.max(0, Math.min(1, c.score / c.max));
  }
  return null;
}

const pctOf = (share: number) => Math.round(share * 100);

interface CrawlerCounts {
  /** True when robots.txt blocks every crawler without a rule of its own. */
  wildcard: boolean;
  trainingBlocked: string[];
  trainingTotal: number;
  answerBlocked: string[];
  answerTotal: number;
  /** From an older result: the crawlers robots.txt blocks, not split by group. */
  legacyBlocked: string[] | null;
}

function crawlerCounts(r: Report): CrawlerCounts | null {
  const cr = r.access?.crawlerRules;
  if (cr && typeof cr === 'object') {
    if (cr.parsed !== true) return null;
    const tb = names(cr.training?.blocked);
    const ab = names(cr.answer?.blocked);
    return {
      wildcard: cr.wildcardBlocksAll === true,
      trainingBlocked: tb,
      trainingTotal: tb.length + names(cr.training?.allowed).length,
      answerBlocked: ab,
      answerTotal: ab.length + names(cr.answer?.allowed).length,
      legacyBlocked: null,
    };
  }
  const legacy = r.access?.aiBotsBlocked ?? r.categories?.[CRAWLER_CATEGORY]?.detail?.aiBotsBlocked;
  if (!Array.isArray(legacy)) return null;
  return {
    wildcard: false,
    trainingBlocked: [],
    trainingTotal: 0,
    answerBlocked: [],
    answerTotal: 0,
    legacyBlocked: names(legacy),
  };
}

/** Which of the six verdicts applies, or null when the result has no content reading. */
export function aireadGate(r: Report | null | undefined): AireadGate | null {
  if (!r || typeof r !== 'object') return null;
  if (isRenderUnreliable(r)) return 'unreliable';
  const c = r.categories?.[CONTENT];
  if (c?.flag === 'thin') return 'thin';
  const share = contentShare(r);
  if (share === null) return null;
  if (c?.flag === 'csr-gap' || share < HIDDEN) return 'hidden';
  if (share < IN_HTML) return 'partly';
  const cc = crawlerCounts(r);
  if (cc && (cc.wildcard || cc.answerBlocked.length > 0 || (cc.legacyBlocked?.length ?? 0) > 0)) {
    return 'blocked';
  }
  return 'readable';
}

/** The verdict line: one sentence that answers the page's question. */
export function verdictLine(r: Report): string {
  const gate = aireadGate(r);
  const share = contentShare(r);
  const pct = share === null ? 0 : pctOf(share);
  switch (gate) {
    case 'unreliable': {
      // A newer report leaves the text row out of the score instead of grading a block page.
      const c = r.categories?.[CONTENT];
      if (c && !measured(c)) {
        return 'We could not render this page reliably, so how much of its text needs JavaScript was not measured. Check that the page is public and does not block automated visitors, then check it again.';
      }
      return 'We could not render this page reliably. The rows below may describe a block page, not the real one.';
    }
    case 'thin':
      return 'We could read almost nothing on this page, even after running JavaScript. It may block automated visitors or need a login.';
    case 'hidden':
      return `A crawler that skips JavaScript gets about ${pct}% of this page’s text.`;
    case 'partly':
      return `About ${pct}% of this page’s text is in the raw HTML. The rest appears only after JavaScript runs.`;
    case 'blocked': {
      const cc = crawlerCounts(r)!;
      if (cc.wildcard) {
        return 'The text is in the raw HTML, but robots.txt blocks every crawler that has no rule of its own from the home page.';
      }
      if (cc.legacyBlocked) {
        return `The text is in the raw HTML, but robots.txt blocks ${cc.legacyBlocked.length} of the AI crawlers we check from the home page.`;
      }
      return `The text is in the raw HTML, but robots.txt keeps ${cc.answerBlocked.length} of the ${cc.answerTotal} ${SEARCH_GROUP}${cc.answerTotal === 1 ? '' : 's'} out of the home page, among them ${cc.answerBlocked[0]}.`;
    }
    case 'readable': {
      const cc = crawlerCounts(r);
      if (!cc || cc.legacyBlocked) return 'The text of this page is in the raw HTML.';
      const total = cc.trainingTotal + cc.answerTotal;
      if (cc.trainingBlocked.length > 0) {
        const blocks = `The text is in the raw HTML. For the home page, robots.txt blocks ${plural(cc.trainingBlocked.length, TRAINING_GROUP)}`;
        return cc.answerTotal > 0
          ? `${blocks} and lets all ${cc.answerTotal} ${SEARCH_GROUP}${cc.answerTotal === 1 ? '' : 's'} in.`
          : `${blocks}.`;
      }
      return `The text of this page is in the raw HTML, and robots.txt lets all ${total} AI crawlers we check fetch the home page.`;
    }
    default:
      return '';
  }
}

/** The score as supporting detail under the verdict line. */
export function scoreLine(grade: string, score: number): string {
  return `Score ${score} of 100 · grade ${grade}. The score also counts metadata and page size.`;
}

/** The sentence on a row the scan did not measure. */
export const NOT_MEASURED_TEXT =
  'Not measured: the page could not be rendered reliably, so this is left out of the score.';
export const NOT_MEASURED_OTHER = 'Not measured in this check.';

const fmt = (n: number) => Math.round(n).toLocaleString('en-US');

function contentSentence(r: Report, c: Category): string {
  if (c.flag === 'thin') {
    return 'Almost no text, even after rendering. The page may block automated visitors, need a login, or be mostly images.';
  }
  const share = contentShare(r);
  if (share === null) return '';
  const caveat = isRenderUnreliable(r)
    ? ' The render looked like a block page, so this comparison may be wrong.'
    : '';
  if (share >= 0.995) {
    return (
      'All of this page’s text is in the HTML the server sends. A crawler does not need to run JavaScript to read it.' +
      caveat
    );
  }
  const held = `The raw HTML holds about ${pctOf(share)}% as much text as the rendered page.`;
  if (caveat) return held + caveat;
  if (share < NEARLY_EMPTY)
    return `${held} A crawler that skips JavaScript gets a nearly empty page.`;
  if (share < HIDDEN) return `${held} A crawler that skips JavaScript misses most of it.`;
  return `${held} The rest appears only after JavaScript runs.`;
}

function tokenSentence(r: Report, c: Category): string {
  const d = c.detail ?? {};
  const m = r.metrics ?? {};
  const raw = num(d.rawHtmlTokens) ?? num(m.rawHtmlTokens);
  const clean = num(d.cleanTokens) ?? num(m.cleanTokens);
  const x = num(d.bloatX) ?? (raw !== null && clean ? raw / clean : null);
  if (x === null) return '';
  const per = `About ${fmt(x)} ${x >= 1.5 ? 'tokens' : 'token'} of HTML per token of text`;
  // The words follow the score, so a nearly full bar never reads as a failure.
  if (measured(c) && c.score / c.max >= IN_HTML) return `${per}. Little for a fetcher to strip.`;
  return `${per}${raw !== null ? ` (${fmt(raw)} HTML tokens in all)` : ''}. Crawlers strip markup, so this costs fetch size, not answers; very large pages can be cut off.`;
}

function structuredSentence(r: Report): string {
  const s = r.signals;
  if (!s || typeof s !== 'object') return '';
  const types = names(s.jsonLdTypes);
  const found: string[] = [];
  if (s.hasJsonLd === true || types.length > 0) {
    found.push(types.length ? `JSON-LD (${types.join(', ')})` : 'JSON-LD');
  }
  if (s.hasOG === true) found.push('Open Graph tags');
  if (s.canonical === true) found.push('a canonical link');
  if (s.metaDescription === true) found.push('a meta description');
  if (found.length === 0) {
    return 'No JSON-LD, Open Graph tags, canonical link or meta description found.';
  }
  const list = listOf(found);
  if (s.hasJsonLd === true || types.length > 0) {
    return `Found ${list}. Read after JavaScript ran; not validated.`;
  }
  return `Found ${list}. No JSON-LD. Add JSON-LD that says what this page is.`;
}

const ARTICLE = /Article|BlogPosting/i;

function isArticle(r: Report): boolean {
  return names(r.signals?.jsonLdTypes).some((t) => ARTICLE.test(t));
}

/** What the source-details row misses; author and date count on an article only. */
function sourceMissing(r: Report): string[] {
  const s = r.signals;
  if (!s || typeof s !== 'object') return [];
  const missing: string[] = [];
  // A key the result does not carry is unknown, not missing.
  if ('title' in s && !s.title) missing.push('title');
  if (s.canonical === false) missing.push('canonical link');
  if (isArticle(r)) {
    if (s.author === false) missing.push('author name');
    if (s.published === false && s.modified === false) missing.push('date');
  }
  return missing;
}

function sourceSentence(r: Report): string {
  const s = r.signals;
  if (!s || typeof s !== 'object') return '';
  const has: string[] = [];
  if (s.title) has.push('a title');
  if (s.canonical === true) has.push('a canonical link');
  if (s.author === true) has.push('an author');
  if (s.published === true || s.modified === true) has.push('a date');
  const missing = sourceMissing(r);
  const parts: string[] = [];
  if (has.length) parts.push(`Has ${listOf(has)}.`);
  if (missing.includes('canonical link')) {
    parts.push('No canonical link. Add one so a fetcher knows which address is the page’s own.');
  }
  if (missing.includes('title')) parts.push('No title.');
  const art = missing.filter((m) => m === 'author name' || m === 'date');
  if (art.length) {
    parts.push(
      `No ${listOf(art.map((m) => (m === 'author name' ? 'author name' : 'date')))}. On an article, add ${art.length === 1 ? 'it' : 'both'}.`,
    );
  }
  return parts.join(' ');
}

function listOf(items: readonly string[]): string {
  if (items.length <= 1) return items.join('');
  return `${items.slice(0, -1).join(', ')} and ${items[items.length - 1]}`;
}

function rowState(name: string, c: Category, r: Report): RowState {
  if (!measured(c)) return 'not-measured';
  const share = c.score / c.max;
  if (name === CONTENT) {
    if (c.flag === 'thin') return 'fail';
    if (isRenderUnreliable(r)) return 'attention';
    const g = contentShare(r) ?? share;
    return g >= IN_HTML ? 'pass' : g >= HIDDEN && c.flag !== 'csr-gap' ? 'attention' : 'fail';
  }
  if (name === CRAWLER_CATEGORY) {
    const cc = crawlerCounts(r);
    if (cc) {
      if (cc.wildcard || cc.answerBlocked.length > 0) return 'fail';
      if (cc.legacyBlocked) return cc.legacyBlocked.length > 0 ? 'fail' : 'pass';
      return cc.trainingBlocked.length > 0 ? 'attention' : 'pass';
    }
  }
  if (name === CITATION && r.signals && typeof r.signals === 'object') {
    return sourceMissing(r).length === 0 ? 'pass' : 'attention';
  }
  if (name === STRUCTURED && r.signals && typeof r.signals === 'object') {
    const s = r.signals;
    if (s.hasJsonLd === true || names(s.jsonLdTypes).length > 0) return 'pass';
    return s.hasOG === true || s.canonical === true || s.metaDescription === true
      ? 'attention'
      : 'fail';
  }
  // Heavy markup costs fetch size, not what a crawler can read: never a fail.
  if (name === TOKENS) return share >= IN_HTML ? 'pass' : 'attention';
  return share >= IN_HTML ? 'pass' : share >= 0.5 ? 'attention' : 'fail';
}

/** The site's sentence for a row, or the scanner's verdict where the site has none. */
function rowSentence(name: string, c: Category, r: Report): string {
  if (!measured(c)) {
    return name === CONTENT && isRenderUnreliable(r) ? NOT_MEASURED_TEXT : NOT_MEASURED_OTHER;
  }
  switch (name) {
    case CONTENT:
      return contentSentence(r, c);
    case TOKENS:
      return tokenSentence(r, c);
    case STRUCTURED:
      return structuredSentence(r);
    case CITATION:
      return sourceSentence(r);
    case CRAWLER_CATEGORY: {
      const cc = crawlerCounts(r);
      if (cc?.legacyBlocked && cc.legacyBlocked.length > 0) {
        const shown = cc.legacyBlocked.slice(0, MAX_NAMED_CRAWLERS).join(', ');
        const more = cc.legacyBlocked.length - MAX_NAMED_CRAWLERS;
        return `robots.txt blocks ${plural(cc.legacyBlocked.length, 'AI crawler')} we check from the home page: ${shown}${more > 0 ? ` and ${more} more` : ''}.`;
      }
      if (cc?.legacyBlocked)
        return 'robots.txt blocks none of the AI crawlers we check from the home page.';
      return c.verdict ?? '';
    }
    default:
      return '';
  }
}

export const TOKEN_CAPTION =
  'As far as published measurements show, most AI crawlers read only the raw HTML. When the raw count is far below the count after JavaScript, those crawlers see little of your content.';

/** The flag chips on the text row. */
export const CSR_GAP_FLAG = 'mostly missing without JavaScript';
export const THIN_FLAG = 'almost no text found';

/** The two crawler groups, in the scanner's words (singular). */
const TRAINING_GROUP = 'AI training crawler';
const SEARCH_GROUP = 'search and user-triggered crawler';

/** The category the robots.txt reading belongs to. */
export const CRAWLER_CATEGORY = 'Crawler access';
const MAX_NAMED_CRAWLERS = 6;

const names = (v: unknown): string[] =>
  Array.isArray(v) ? v.filter((x): x is string => typeof x === 'string') : [];

/**
 * What the site's robots.txt says about the AI crawlers the scan checks, from
 * the scan's reading of the file for the site root. Empty when the result has
 * no such reading (an older cached result).
 */
export function crawlerRulesLine(r: Report): string {
  const cr = r.access?.crawlerRules;
  if (!cr || typeof cr !== 'object') return '';
  // A newer report carries the sentence ready-made; an older one is worded here.
  if (typeof cr.summary === 'string' && cr.summary.trim() !== '') return cr.summary.trim();
  const tail = cr.truncated === true ? ' Part of the file was not read.' : '';
  if (cr.parsed !== true) {
    if (cr.reason === 'missing') {
      return 'The scan could not read a robots.txt file for this site.' + tail;
    }
    if (cr.reason === 'empty') return 'robots.txt holds no rules, so it blocks no crawler.' + tail;
    if (cr.reason === 'not-robots') {
      return 'The address /robots.txt does not return a robots.txt file.' + tail;
    }
    return '';
  }
  const trainingBlocked = names(cr.training?.blocked);
  const answerBlocked = names(cr.answer?.blocked);
  const allowed = names(cr.training?.allowed).length + names(cr.answer?.allowed).length;
  const training = trainingBlocked.length + names(cr.training?.allowed).length;
  const answer = answerBlocked.length + names(cr.answer?.allowed).length;
  if (cr.wildcardBlocksAll === true) {
    // A crawler allowed here has a rule of its own that lets it in.
    return (
      'For the home page (/), robots.txt blocks every crawler that has no rule of its own' +
      (allowed > 0
        ? '; ' +
          (allowed === 1
            ? '1 AI crawler we check has its own rule that lets it in'
            : allowed + ' AI crawlers we check have their own rule that lets them in') +
          '.'
        : '.') +
      tail
    );
  }
  if (training + answer === 0) return '';
  const blocked = [...new Set([...trainingBlocked, ...answerBlocked])];
  if (blocked.length === 0) {
    return (
      `robots.txt lets all ${training + answer} AI crawlers we check fetch the home page (/). Rules for other paths are not read.` +
      tail
    );
  }
  // The scanner's own sentence for the two groups, so older and newer results read alike:
  // "2 of the 8 …", "all 8 …" when every one is blocked, "the 1 …" for a group of one, and a
  // group the reading does not list is left out.
  const group = (list: string[], total: number, noun: (n: number) => string) => {
    if (total === 0) return null;
    const more = list.length - MAX_NAMED_CRAWLERS;
    const names = list.length
      ? ` (${list.slice(0, MAX_NAMED_CRAWLERS).join(', ')}${more > 0 ? ` and ${more} more` : ''})`
      : '';
    const count =
      list.length === total
        ? total === 1
          ? 'the 1'
          : `all ${total}`
        : `${list.length} of the ${total}`;
    return `${count} ${noun(total)}${names}`;
  };
  const parts = [
    group(trainingBlocked, training, (n) => `${TRAINING_GROUP}${n === 1 ? '' : 's'} we check`),
    group(answerBlocked, answer, (n) => `${SEARCH_GROUP}${n === 1 ? '' : 's'}`),
  ].filter((x): x is string => x !== null);
  return `For the home page (/), robots.txt blocks ${parts.join(' and ')}.` + tail;
}

/**
 * Whether robots.txt keeps any AI crawler the scan checks from the home page:
 * true or false from the scan's reading of the file, null when the result has
 * no such reading.
 */
export function crawlersBlocked(r: Report): boolean | null {
  const cr = r.access?.crawlerRules;
  if (!cr || typeof cr !== 'object' || cr.parsed !== true) return null;
  return (
    cr.wildcardBlocksAll === true ||
    names(cr.training?.blocked).length + names(cr.answer?.blocked).length > 0
  );
}

export interface AccessibilityRule {
  /** The rule's description, cut to MAX_RULE_TEXT. */
  help: string;
  /** How many elements the rule flagged; 0 when the scan gave no count. */
  nodes: number;
}
export interface AccessibilityFindings {
  total: number;
  /** The rules the scan names, most severe first, at most MAX_RULES. */
  rules: AccessibilityRule[];
}

/** The longest rule description shown; a longer one is cut. */
export const MAX_RULE_TEXT = 80;
/** The most rules listed in the panel. */
export const MAX_RULES = 5;
const IMPACT = ['critical', 'serious', 'moderate', 'minor'];

function cutText(text: string, max: number): string {
  const t = text.trim().replace(/\s+/g, ' ').replace(/\.$/, '');
  return t.length <= max ? t : t.slice(0, max - 1).trimEnd() + '…';
}

/**
 * What the automated accessibility checks found, or null when they found
 * nothing or did not run. The rules are ordered by impact (critical first)
 * and then by how many elements they flagged; every text from the scan is cut
 * to a fixed length.
 */
export function accessibilityFindings(r: Report): AccessibilityFindings | null {
  const ax = r.accessibility;
  const total = Math.floor(Number(ax?.detail?.total)) || 0;
  if (!ax || ax.available !== true || total <= 0) return null;
  const rank = (impact: unknown) => {
    const at = IMPACT.indexOf(String(impact));
    return at === -1 ? IMPACT.length : at;
  };
  const rules = (Array.isArray(ax.detail.topRules) ? ax.detail.topRules : [])
    .filter((t: any) => t && typeof t.help === 'string' && t.help.trim() !== '') // eslint-disable-line @typescript-eslint/no-explicit-any
    .map((t: any) => ({
      help: cutText(t.help, MAX_RULE_TEXT),
      nodes: Math.max(0, Math.floor(Number(t.nodes)) || 0),
      rank: rank(t.impact),
    })) // eslint-disable-line @typescript-eslint/no-explicit-any
    .sort(
      (a: { rank: number; nodes: number }, b: { rank: number; nodes: number }) =>
        a.rank - b.rank || b.nodes - a.nodes,
    )
    .slice(0, MAX_RULES)
    .map(({ help, nodes }: AccessibilityRule) => ({ help, nodes }));
  return { total, rules };
}

/**
 * The reason sentences for the gated topics, in their approved wording.
 * On a hosted platform each sentence keeps its finding and drops the part
 * about a server the owner runs.
 */
export function alsoFoundSentences(r: Report): AireadModel['alsoFound'] {
  const out: AireadModel['alsoFound'] = [];
  const offers = serverOffersApply(r as Record<string, unknown>);
  const av = r.agentVerifiability;
  const ax = r.accessibility;
  const sa = r.signedAgentVerification;
  if (tollboothCtaApplies(av)) {
    // How much of the page is in the raw HTML, then who may fetch it. The
    // crawler clause comes from the scan's reading of robots.txt, the same
    // source as the line on the crawler access row; a result without that
    // reading says AI crawlers are allowed and names no count. Where the
    // server offers apply, a second sentence says what the scan did not see.
    const pct = Number(av.detail.exposurePct);
    const blocked = crawlersBlocked(r);
    const text =
      (pct >= 100 ? 'All' : 'About ' + av.detail.exposurePct + '%') +
      ' of this page’s content is in the raw HTML' +
      (blocked === null
        ? ', and AI crawlers are allowed to read it'
        : blocked
          ? ''
          : ', and robots.txt lets the AI crawlers this scan checks fetch it') +
      '.' +
      (offers ? ' ' + NO_SIGNATURE_CHECK : '');
    out.push({ wedge: 'tollbooth', text });
  }
  if (agentPassCtaApplies(sa)) {
    out.push({
      wedge: 'agentpass',
      text:
        sa.classification === 'verifying'
          ? 'Your server answered our signed test request differently from one with a corrupted signature, which is consistent with checking agent signatures.'
          : 'Your server already treats signed-agent requests differently from unsigned ones.',
    });
  }
  if (complianceFixCtaApplies(ax)) {
    const flagged =
      'Automated checks flagged ' +
      (ax.detail.total === 1
        ? '1 accessibility issue'
        : ax.detail.total + ' accessibility issues') +
      ' on this page';
    out.push({
      wedge: 'compliancefix',
      text: offers
        ? flagged +
          '; ' +
          (ax.detail.fixableInline === 1 ? '1 looks' : ax.detail.fixableInline + ' look') +
          ' like the kind of issue a rule on the server could correct, which is not offered yet. We don’t issue compliance certificates.'
        : flagged + '. We don’t issue compliance certificates.',
    });
  }
  const as = r.agentSignals;
  if (as && as.status === 'ok' && as.markdown) {
    if (markdownOriginCtaApplies(as)) {
      out.push(
        offers
          ? {
              wedge: 'markdown-origin',
              text: 'This page did not return Markdown when asked for it (Accept: text/markdown). The mod_pagespeed optimizer worker can serve a rendered Markdown variant at the same URL, on your own server. It is experimental and off by default. The module alone never renders Markdown; with AgentOptimize on it only adds Vary: Accept.',
              link: { label: 'How it works', href: '/docs/agent-optimize/' },
            }
          : {
              wedge: 'markdown-origin',
              text: 'This page did not return Markdown when asked for it (Accept: text/markdown).',
            },
      );
    } else if (as.markdown.negotiated === true) {
      out.push({ wedge: 'markdown-origin', text: 'This page returns Markdown on request.' });
    }
  }
  return out;
}

/** The warning ids the site knows; any other id in `report.warnings` is ignored. */
export const WARNING_LABEL = {
  'csr-gap': 'Text added by JavaScript',
  'search-crawlers-blocked': 'Search crawlers blocked',
} as const;

/** Under this share of the rendered text in the raw HTML the scanner raises `csr-gap`. */
const CSR_GAP_WARNING_THRESHOLD = 0.4;
const CRAWLER_TOKEN = /^[A-Za-z0-9._-]{1,40}$/;

/** `renderGap.verdict` of the report, or an empty string when there is none. */
function renderGapVerdict(r: Report): string {
  const g = r.renderGap as { verdict?: unknown } | null | undefined;
  return g && typeof g === 'object' && typeof g.verdict === 'string' ? g.verdict : '';
}

function csrGapWarning(r: Report, detail: Record<string, unknown>): UngradedWarning | null {
  // A render the scan doubts says nothing about what JavaScript adds.
  if (isRenderUnreliable(r)) return null;
  // With the frozen v1 grade this warning never shows: the graded "Text in the
  // raw HTML" row flags the same condition from the same inputs, and the row
  // already says it, so it is not stated twice. The rendering is kept for a
  // later rubric whose row does not carry the flag.
  const row = r.categories?.[CONTENT];
  if (row && measured(row) && row.flag === 'csr-gap') return null;
  const verdict = renderGapVerdict(r);
  // These verdicts say a crawler got the content: the page can be read without
  // JavaScript. ('crawler-differs' is not one of them: a crawler fetch showed
  // the gap there.)
  if (verdict === 'no-gap' || verdict === 'served-to-crawler') return null;
  const share = num(detail.share);
  if (share === null || share < 0 || share >= CSR_GAP_WARNING_THRESHOLD) return null;
  // The scanner's own rounding: down.
  const pct = Math.floor(share * 100 + 1e-9);
  const shown = pct < 1 ? 'less than 1%' : 'about ' + pct + '%';
  // A gap a crawler fetch showed too (gap, crawler-differs) is stated as fact.
  const confirmed = verdict === 'gap' || verdict === 'crawler-differs';
  const text =
    'The raw HTML holds ' +
    shown +
    ' of the rendered text, so AI crawlers that don’t run JavaScript ' +
    (confirmed ? 'see' : 'may see') +
    ' only part of the content.';
  return { id: 'csr-gap', label: WARNING_LABEL['csr-gap'], text };
}

function searchCrawlersWarning(detail: Record<string, unknown>): UngradedWarning | null {
  const names = Array.isArray(detail.blocked)
    ? detail.blocked.filter((n): n is string => typeof n === 'string' && CRAWLER_TOKEN.test(n))
    : [];
  const unique = [...new Set(names)];
  if (!unique.length) return null;
  const total = num(detail.total);
  const all = total !== null && total === unique.length;
  const lead = all
    ? 'robots.txt blocks all ' + unique.length + ' search-index crawlers we check for this page, a subset of the search and user-triggered crawlers counted above: '
    : 'robots.txt blocks ' +
      (unique.length === 1 ? '1 search-index crawler' : unique.length + ' search-index crawlers') +
      ' for this page, a subset of the search and user-triggered crawlers counted above: ';
  return {
    id: 'search-crawlers-blocked',
    label: WARNING_LABEL['search-crawlers-blocked'],
    text:
      lead +
      unique.join(', ') +
      '. The answer engines behind these crawlers may not show this page.',
  };
}

/**
 * The scan's ungraded warnings in the site's wording. They never touch the
 * grade and read the same on a result that has none. A missing or malformed
 * field gives an empty list; an unknown id is skipped.
 */
export function ungradedWarnings(r: Report | null | undefined): UngradedWarning[] {
  if (!r || typeof r !== 'object' || !Array.isArray(r.warnings)) return [];
  const out: UngradedWarning[] = [];
  const seen = new Set<string>();
  for (const w of r.warnings as unknown[]) {
    if (!w || typeof w !== 'object') continue;
    const { id, kind, detail } = w as { id?: unknown; kind?: unknown; detail?: unknown };
    if (kind !== 'ungraded' || typeof id !== 'string' || seen.has(id)) continue;
    if (!detail || typeof detail !== 'object') continue;
    const d = detail as Record<string, unknown>;
    const made =
      id === 'csr-gap'
        ? csrGapWarning(r, d)
        : id === 'search-crawlers-blocked'
          ? searchCrawlersWarning(d)
          : null;
    if (made) {
      seen.add(id);
      out.push(made);
    }
  }
  return out;
}

function crawlerRow(
  name: string,
  verdict: string,
  r: Report,
): Pick<CategoryRow, 'verdict' | 'note' | 'fromRules'> {
  if (name !== CRAWLER_CATEGORY) return { verdict, note: '', fromRules: false };
  const line = crawlerRulesLine(r);
  // Whenever the scan has something to say about robots.txt, that line stands in for the
  // older verdict sentence, so the row never shows two readings that disagree.
  return line
    ? { verdict: line, note: '', fromRules: true }
    : { verdict, note: '', fromRules: false };
}

/** The second sentence of the crawler line when the server offers apply. */
const NO_SIGNATURE_CHECK =
  'The scan saw no sign that your server checks agent signatures or license tokens.';

export function formatAiread(r: Report): AireadModel {
  const unreliable = isRenderUnreliable(r);
  const categories = Object.entries(r.categories ?? {}).map(([name, c]) => ({
    name,
    label: CATEGORY_LABEL[name] ?? name,
    state: rowState(name, c, r),
    score: measured(c) ? c.score : null,
    max: c.max,
    pct: measured(c) ? Math.round((c.score / c.max) * 100) : null,
    // A render the scan doubts says nothing about what JavaScript adds.
    flag: c.flag === 'csr-gap' && !unreliable ? CSR_GAP_FLAG : c.flag === 'thin' ? THIN_FLAG : '',
    // On the crawler access row the scan's reading of robots.txt, when there
    // is one, takes the place of the verdict sentence, so the row says one
    // thing about robots.txt. The score is not touched.
    ...crawlerRow(name, rowSentence(name, c, r), r),
  }));
  const gate = aireadGate(r);
  const ungraded = isUngraded(r);
  const d = r.diff ?? {};
  const tokens = (n: number | undefined) => '~' + (n ?? 0).toLocaleString();
  return {
    grade: ungraded ? null : String(r.grade),
    score: ungraded ? null : Number(r.score),
    word: gate ? GATE_WORD[gate] : GRADE_WORD[String(r.grade)] || '',
    verdict: verdictLine(r),
    scoreLine: ungraded ? UNGRADED_LINE : scoreLine(String(r.grade), Number(r.score)),
    renderReason: renderReason(r),
    url: r.url ?? '',
    categories,
    tokenLine: `Readable text in raw HTML: ${tokens(d.staticCleanTokens)} tokens · after JavaScript: ${tokens(d.renderedCleanTokens)} tokens`,
    rawMarkdown: d.staticMarkdown && d.staticMarkdown.trim() ? d.staticMarkdown : '',
    accessibility: accessibilityFindings(r),
    alsoFound: alsoFoundSentences(r),
    warnings: ungradedWarnings(r),
  };
}
