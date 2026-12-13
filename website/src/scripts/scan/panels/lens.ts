// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The tool lens on a tool page: the findings of one check, shown above the
// tiles. Every string reaches the DOM through textContent.

import { lensModel, type Tool } from '../../../lib/scan/lens';
import type { ScanReport } from '../app';

const TONE: Record<string, string> = {
  good: 'badge-success',
  attention: 'badge-accent',
  info: 'badge-neutral',
  unknown: 'badge-neutral',
};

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

/** While the scan runs: the heading and a placeholder bar. */
export function renderLensPending(box: HTMLElement) {
  const body = box.querySelector<HTMLElement>('[data-scan-lens-body]');
  if (!body) return;
  box.dataset.state = 'checking';
  const bar = el('span', 'scan-skeleton');
  bar.setAttribute('aria-hidden', 'true');
  body.replaceChildren(bar);
}

/** A scan without a report: the reason, as the tiles show it. */
export function renderLensError(box: HTMLElement, reason: string) {
  const body = box.querySelector<HTMLElement>('[data-scan-lens-body]');
  if (!body) return;
  box.dataset.state = 'none';
  body.replaceChildren(el('p', 'text-sm text-text-muted', reason));
}

export function renderLens(box: HTMLElement, tool: Tool, report: ScanReport) {
  const body = box.querySelector<HTMLElement>('[data-scan-lens-body]');
  if (!body) return;
  const m = lensModel(tool, report);
  box.dataset.state = 'done';
  const summary = el('p', 'text-sm font-medium text-text-body', m.summary);
  summary.dataset.scanLensSummary = '';
  const list = el('dl', 'mt-4 divide-y divide-border text-sm');
  for (const row of m.rows) {
    const line = el('div', 'flex flex-wrap items-baseline justify-between gap-x-4 gap-y-1 py-2');
    line.dataset.scanLensRow = row.label;
    const value = el('dd', `scan-tile-status ${TONE[row.state]}`, row.value);
    value.classList.add('[overflow-wrap:anywhere]');
    line.append(el('dt', 'text-text-muted', row.label), value);
    list.append(line);
  }
  body.replaceChildren(summary, list);
  if (m.crawlers.length) {
    const details = el('details', 'mt-3');
    details.append(
      el(
        'summary',
        'flex min-h-11 cursor-pointer items-center text-sm font-medium text-interactive',
        'Show every crawler',
      ),
    );
    const ul = el('ul', 'mt-2 grid gap-1 text-sm text-text-muted sm:grid-cols-2');
    for (const c of m.crawlers) {
      const li = el('li', '', `${c.name}: ${c.blocked ? 'blocked' : 'allowed'}`);
      li.dataset.scanLensCrawler = c.name;
      ul.append(li);
    }
    details.append(ul);
    body.append(details);
  }
  body.append(el('p', 'mt-4 text-xs text-text-annotation leading-relaxed', m.limits));
}
