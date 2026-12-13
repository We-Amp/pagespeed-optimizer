// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The AI readability drill-down panel. Every string reaches the DOM through
// textContent; the only dynamic style is the bar width, a number.

import { formatAiread, ROW_STATE, TOKEN_CAPTION } from '../../../lib/scan/airead';
import { plural } from '../../../lib/scan/plural';
import type { PanelContext, ScanReport } from '../app';

function el<K extends keyof HTMLElementTagNameMap>(
  tag: K,
  className: string,
  text?: string,
): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag);
  node.className = className;
  if (text !== undefined) node.textContent = text;
  return node;
}

export function notMeasured(panel: HTMLElement, ctx: PanelContext) {
  const err = ctx.scan?.error;
  // A scanner answer (an error body or an HTTP error) gets the title; a
  // timeout or an unreachable service has its own sentence.
  const serviceMessage = !err || err.kind === 'http';
  if (serviceMessage)
    panel.append(el('p', 'text-sm font-semibold text-text-body', 'Couldn’t scan that.'));
  panel.append(el('p', 'text-sm text-text-muted', ctx.reason || 'The scanner returned no result.'));
  const retry = el('button', 'btn-secondary mt-3 min-h-11', 'Try again');
  retry.type = 'button';
  retry.addEventListener('click', ctx.rerun);
  panel.append(retry);
}

