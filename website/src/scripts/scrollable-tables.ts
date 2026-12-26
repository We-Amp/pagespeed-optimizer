// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// A table that is wider than the screen scrolls sideways in its own box: the
// table itself in Markdown pages, a wrapper in template pages. A swipe or a
// trackpad can scroll it; a keyboard only when the box can have the focus. So
// while a box has something to scroll, it is a Tab stop with a name for screen
// readers, and it is neither when the whole table fits. A box whose markup
// already has a tabindex is left alone.

function scrollBox(table: HTMLTableElement): HTMLElement | null {
  let el: HTMLElement | null = table;
  for (let depth = 0; el && depth < 4; depth++, el = el.parentElement) {
    if (/^(auto|scroll)$/.test(getComputedStyle(el).overflowX)) return el;
  }
  return null;
}

/** The table's caption, or the heading it stands under. */
function tableName(table: HTMLTableElement): string {
  const caption = table.caption?.textContent?.trim();
  if (caption) return caption;
  let name = '';
  for (const heading of document.querySelectorAll('main :is(h1, h2, h3, h4)')) {
    if (!(heading.compareDocumentPosition(table) & Node.DOCUMENT_POSITION_FOLLOWING)) break;
    name = heading.textContent?.replace(/\s+/g, ' ').trim() || name;
  }
  return name ? `Table: ${name}` : 'Table';
}

export function watchScrollableTables(): void {
  const used = new Map<string, number>();
  const update = new Map<Element, () => void>();
  const observer = new ResizeObserver((entries) => {
    for (const entry of entries) update.get(entry.target)?.();
  });
  for (const table of document.querySelectorAll('table')) {
    const box = scrollBox(table);
    if (!box || update.has(box) || box.hasAttribute('tabindex')) continue;
    const added: Record<string, string> = { tabindex: '0' };
    if (box !== table && !box.hasAttribute('role')) added.role = 'group';
    const named = box.hasAttribute('aria-label') || box.hasAttribute('aria-labelledby');
    if (!named && !(box === table && table.caption)) {
      // Two tables under one heading get different names.
      const name = tableName(table);
      const count = (used.get(name) ?? 0) + 1;
      used.set(name, count);
      added['aria-label'] = count > 1 ? `${name} (${count})` : name;
    }
    const apply = () => {
      const scrolls = box.scrollWidth > box.clientWidth + 1;
      for (const [name, value] of Object.entries(added)) {
        if (scrolls) box.setAttribute(name, value);
        else box.removeAttribute(name);
      }
    };
    update.set(box, apply);
    observer.observe(box);
    if (box !== table) {
      update.set(table, apply);
      observer.observe(table);
    }
  }
}
