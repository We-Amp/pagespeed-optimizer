// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect } from '@playwright/test';

test.describe('Navigation', () => {
  test('header logo links to home page', async ({ page }) => {
    await page.goto('/pricing/');
    await page.locator('header a[href="/"]').click();
    await expect(page).toHaveURL('/');
  });

  test('header nav: Blog and Contact are direct links; Docs is a dropdown', async ({ page }) => {
    const directLinks = [
      { label: 'Blog', href: '/blog/' },
      { label: 'Contact', href: '/contact/' },
    ];
    for (const link of directLinks) {
      await page.goto('/');
      await page.locator(`header nav .lg\\:flex > a:has-text("${link.label}")`).first().click();
      await expect(page).toHaveURL(link.href);
    }
    await page.goto('/');
    const groups = await page.locator('header nav button.nav-dropdown-btn').allInnerTexts();
    expect(groups.map((g) => g.trim())).toEqual(['Docs', 'Tools', 'Support', 'Product']);
    // Rule packs left the top level; it lives in the Product menu.
    await expect(page.locator('header nav .lg\\:flex > a:has-text("Rule packs")')).toHaveCount(0);
  });

  test('Docs dropdown: Docs home, then one link per docs sidebar group', async ({ page }) => {
    await page.goto('/docs/getting-started/');
    const sidebarGroups = (await page.locator('#docs-rail .docs-nav-toggle').allInnerTexts()).map(
      (t) => t.trim().toLowerCase(),
    );
    await page.goto('/');
    await page.locator('header nav button.nav-dropdown-btn:has-text("Docs")').click();
    const panel = page.locator('.nav-dropdown-panel:visible');
    const home = panel.locator('a[href="/docs/"]');
    await expect(home).toContainText('Docs home');
    await expect(home).toHaveAttribute('data-umami-event', 'nav-docs');
    // One vocabulary: the menu's group links are the sidebar's groups, in order,
    // and the menu holds nothing else (no link per docs page).
    const groups = panel.locator('a[data-docs-group]');
    const labels = (await groups.locator('span:first-child').allInnerTexts()).map((t) =>
      t.trim().toLowerCase(),
    );
    expect(labels).toEqual(sidebarGroups);
    await expect(panel.locator('a')).toHaveCount(sidebarGroups.length + 1);
    const install = panel.locator('a[href="/docs/#install"]');
    await expect(install).toHaveAttribute('data-umami-event', 'nav-docs-menu');
    await expect(install).toHaveAttribute('data-umami-event-position', 'install');
    // The subtitle names some of the group's pages as text.
    await expect(install.locator('span').nth(1)).not.toBeEmpty();
    // The accessible name is the group label; the subtitle is its description.
    await expect(install).toHaveAccessibleName('Install');
    await expect(install).toHaveAccessibleDescription(/\S/);
    await install.click();
    await expect(page).toHaveURL('/docs/#install');
    await expect(page.locator('#install')).toBeInViewport();
  });

  test('every docs group is reachable from the header Docs menu', async ({ page }) => {
    // Below 1280 px the docs rail is hidden, so the header menu is the way to
    // every group: each group link lands on that group's pages on the hub.
    await page.setViewportSize({ width: 1100, height: 800 });
    await page.goto('/docs/getting-started/');
    await page.locator('header nav button.nav-dropdown-btn:has-text("Docs")').click();
    const links = await page
      .locator('.nav-dropdown-panel:visible a[data-docs-group]')
      .evaluateAll((els) =>
        els.map((e) => [e.getAttribute('data-docs-group')!, e.getAttribute('href')!] as const),
      );
    expect(links.length).toBeGreaterThanOrEqual(6);
    // "Start here" opens its first guide directly; the others open their
    // section of the hub.
    expect(links.find(([id]) => id === 'start-here')?.[1]).toBe('/docs/getting-started/');
    await page.goto('/docs/');
    for (const [id, href] of links) {
      if (id !== 'start-here') expect(href).toBe(`/docs/#${id}`);
      expect(await page.locator(`#doc-content [id="${id}"] a`).count(), id).toBeGreaterThan(0);
    }
  });

  test('Docs panel fits one 1024x800 screen in three columns', async ({ page }) => {
    await page.setViewportSize({ width: 1024, height: 800 });
    await page.goto('/');
    await page.locator('header nav button.nav-dropdown-btn:has-text("Docs")').click();
    const box = page.locator('.nav-dropdown-panel:visible .nav-panel-box');
    const fits = await box.evaluate((e) => e.scrollHeight <= e.clientHeight);
    expect(fits, 'panel content fits without scrolling').toBe(true);
    const cols = await box
      .locator('a[data-docs-group]')
      .evaluateAll(
        (els) => new Set(els.map((e) => Math.round(e.getBoundingClientRect().left))).size,
      );
    expect(cols).toBe(3);
  });

  test('phone menu opens the Docs section of a page the menu does not list', async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/docs/filters/rewrite_images/');
    await page.locator('#mobile-menu-btn').click();
    await expect(page.locator('#mobile-menu > details').first()).toHaveAttribute('open', '');
    await expect(page.locator('#mobile-menu a[href="/docs/#filters"]')).toHaveAttribute(
      'aria-current',
      'true',
    );
  });

  test('phone menu keeps Support closed on the pricing page', async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/pricing/');
    await page.locator('#mobile-menu-btn').click();
    await expect(page.locator('#mobile-menu details[open]')).toHaveCount(0);
  });

  test('Product dropdown holds Rule packs and Platform', async ({ page }) => {
    await page.goto('/');
    await page.locator('header nav button.nav-dropdown-btn:has-text("Product")').click();
    const panel = page.locator('.nav-dropdown-panel:visible');
    const packs = panel.locator('a[href="/packs/"]');
    await expect(packs).toHaveAttribute('data-umami-event', 'nav-packs');
    await expect(panel.locator('a[href="/platform/"]')).toBeVisible();
    await packs.click();
    await expect(page).toHaveURL('/packs/');
    await expect(
      page.locator('header nav button.nav-dropdown-btn:has-text("Product")'),
    ).toHaveClass(/nav-item-active/);
  });

  test('Docs dropdown: active state and aria-current', async ({ page }) => {
    await page.goto('/docs/cache-modes/');
    const btn = page.locator('header nav button.nav-dropdown-btn:has-text("Docs")');
    await expect(btn).toHaveClass(/nav-item-active/);
    await btn.click();
    const panel = page.locator('.nav-dropdown-panel:visible');
    // The page's group is marked as the current location.
    await expect(panel.locator('a[href="/docs/#configure"]')).toHaveAttribute(
      'aria-current',
      'true',
    );
    await expect(panel.locator('a[aria-current]')).toHaveCount(1);
    await expect(panel.locator('a[href="/docs/"]')).not.toHaveAttribute('aria-current', 'page');
  });

  test('Docs dropdown is keyboard operable', async ({ page }) => {
    await page.goto('/');
    const btn = page.locator('header nav button.nav-dropdown-btn:has-text("Docs")');
    await btn.focus();
    await page.keyboard.press('ArrowDown');
    const panel = page.locator('.nav-dropdown-panel:visible');
    await expect(panel).toBeVisible();
    await expect(panel.locator('a').first()).toBeFocused();
    await page.keyboard.press('Escape');
    await expect(panel).toBeHidden();
    await expect(btn).toBeFocused();
    await expect(btn).toHaveAttribute('aria-expanded', 'false');
    // Enter and Space on an open button toggle it closed.
    await page.keyboard.press('Enter');
    await expect(panel).toBeVisible();
    await btn.focus();
    await page.keyboard.press('Enter');
    await expect(panel).toBeHidden();
    await expect(btn).toHaveAttribute('aria-expanded', 'false');
  });

  test('Docs panel fits a short 1024x700 viewport and scrolls inside itself', async ({ page }) => {
    await page.setViewportSize({ width: 1024, height: 700 });
    await page.goto('/');
    await page.locator('header nav button.nav-dropdown-btn:has-text("Docs")').click();
    const box = await page.locator('.nav-dropdown-panel:visible .nav-panel-box').boundingBox();
    expect(box!.y + box!.height).toBeLessThanOrEqual(700);
  });

  test('mobile Docs menu opens on a docs page and marks its group', async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/docs/cache-modes/');
    await page.locator('#mobile-menu-btn').click();
    const open = page.locator('#mobile-menu details[open]');
    await expect(open).toHaveCount(1);
    await expect(open.locator('summary').first()).toContainText('Docs');
    const group = open.locator('a[href="/docs/#configure"]');
    await expect(group).toBeVisible();
    await expect(group).toHaveAttribute('aria-current', 'true');
  });

  test('phone menu: every group is a closed accordion on a page outside them', async ({ page }) => {
    await page.setViewportSize({ width: 390, height: 844 });
    await page.goto('/');
    await page.locator('#mobile-menu-btn').click();
    const menu = page.locator('#mobile-menu');
    const groups = menu.locator(':scope > details');
    expect((await groups.locator(':scope > summary').allInnerTexts()).map((t) => t.trim())).toEqual(
      ['DOCS', 'TOOLS', 'SUPPORT', 'PRODUCT'],
    );
    await expect(menu.locator('details[open]')).toHaveCount(0);
    // Download, then Pricing, first; GitHub last.
    const rows = menu.locator(':scope > a');
    await expect(rows.nth(0)).toHaveAttribute('href', '/download/');
    await expect(rows.nth(1)).toHaveAttribute('href', '/pricing/');
    await expect(rows.last()).toHaveAttribute('href', 'https://github.com/We-Amp/mod_pagespeed');
    // The closed menu fits a phone screen without scrolling.
    const box = await menu.boundingBox();
    expect(box!.height).toBeLessThanOrEqual(844 - 64);
  });

  test('mobile Product group is open on a product page', async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/features/');
    await page.locator('#mobile-menu-btn').click();
    const open = page.locator('#mobile-menu details[open]');
    await expect(open).toHaveCount(1);
    await expect(open.locator('summary')).toContainText('Product');
  });

  test('mobile Tools group is open on a tool page', async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/calculator/');
    await page.locator('#mobile-menu-btn').click();
    const open = page.locator('#mobile-menu details[open]');
    await expect(open).toHaveCount(1);
    await expect(open.locator('summary')).toContainText('Tools');
  });

  for (const width of [1024, 1280, 1440]) {
    test(`Docs panel stays inside the viewport at ${width}`, async ({ page }) => {
      await page.setViewportSize({ width, height: 800 });
      await page.goto('/');
      await page.locator('header nav button.nav-dropdown-btn:has-text("Docs")').click();
      const box = await page.locator('.nav-dropdown-panel:visible .nav-panel-box').boundingBox();
      expect(box).not.toBeNull();
      expect(box!.x).toBeGreaterThanOrEqual(0);
      expect(box!.x + box!.width).toBeLessThanOrEqual(width);
      expect(box!.y + box!.height).toBeLessThanOrEqual(800);
      const overflow = await page.evaluate(
        () => document.documentElement.scrollWidth - document.documentElement.clientWidth,
      );
      expect(overflow).toBeLessThanOrEqual(0);
    });
  }

  test('an open mobile menu closes when the viewport grows to desktop width', async ({ page }) => {
    await page.setViewportSize({ width: 800, height: 700 });
    await page.goto('/');
    const btn = page.locator('#mobile-menu-btn');
    await btn.click();
    await expect(btn).toHaveAttribute('aria-expanded', 'true');
    await page.setViewportSize({ width: 1100, height: 700 });
    await expect(btn).toHaveAttribute('aria-expanded', 'false');
    await expect(page.locator('#mobile-menu')).toHaveClass(/hidden/);
    await page.setViewportSize({ width: 800, height: 700 });
    await expect(page.locator('#mobile-menu')).toBeHidden();
  });

  test('Tools dropdown names the two lead tools plainly', async ({ page }) => {
    await page.goto('/');
    await page.locator('header nav button.nav-dropdown-btn:has-text("Tools")').click();
    const panel = page.locator('.nav-dropdown-panel:visible');
    await expect(panel.locator('a[href="/ai-readability/"]')).toContainText('AI readability check');
    await expect(panel.locator('a[href="/analyze/"]')).toContainText('PageSpeed analyzer');
    // Existing event names survive the relabel.
    await expect(panel.locator('a[href="/ai-readability/"]')).toHaveAttribute(
      'data-umami-event',
      'nav-ai-readability',
    );
    await expect(panel.locator('a[href="/analyze/"]')).toHaveAttribute(
      'data-umami-event',
      'nav-analyze',
    );
    await expect(panel.locator('a[href="/ai-crawler-cost/"]')).toHaveAttribute(
      'data-umami-event',
      'nav-crawler-cost',
    );
    for (const href of ['/demo/', '/examples/', '/calculator/']) {
      await expect(panel.locator(`a[href="${href}"]`)).toBeVisible();
    }
  });

  test('Tools dropdown lists the live admin console between examples and calculator', async ({
    page,
  }) => {
    await page.goto('/');
    await page.locator('header nav button.nav-dropdown-btn:has-text("Tools")').click();
    const panel = page.locator('.nav-dropdown-panel:visible');
    const labels = (await panel.locator('a span.text-sm').allInnerTexts()).map((t) => t.trim());
    expect(labels).toEqual([
      'AI readability checker',
      'PageSpeed analyzer',
      'AI crawler cost',
      'Examples',
      'Live admin console',
      'Savings calculator',
      'Demo',
    ]);
    const live = panel.locator('a[href="https://we-amp.com/pagespeed_global_admin/"]');
    await expect(live).toContainText('The real console on our own sites');
    await expect(live).toHaveAttribute('data-umami-event', 'nav-live-console');
    // Our own property: same tab.
    await expect(live).not.toHaveAttribute('target', /.+/);
  });

  test('footer Tools lists the live admin console', async ({ page }) => {
    await page.goto('/');
    const footerLinks = (await page.locator('footer a').allInnerTexts()).map((t) => t.trim());
    const i = footerLinks.indexOf('Live admin console');
    expect(i).toBeGreaterThan(footerLinks.indexOf('Examples'));
    expect(i).toBeLessThan(footerLinks.indexOf('Savings calculator'));
    await expect(
      page.locator('footer a[href="https://we-amp.com/pagespeed_global_admin/"]'),
    ).toHaveCount(1);
  });

  test('Support dropdown carries the plans, pricing and three offers as commercial CTAs', async ({
    page,
  }) => {
    await page.goto('/');
    await page.locator('header nav button.nav-dropdown-btn:has-text("Support")').click();
    const panel = page.locator('.nav-dropdown-panel:visible');
    const expected = [
      { href: '/support/', label: 'Support plans', offer: 'support' },
      { href: '/pricing/', label: 'Pricing', offer: 'pricing' },
      { href: '/support/#hardened-builds', label: 'Signed artifacts', offer: 'hardened' },
      { href: '/hosting-partners/', label: 'Hosting partners', offer: 'hosting' },
      { href: 'https://we-amp.com/consulting/', label: 'Consulting', offer: 'consulting' },
    ];
    await expect(panel.locator('a')).toHaveCount(expected.length);
    for (const item of expected) {
      const a = panel.locator(`a[href="${item.href}"]`);
      await expect(a).toContainText(item.label);
      await expect(a).toHaveAttribute('data-umami-event', 'cta_commercial');
      await expect(a).toHaveAttribute('data-umami-event-offer', item.offer);
      await expect(a).toHaveAttribute('data-umami-event-surface', 'nav');
    }
    // Pricing sits directly under the plans and reports its own position.
    const pricing = panel.locator('a').nth(1);
    await expect(pricing).toHaveAttribute('href', '/pricing/');
    await expect(pricing).toContainText('Prices for the three support tiers');
    await expect(pricing).toHaveAttribute('data-umami-event-position', 'nav_support_pricing');
    await panel.locator('a[href="/support/"]').click();
    await expect(page).toHaveURL('/support/');
  });

  test('header has a Pricing link next to search; Sponsor stays in the footer and on the home page', async ({
    page,
  }) => {
    await page.setViewportSize({ width: 1440, height: 900 });
    await page.goto('/');
    const nav = page.locator('header nav');
    const pricing = nav.locator('a[data-umami-event-position="header_pricing"]');
    await expect(pricing).toBeVisible();
    await expect(pricing).toHaveText('Pricing');
    await expect(pricing).toHaveAttribute('href', '/pricing/');
    await expect(pricing).toHaveAttribute('data-umami-event', 'cta_commercial');
    await expect(pricing).toHaveAttribute('data-umami-event-offer', 'pricing');
    await expect(pricing).toHaveAttribute('data-umami-event-surface', 'nav');
    await expect(pricing).not.toHaveAttribute('aria-current', 'page');
    await expect(page.locator('header a[href*="github.com/sponsors"]')).toHaveCount(0);
    await expect(page.locator('footer a[href="https://github.com/sponsors/We-Amp"]')).toBeVisible();
    await expect(page.locator('main a[href="https://github.com/sponsors/We-Amp"]')).toBeVisible();

    await pricing.click();
    await expect(page).toHaveURL('/pricing/');
    await expect(
      page.locator('header nav a[data-umami-event-position="header_pricing"]'),
    ).toHaveAttribute('aria-current', 'page');
  });

  test('header Pricing link shows from 1024 px; the phone menu lists Pricing once, near the top', async ({
    page,
  }) => {
    const pricing = page.locator('header nav a[data-umami-event-position="header_pricing"]');

    // From the desktop header's breakpoint the link is shown, on one line,
    // and the header row does not overflow.
    for (const width of [1024, 1280]) {
      await page.setViewportSize({ width, height: 800 });
      await page.goto('/');
      await expect(pricing).toBeVisible();
      expect((await pricing.boundingBox())!.height).toBeLessThan(40);
      const overflow = await page.evaluate(
        () => document.documentElement.scrollWidth - document.documentElement.clientWidth,
      );
      expect(overflow).toBeLessThanOrEqual(0);
    }

    // On a phone the header link is hidden and the open menu carries exactly
    // one Pricing link, visible without opening a group.
    await page.setViewportSize({ width: 375, height: 667 });
    await expect(pricing).toBeHidden();
    await page.locator('#mobile-menu-btn').click();
    const mobileMenu = page.locator('#mobile-menu');
    await expect(mobileMenu).toBeVisible();
    await expect(mobileMenu.locator('a[href="/pricing/"]')).toHaveCount(1);
    await expect(mobileMenu.locator('a[href="/pricing/"]')).toBeVisible();
    await expect(
      mobileMenu.locator('a[data-umami-event-position="header_pricing_mobile"]'),
    ).toBeVisible();
    await expect(page.locator('header a[href="/pricing/"]:visible')).toHaveCount(1);
  });

  test('header has no separate Message entry; the floating launcher stays', async ({ page }) => {
    await page.goto('/');
    await expect(page.locator('header [data-qm-open]')).toHaveCount(0);
    await expect(page.locator('header').getByText('Message', { exact: true })).toHaveCount(0);
    await expect(page.locator('[data-qm-launcher]')).toBeVisible();
  });

  test('header download CTA links to /download/', async ({ page }) => {
    // Post-audit: the header CTA is a download-first funnel, not "Start Free Trial".
    await page.goto('/');
    const cta = page.locator('header a[data-umami-event="cta_nav_download"]');
    await expect(cta.first()).toHaveAttribute('href', '/download/');
  });

  test('active nav link is highlighted for current page', async ({ page }) => {
    await page.goto('/blog/');
    const desktopNav = page.locator('header nav .lg\\:flex > a[href="/blog/"]').first();
    await expect(desktopNav).toHaveClass(/text-interactive/);
    await expect(desktopNav).toHaveAttribute('aria-current', 'page');
  });

  test('Product dropdown lists features, agent traffic, rule packs, platform, how it works, alternatives and Core Web Vitals', async ({
    page,
  }) => {
    await page.goto('/');
    await page.locator('header nav button.nav-dropdown-btn:has-text("Product")').click();
    const panel = page.locator('.nav-dropdown-panel:visible');
    const hrefs = await panel
      .locator('a')
      .evaluateAll((els) => els.map((el) => el.getAttribute('href')));
    expect(hrefs).toEqual([
      '/features/',
      '/ai-agent-traffic/',
      '/packs/',
      '/platform/',
      '/how-it-works/',
      '/alternatives/',
      '/core-web-vitals/',
    ]);
    await expect(panel.locator('a[href="/features/"]')).toHaveAttribute(
      'data-umami-event',
      'nav-features',
    );
    await expect(panel.locator('a[href="/how-it-works/"]')).toHaveAttribute(
      'data-umami-event',
      'nav-how-it-works',
    );
    await page.goto('/features/');
    await expect(
      page.locator('header nav button.nav-dropdown-btn:has-text("Product")'),
    ).toHaveClass(/nav-item-active/);
  });

  test('footer splits tools from guides and links the PSOL and maintenance pages', async ({
    page,
  }) => {
    await page.goto('/');
    const group = (title: string) =>
      page.locator(`footer div:has(> h2:text-is("${title}")) > ul a`);
    const tools = await group('Tools').evaluateAll((els) =>
      els.map((el) => el.getAttribute('href')),
    );
    expect(tools).toEqual([
      '/ai-readability/',
      '/analyze/',
      '/ai-crawler-cost/',
      '/examples/',
      'https://we-amp.com/pagespeed_global_admin/',
      '/calculator/',
      '/demo/',
    ]);
    const guides = await group('Guides').evaluateAll((els) =>
      els.map((el) => el.getAttribute('href')),
    );
    expect(guides).toEqual([
      '/pagespeed-optimization/',
      '/pagespeed-markers/',
      '/pagespeed-insights/',
      '/wordpress/',
      '/wordpress/speed/',
      '/aspnet-core-performance/',
      '/self-hosted-image-optimization/',
      '/psol/',
    ]);
    const footer = page.locator('footer');
    await expect(footer.locator('a[href="/psol/"]')).toHaveAttribute(
      'data-umami-event',
      'nav-psol-footer',
    );
    await expect(footer.locator('a[href="/ai-crawler-cost/"]')).toHaveAttribute(
      'data-umami-event',
      'nav-crawler-cost-footer',
    );
    const maintained = footer.locator('a[href="/mod-pagespeed-still-maintained/"]');
    await expect(maintained).toHaveText('Is it still maintained?');
    await expect(maintained).toHaveAttribute('data-umami-event', 'nav-still-maintained-footer');
  });

  test('landing pages end with a Related block; other pages have none', async ({ page }) => {
    await page.goto('/psol/');
    const related = page.locator('main nav[data-related]');
    await expect(related.getByRole('heading', { name: 'Related' })).toBeVisible();
    // The links of the list; the heading's own text links to the heading.
    const hrefs = await related
      .locator('li a')
      .evaluateAll((els) => els.map((el) => el.getAttribute('href')));
    expect(hrefs).toEqual([
      '/how-it-works/',
      '/mod-pagespeed-still-maintained/',
      '/docs/upgrade/',
      '/pagespeed-optimization/',
    ]);
    await expect(related.locator('li a').first()).toHaveAttribute(
      'data-umami-event',
      'nav-related',
    );
    await expect(related.locator('li a').first()).toHaveAttribute(
      'data-umami-event-position',
      'how_it_works',
    );
    await page.goto('/core-web-vitals/lcp/');
    await expect(page.locator('nav[data-related]')).toHaveCount(0);
    for (const href of ['/core-web-vitals/cls/', '/core-web-vitals/inp/']) {
      await expect(
        page.locator(`main section:has(p:text-is("See also:")) a[href="${href}"]`),
      ).toHaveCount(1);
    }
    await page.goto('/');
    await expect(page.locator('nav[data-related]')).toHaveCount(0);
  });

  test('footer has five groups plus Legal', async ({ page }) => {
    await page.goto('/');
    // Group headings are the labels directly above each link list.
    const headings = await page.locator('footer h2:has(+ ul)').allInnerTexts();
    expect(headings.map((h) => h.trim().toLowerCase())).toEqual([
      'product',
      'install and docs',
      'tools',
      'guides',
      'support and company',
      'legal',
    ]);
  });

  test('footer carries the support and company links', async ({ page }) => {
    await page.goto('/');
    const footer = page.locator('footer');
    for (const href of [
      '/support/',
      '/pricing/',
      '/hosting-partners/',
      'https://we-amp.com/consulting/',
      '/contact/',
      '/security/',
      '/docs/release-notes/',
      '/about/',
    ]) {
      await expect(footer.locator(`a[href="${href}"]`).first(), href).toBeVisible();
    }
    await expect(footer.locator('a[href="/support/"]')).toHaveAttribute(
      'data-umami-event',
      'cta_commercial',
    );
    await expect(footer.locator('a[href="/support/"]')).toHaveAttribute(
      'data-umami-event-surface',
      'footer',
    );
  });

  test('footer Product, docs and tools links are present', async ({ page }) => {
    await page.goto('/');
    const footer = page.locator('footer');
    for (const href of [
      '/features/',
      '/download/',
      '/docs/',
      '/docs/getting-started/',
      '/docs/aspnet-getting-started/',
      '/demo/',
      '/calculator/',
      '/license/',
      '/terms/',
    ]) {
      await expect(footer.locator(`a[href="${href}"]`).first(), href).toBeVisible();
    }
    // Existing event names survive the regroup.
    await expect(footer.locator('a[href="/download/"]')).toHaveAttribute(
      'data-umami-event',
      'cta_footer_download',
    );
    await expect(footer.locator('a[href="/analyze/"]')).toHaveAttribute(
      'data-umami-event',
      'nav-analyze-footer',
    );
    await expect(footer.locator('a[href="/docs/upgrade/"]')).toHaveText('Upgrade');
    await expect(footer.locator('a[href="/docs/migrating-to-2-1/"]')).toHaveCount(0);
    await expect(footer.locator('a[href="/1.1/"]')).toHaveCount(0);
    await expect(footer.locator('a[href="/1.1/docs/"]')).toHaveCount(0);
  });

  test('footer contains copyright notice with current year', async ({ page }) => {
    await page.goto('/');
    const year = new Date().getFullYear().toString();
    await expect(page.locator('footer')).toContainText(year);
    await expect(page.locator('footer')).toContainText('We-Amp B.V.');
  });

  test('skip-to-content link targets main content', async ({ page }) => {
    await page.goto('/');
    const skipLink = page.locator('a[href="#main-content"]');
    await expect(skipLink).toBeAttached();
    const mainContent = page.locator('#main-content');
    await expect(mainContent).toBeAttached();
  });

  test('mobile menu is hidden on desktop', async ({ page }) => {
    await page.goto('/');
    const mobileMenu = page.locator('#mobile-menu');
    await expect(mobileMenu).toBeHidden();
  });

  test('mobile menu toggles on hamburger click', async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/');
    const btn = page.locator('#mobile-menu-btn');
    const menu = page.locator('#mobile-menu');

    await expect(menu).toBeHidden();
    await expect(btn).toHaveAttribute('aria-expanded', 'false');

    await btn.click();
    await expect(menu).toBeVisible();
    await expect(btn).toHaveAttribute('aria-expanded', 'true');

    await btn.click();
    await expect(menu).toBeHidden();
    await expect(btn).toHaveAttribute('aria-expanded', 'false');
  });

  test('mobile menu links navigate correctly', async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/');
    await page.locator('#mobile-menu-btn').click();

    const mobileMenu = page.locator('#mobile-menu');
    await expect(mobileMenu).toBeVisible();

    // Same groups as the desktop nav; the Support group keeps its commercial
    // events (position tagged for mobile).
    // Pricing is listed once, as its own row; the menu has no Sponsor entry.
    const pricing = mobileMenu.locator('a[href="/pricing/"]');
    await expect(pricing).toHaveCount(1);
    await expect(pricing).toBeVisible();
    await expect(pricing).toHaveAttribute('data-umami-event', 'cta_commercial');
    await expect(pricing).toHaveAttribute('data-umami-event-position', 'header_pricing_mobile');
    await expect(mobileMenu.locator('a[href*="github.com/sponsors"]')).toHaveCount(0);
    await expect(mobileMenu.locator('a').last()).toHaveAttribute(
      'href',
      'https://github.com/We-Amp/mod_pagespeed',
    );
    await mobileMenu.locator('summary', { hasText: 'Support' }).click();
    const support = mobileMenu.locator('a[href="/support/"]');
    await expect(support).toHaveAttribute('data-umami-event', 'cta_commercial');
    await expect(support).toHaveAttribute('data-umami-event-position', 'support_plans_mobile');
    for (const href of [
      '/support/#hardened-builds',
      '/hosting-partners/',
      'https://we-amp.com/consulting/',
    ]) {
      await expect(mobileMenu.locator(`a[href="${href}"]`), href).toBeVisible();
    }

    // The download button is the first link of the menu.
    await expect(mobileMenu.locator('a').first()).toHaveAttribute('href', '/download/');
    await expect(mobileMenu.locator('a').first()).toHaveAttribute(
      'data-umami-event',
      'cta_nav_download_mobile',
    );

    // Tools start collapsed behind their label and open on a tap.
    const tools = mobileMenu.locator('details', { hasText: 'Tools' });
    await expect(tools).not.toHaveAttribute('open', '');
    await expect(tools.locator('a[href="/analyze/"]')).toBeHidden();
    await tools.locator('summary').click();
    for (const href of ['/ai-readability/', '/analyze/']) {
      await expect(tools.locator(`a[href="${href}"]`), href).toBeVisible();
    }
    await expect(mobileMenu.locator('[data-qm-open]')).toHaveCount(0);

    // Product starts collapsed the same way.
    const product = mobileMenu.locator('details').filter({
      has: page.locator('summary', { hasText: /^\s*Product\s*$/ }),
    });
    await expect(product).not.toHaveAttribute('open', '');
    await expect(product.locator('a[href="/features/"]')).toBeHidden();
    await product.locator('summary').click();
    for (const href of ['/features/', '/how-it-works/', '/alternatives/', '/core-web-vitals/']) {
      await expect(product.locator(`a[href="${href}"]`), href).toBeVisible();
    }

    await expect(product.locator('a[href="/packs/"]')).toContainText('Rule packs');

    // Docs: a group like the others, holding the home link and one link per
    // docs sidebar group.
    const docs = mobileMenu.locator(':scope > details').first();
    await docs.locator(':scope > summary').click();
    await expect(mobileMenu.locator('a[href="/docs/"]')).toContainText('Docs home');
    await expect(docs.locator('details')).toHaveCount(0);
    await expect(docs.locator('a[href="/docs/#install"]')).toBeVisible();
    await expect(docs.locator('a[data-docs-group]')).toHaveCount(
      await page
        .locator('header .nav-dropdown-panel')
        .first()
        .locator('a[data-docs-group]')
        .count(),
    );

    await mobileMenu.locator('a[href="/docs/"]').click();
    await expect(page).toHaveURL('/docs/');
  });

  test('the open mobile menu is modal: page behind is inert, scroll is locked, Tab stays inside', async ({
    page,
  }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/');
    const btn = page.locator('#mobile-menu-btn');
    await btn.click();
    await expect(page.locator('#mobile-menu')).toBeVisible();

    await expect(page.locator('main')).toHaveAttribute('inert', '');
    await expect(page.locator('footer[data-site-footer]')).toHaveAttribute('inert', '');
    await expect(page.locator('[data-ui="telemetry-strip"]')).toHaveAttribute('inert', '');
    expect(await page.evaluate(() => getComputedStyle(document.documentElement).overflow)).toBe(
      'hidden',
    );

    // Tab forwards and backwards: focus never leaves the header.
    for (const key of [...Array<string>(30).fill('Tab'), ...Array<string>(30).fill('Shift+Tab')]) {
      await page.keyboard.press(key);
      const inHeader = await page.evaluate(
        () => !!document.activeElement && !!document.activeElement.closest('header'),
      );
      expect(inHeader, `focus left the header after ${key}`).toBe(true);
    }

    await page.keyboard.press('Escape');
    await expect(page.locator('main')).not.toHaveAttribute('inert', '');
    await expect(page.locator('footer[data-site-footer]')).not.toHaveAttribute('inert', '');
    await expect(page.locator('[data-ui="telemetry-strip"]')).not.toHaveAttribute('inert', '');
    expect(await page.evaluate(() => getComputedStyle(document.documentElement).overflow)).not.toBe(
      'hidden',
    );
    await expect(btn).toBeFocused();
  });

  test('Tab works inside the search dialog opened while the mobile menu is open', async ({
    page,
  }) => {
    await page.setViewportSize({ width: 375, height: 700 });
    await page.goto('/');
    await page.locator('#mobile-menu-btn').click();
    await page.keyboard.press('Control+k');
    const dialog = page.locator('dialog[open]');
    await expect(dialog).toBeVisible();
    // The menu's Tab trap must stand aside while the dialog is open: Tab moves on
    // normally (it used to be swallowed) and never jumps to the header behind it.
    const before = await page.evaluate(() => document.activeElement?.outerHTML.slice(0, 80));
    await page.keyboard.press('Tab');
    const after = await page.evaluate(() => document.activeElement?.outerHTML.slice(0, 80));
    expect(after, 'Tab did not move focus inside the dialog').not.toBe(before);
    expect(await page.evaluate(() => !!document.activeElement?.closest('body > header'))).toBe(
      false,
    );
  });

  test('the header search button advertises its shortcuts', async ({ page }) => {
    await page.setViewportSize({ width: 1100, height: 700 });
    await page.goto('/');
    const search = page.locator('header [data-search-open][title]');
    await expect(search).toHaveAttribute('title', 'Search (/)');
    await expect(search).toHaveAttribute('aria-keyshortcuts', '/ Control+K Meta+K');
  });

  test('mobile menu icon toggles between open and close', async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/');
    const openIcon = page.locator('#menu-icon-open');
    const closeIcon = page.locator('#menu-icon-close');

    await expect(openIcon).toBeVisible();
    await expect(closeIcon).toBeHidden();

    await page.locator('#mobile-menu-btn').click();

    await expect(openIcon).toBeHidden();
    await expect(closeIcon).toBeVisible();
  });
});

