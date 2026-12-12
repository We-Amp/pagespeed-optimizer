// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// Section headings are links to themselves: clicking the heading TEXT puts
// the heading's id in the address bar, the pointer says it is clickable, the
// "#" hint never becomes part of the heading's text, and a screen reader
// names the heading by its text, once. One page of every type that renders
// section headings: Markdown pages (docs, blog, how-it-works) get the link
// from src/lib/rehype-heading-anchors.mjs, template pages (filter pages, the
// crawler recipes, landing pages) from src/components/SectionHeading.astro.
// The accessible names come from Chromium's accessibility tree.

import { test, expect, type Locator, type Page } from '@playwright/test';
import { axQuery, gotoSettled } from './helpers/ax-tree';

const PAGES: { type: string; path: string; id: string }[] = [
  { type: 'docs guide', path: '/docs/release-notes/', id: 'current-release' },
  { type: 'filter page', path: '/docs/filters/rewrite_images/', id: 'when-to-use' },
  { type: 'blog post', path: '/blog/save-data-bandwidth/', id: 'what-save-data-is' },
  { type: 'how-it-works page', path: '/how-it-works/metadata-cache/', id: '' },
  {
    type: 'crawler cost recipe',
    path: '/ai-crawler-cost/anubis-signed-agents/',
    id: 'pass-the-verdict',
  },
  { type: 'landing page', path: '/apache/', id: 'install' },
  { type: 'template section heading', path: '/security/', id: '' },
];

const squash = (s: string) => s.replace(/\s+/g, ' ').trim();

/** The first h2 of <main> with an id, or the one with `id`. */
async function heading(page: Page, id: string): Promise<Locator> {
  const h = id ? page.locator(`main h2#${id}`) : page.locator('main h2[id]').first();
  await expect(h).toBeVisible();
  await h.scrollIntoViewIfNeeded();
  return h;
}

/** A point on the first line of the heading's text, clear of the "#" hint. */
async function textPoint(h: Locator): Promise<{ x: number; y: number }> {
  return h.evaluate((el) => {
    const range = document.createRange();
    range.selectNodeContents(el.querySelector('a.heading-link') ?? el);
    const first = range.getClientRects()[0];
    return { x: first.left + Math.min(12, first.width / 2), y: first.top + first.height / 2 };
  });
}

/** The "#" hint's computed style (generated content after the link text). */
const hint = (h: Locator) =>
  h.locator('a.heading-link').evaluate((a) => {
    const cs = getComputedStyle(a, '::after');
    return { content: cs.content, opacity: cs.opacity };
  });

for (const { type, path, id: wanted } of PAGES) {
  test(`${type} ${path}: the heading text is a link to the heading`, async ({ page }) => {
    await gotoSettled(page, path);
    const h = await heading(page, wanted);
    const id = (await h.getAttribute('id')) ?? '';
    const text = squash((await h.textContent()) ?? '');
    expect(text.length).toBeGreaterThan(0);

    // The "#" is drawn, not written: not in textContent, innerText or a copy.
    expect(await h.textContent()).not.toContain('#');
    expect(await h.evaluate((el) => (el as HTMLElement).innerText)).not.toContain('#');

    // At rest the link looks like the heading: same colour and weight, no
    // underline.
    await page.mouse.move(0, 0);
    const looks = await h.evaluate((el) => {
      const pick = (e: Element) => {
        const cs = getComputedStyle(e);
        return {
          color: cs.color,
          fontWeight: cs.fontWeight,
          textDecorationLine: cs.textDecorationLine,
        };
      };
      return { heading: pick(el), link: pick(el.querySelector('a.heading-link')!) };
    });
    expect(looks.link).toEqual({ ...looks.heading, textDecorationLine: 'none' });
    expect(looks.heading.textDecorationLine).toBe('none');

    // The whole text is the link; the pointer says so over the text itself.
    const point = await textPoint(h);
    await page.mouse.move(point.x, point.y);
    const under = await page.evaluate(({ x, y }) => {
      const el = document.elementFromPoint(x, y);
      return {
        inLink: !!el?.closest('a.heading-link'),
        cursor: el ? getComputedStyle(el).cursor : '',
      };
    }, point);
    expect(under).toEqual({ inLink: true, cursor: 'pointer' });
    expect((await hint(h)).content).toMatch(/^"#"/);
    await expect.poll(async () => (await hint(h)).opacity).toBe('1');

    await page.mouse.click(point.x, point.y);
    await expect.poll(() => page.evaluate(() => location.hash)).toBe(`#${id}`);

    // Named once by its text: the heading in the accessibility tree reads the
    // text alone (no "#", not twice), and so does the one link inside it.
    const named = async (role: string) =>
      (await axQuery(page, `main #${id}`, role)).map((n) => squash(n.name));
    expect(await named('heading')).toEqual([text]);
    expect(await named('link')).toEqual([text]);
  });
}

test('the hint is hidden at rest and shows on keyboard focus; Enter follows the link', async ({
  page,
}) => {
  await gotoSettled(page, '/docs/getting-started/');
  const h = page.locator('main h2[id]').first();
  const link = h.locator('a.heading-link');
  expect((await hint(h)).opacity).toBe('0');
  await link.focus();
  await expect(link).toBeFocused();
  // The site focus ring (2px outline) is on the link.
  await expect(link).toHaveCSS('outline-style', 'solid');
  await expect.poll(async () => (await hint(h)).opacity).toBe('1');
  await page.keyboard.press('Enter');
  await expect(page).toHaveURL(new RegExp(`#${await h.getAttribute('id')}$`));
});

test.describe('without JavaScript', () => {
  test.use({ javaScriptEnabled: false });

  // The links are in the HTML as served (rendered at build time), so they
  // work with scripts off and after an optimizer has rewritten the page.
  test('the heading links are in the served HTML', async ({ page }) => {
    await page.goto('/docs/migrate-from-ngx-pagespeed/');
    const h = page.locator('main h2#roll-back');
    await expect(h.locator('> a.heading-link')).toHaveAttribute('href', '#roll-back');
    expect(await h.evaluate((el) => el.textContent)).toBe('Roll back');
    const names = (await axQuery(page, 'main', 'heading')).map((n) => n.name);
    expect(names).toContain('Roll back');
  });
});