export function renderAireadPanel(panel: HTMLElement, ctx: PanelContext) {
  panel.replaceChildren();
  const report = ctx.scan?.report as ScanReport | null | undefined;
  if (ctx.status.state === 'none' || !report) {
    if (ctx.status.state === 'none') notMeasured(panel, ctx);
    return;
  }
  const m = formatAiread(report);

  const head = el('div', 'flex items-center gap-4');
  // A result without a grade shows no letter and no score anywhere.
  if (m.grade !== null && m.score !== null) {
    const badge = el(
      'div',
      'flex h-14 w-14 shrink-0 items-center justify-center rounded-xl border border-border text-3xl font-bold text-text-body',
      m.grade,
    );
    badge.setAttribute('role', 'img');
    badge.setAttribute('aria-label', `Grade ${m.grade}, ${m.score} out of 100`);
    head.append(badge);
  }
  const headText = el('div', 'min-w-0');
  // The verdict line answers the page's question; the score supports it.
  const verdictLine = el('p', 'text-base font-semibold text-text-body', m.verdict || m.word);
  verdictLine.setAttribute('data-scan-airead-verdict', '');
  const scoreLine = el('p', 'mt-1 text-sm text-text-muted', m.scoreLine);
  scoreLine.setAttribute('data-scan-airead-score', '');
  headText.append(verdictLine);
  if (m.renderReason) {
    // The scan's own words for what it saw; plain text only.
    const reason = el('p', 'mt-1 text-sm text-text-muted', `What the check saw: ${m.renderReason}`);
    reason.setAttribute('data-scan-render-reason', '');
    headText.append(reason);
  }
  headText.append(scoreLine);
  head.append(headText);
  panel.append(head);

  const cats = el('div', 'mt-4 space-y-4');
  for (const c of m.categories) {
    const row = el('div', 'scan-airead-cat');
    row.dataset.scanCat = c.name;
    row.dataset.scanCatState = c.state;
    const top = el('div', 'flex justify-between gap-3 text-sm font-medium text-text-body');
    const name = el('span', 'min-w-0');
    // State as an icon and a word, never colour alone.
    const look = ROW_STATE[c.state];
    const state = el('span', `${look.badge} mr-2`);
    state.setAttribute('data-scan-cat-state', '');
    const icon = el('span', '', look.icon);
    icon.setAttribute('aria-hidden', 'true');
    state.append(icon, ' ', look.word);
    name.append(state, c.label);
    if (c.flag) name.append(' ', el('span', 'badge-accent ml-2', c.flag));
    // A row without a score shows no number and no bar.
    if (c.score !== null && c.pct !== null) {
      top.append(name, el('span', 'shrink-0', `${c.score}/${c.max}`));
    } else {
      top.append(name);
    }
    row.append(top);
    if (c.pct !== null) {
      const bar = el('div', 'mt-1 h-2 overflow-hidden rounded bg-bg-secondary');
      const fill = el('i', 'block h-full bg-interactive');
      fill.style.width = `${c.pct}%`;
      bar.append(fill);
      row.append(bar);
    }
    const verdict = el('div', 'mt-1 text-sm text-text-muted', c.verdict);
    if (c.fromRules) verdict.dataset.scanCrawlerRules = '';
    row.append(verdict);
    if (c.note) {
      const note = el('p', 'mt-1 text-sm text-text-muted', c.note);
      note.dataset.scanCrawlerRules = '';
      row.append(note);
    }
    cats.append(row);
  }
  panel.append(cats);

  const tokens = el('div', 'mt-6');
  tokens.append(
    el('p', 'text-sm font-semibold text-text-body', m.tokenLine),
    el('p', 'mt-1 text-sm text-text-muted', TOKEN_CAPTION),
  );
  const details = el('details', 'mt-3');
  const summary = el(
    'summary',
    'flex min-h-11 cursor-pointer items-center text-sm font-medium text-interactive',
    'Show what a crawler reads',
  );
  summary.id = 'scan-airead-crawler-label';
  details.append(summary);
  if (m.rawMarkdown) {
    const pre = el(
      'pre',
      'overflow-auto rounded-md border border-border bg-bg-secondary p-3 text-xs text-text-body',
      m.rawMarkdown,
    );
    pre.style.maxHeight = 'calc(16 * 1.5em)';
    pre.style.lineHeight = '1.5';
    pre.style.whiteSpace = 'pre-wrap';
    pre.tabIndex = 0;
    pre.setAttribute('role', 'region');
    pre.setAttribute('aria-labelledby', summary.id);
    pre.setAttribute('data-scan-crawler-text', '');
    details.append(pre);
  } else {
    details.append(el('p', 'text-sm text-text-muted', 'The raw HTML holds no readable text.'));
  }
  tokens.append(details);
  panel.append(tokens);

  // The pages that answer one question list accessibility as a row that is
  // not graded; /analyze/ keeps its list inside the panel.
  const oneQuestion =
    panel.closest<HTMLElement>('[data-scan-results]')?.dataset.surface === 'airead';
  // The scan's ungraded warnings sit in the same group, on every surface.
  const ungradedGroup =
    (m.accessibility && oneQuestion) || m.warnings.length
      ? (() => {
          const g = el('div', 'mt-6');
          g.setAttribute('data-scan-ungraded', '');
          g.append(el('h3', 'text-sm font-semibold text-text-body', 'Also checked, not graded'));
          return g;
        })()
      : null;
  if (m.accessibility && oneQuestion && ungradedGroup) {
    const group = ungradedGroup;
    const row = el('details', 'group mt-2');
    row.setAttribute('data-scan-a11y', '');
    const rowSummary = el(
      'summary',
      "flex min-h-11 cursor-pointer flex-wrap items-center gap-2 text-sm font-medium text-text-body before:mr-2 before:inline-block before:content-['▸'] group-open:before:rotate-90",
    );
    rowSummary.append(
      el('span', 'badge-neutral', 'Not graded'),
      `Accessibility: ${plural(m.accessibility.total, 'issue')} found by automated checks`,
    );
    row.append(rowSummary);
    if (m.accessibility.rules.length) {
      const list = el('ul', 'mt-2 list-disc space-y-1 pl-5 text-sm text-text-muted');
      for (const rule of m.accessibility.rules) {
        list.append(
          el(
            'li',
            '',
            rule.nodes > 0 ? `${rule.help} (${plural(rule.nodes, 'element')})` : rule.help,
          ),
        );
      }
      const more = m.accessibility.total - m.accessibility.rules.length;
      if (more > 0) list.append(el('li', '', `and ${more} more`));
      row.append(list);
    }
    row.append(
      el(
        'p',
        'mt-2 text-sm text-text-muted',
        'These are automated checks, not an accessibility audit. They do not change the grade.',
      ),
    );
    group.append(row);
  } else if (m.accessibility) {
    const a11y = el('div', 'mt-6');
    a11y.setAttribute('data-scan-a11y', '');
    a11y.append(
      el(
        'h3',
        'text-sm font-semibold text-text-body',
        `Accessibility: ${plural(m.accessibility.total, 'issue')} found by automated checks`,
      ),
    );
    if (m.accessibility.rules.length) {
      const list = el('ul', 'mt-2 list-disc space-y-1 pl-5 text-sm text-text-muted');
      for (const rule of m.accessibility.rules) {
        list.append(
          el(
            'li',
            '',
            rule.nodes > 0 ? `${rule.help} (${plural(rule.nodes, 'element')})` : rule.help,
          ),
        );
      }
      const more = m.accessibility.total - m.accessibility.rules.length;
      if (more > 0) list.append(el('li', '', `and ${more} more`));
      a11y.append(list);
    }
    a11y.append(
      el(
        'p',
        'mt-2 text-sm text-text-muted',
        'These are automated checks, not an accessibility audit.',
      ),
    );
    panel.append(a11y);
  }

  if (ungradedGroup) {
    for (const w of m.warnings) {
      const item = el('div', 'mt-2');
      item.setAttribute('data-scan-warning', w.id);
      const head = el('p', 'flex flex-wrap items-center gap-2 text-sm font-medium text-text-body');
      head.append(el('span', 'badge-neutral', 'Not graded'), w.label);
      item.append(head, el('p', 'mt-1 pl-5 text-sm text-text-muted', w.text));
      ungradedGroup.append(item);
    }
    panel.append(ungradedGroup);
  }

  // The accessibility sentence is the ungraded row above on the one-question pages.
  const alsoFound = oneQuestion
    ? m.alsoFound.filter((f) => f.wedge !== 'compliancefix')
    : m.alsoFound;
  if (alsoFound.length) {
    const found = el('div', 'mt-6');
    found.setAttribute('data-scan-also-found', '');
    found.append(el('h3', 'text-sm font-semibold text-text-body', 'Also found'));
    const list = el('ul', 'mt-2 list-disc space-y-2 pl-5 text-sm text-text-muted');
    for (const f of alsoFound) {
      const li = el('li', '', f.text);
      li.dataset.wedge = f.wedge;
      if (f.link) {
        const a = el('a', 'ml-1 font-medium text-interactive underline', f.link.label);
        a.href = f.link.href;
        li.append(a);
      }
      list.append(li);
    }
    found.append(list);
    panel.append(found);
  }
}