test.describe('Site search', () => {
  test('header search button opens the dialog; Escape closes it and returns focus', async ({
    page,
  }) => {
    await page.goto('/');
    const button = page.locator('header button[data-search-open]:has-text("Search")');
    await expect(button).toBeVisible();
    await expect(button).toHaveAttribute('aria-haspopup', 'dialog');
    const dialog = page.locator('dialog#site-search');
    await expect(dialog).toBeHidden();

    await button.click();
    await expect(dialog).toBeVisible();
    await expect(dialog).toHaveAttribute('open', '');
    // The dev server has no Pagefind index; the dialog must say so rather than
    // fail silently (the production build writes /pagefind/v<version>/ at build time).
    await expect(dialog.locator('#site-search-status')).toContainText(/search/i);

    await page.keyboard.press('Escape');
    await expect(dialog).toBeHidden();
    await expect(button).toBeFocused();
  });

  test('"/" and Ctrl/Cmd+K open the search dialog', async ({ page }) => {
    await page.goto('/pricing/');
    const dialog = page.locator('dialog#site-search');
    await page.keyboard.press('/');
    await expect(dialog).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(dialog).toBeHidden();

    await page.keyboard.press('Control+k');
    await expect(dialog).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(dialog).toBeHidden();
  });

  test('mobile header has an icon-only search button', async ({ page }) => {
    await page.setViewportSize({ width: 375, height: 667 });
    await page.goto('/');
    const button = page.locator('header button[data-search-open][aria-label="Search"]');
    await expect(button).toBeVisible();
    await button.click();
    await expect(page.locator('dialog#site-search')).toBeVisible();
  });
});
