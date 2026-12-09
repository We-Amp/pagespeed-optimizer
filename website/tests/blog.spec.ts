// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { test, expect } from '@playwright/test';

const blogPosts = [
  'why-i-rebuilt-mod-pagespeed',
  'migrating-from-1x',
  'critical-css-heuristics',
  'economics-of-image-optimization',
  'save-data-bandwidth',
  'viewport-aware-image-optimization',
  'benchmarking-real-numbers',
  'aspnet-core-middleware',
];

test.describe('Blog', () => {
  test('blog index lists all posts', async ({ page }) => {
    await page.goto('/blog/');
    // Each post should have a link
    for (const slug of blogPosts) {
      await expect(page.locator(`a[href="/blog/${slug}/"]`).first()).toBeAttached();
    }
  });

  test('blog index has correct page title', async ({ page }) => {
    await page.goto('/blog/');
    await expect(page).toHaveTitle(/Blog/i);
  });

  test('blog index shows publication dates', async ({ page }) => {
    await page.goto('/blog/');
    const times = page.locator('time[datetime]');
    expect(await times.count()).toBeGreaterThanOrEqual(blogPosts.length);
  });

  for (const slug of blogPosts) {
    test(`blog post "${slug}" renders`, async ({ page }) => {
      await page.goto(`/blog/${slug}/`);
      // Post should have a title (h1)
      const h1 = page.locator('main h1').first();
      await expect(h1).toBeVisible();
      const title = await h1.textContent();
      expect(title!.trim().length).toBeGreaterThan(0);
    });
  }

  test('blog post page has BaseLayout', async ({ page }) => {
    await page.goto('/blog/why-i-rebuilt-mod-pagespeed/');
    await expect(page.locator('header nav')).toBeVisible();
    await expect(page.getByRole('contentinfo')).toBeVisible();
  });

  test('a fix post links to the install cards for its servers', async ({ page }) => {
    await page.goto('/blog/fix-lcp-wordpress-2026/');
    const links = page.locator('[data-blog-install-links] a');
    await expect(links).toHaveCount(2);
    await expect(links.nth(0)).toHaveAttribute('href', '/download/#apache');
    await expect(links.nth(0)).toHaveAttribute(
      'data-umami-event',
      'cta_blog_bottom_platform_apache',
    );
    await expect(links.nth(0)).toHaveAccessibleName('Install on Apache');
    await expect(links.nth(1)).toHaveAttribute('href', '/download/#nginx');
    await expect(links.nth(1)).toHaveAttribute(
      'data-umami-event',
      'cta_blog_bottom_platform_nginx',
    );

    await page.goto('/blog/fix-cls-nginx-2026/');
    await expect(links).toHaveCount(1);
    await expect(links.first()).toHaveAttribute('href', '/download/#nginx');
  });

  test('an ASP.NET Core fix post links to the ASP.NET Core card', async ({ page }) => {
    for (const slug of [
      'fix-lcp-aspnet-core-2026',
      'fix-cls-aspnet-core-2026',
      'fix-inp-aspnet-core-2026',
    ]) {
      await page.goto(`/blog/${slug}/`);
      const block = page.locator('[data-blog-install-links]');
      await expect(block).toContainText('Install the middleware this guide configures:');
      const links = block.locator('a');
      await expect(links).toHaveCount(1);
      await expect(links.first()).toHaveAttribute('href', '/download/#aspnet-core');
      await expect(links.first()).toHaveAttribute(
        'data-umami-event',
        'cta_blog_bottom_platform_aspnet',
      );
      await expect(links.first()).toHaveAccessibleName('Install on ASP.NET Core');
    }
  });

  test('other posts carry no extra install links', async ({ page }) => {
    await page.goto('/blog/why-i-rebuilt-mod-pagespeed/');
    await expect(page.locator('[data-blog-install-links]')).toHaveCount(0);
  });

  test('blog post page has publication date', async ({ page }) => {
    await page.goto('/blog/why-i-rebuilt-mod-pagespeed/');
    await expect(page.locator('time[datetime]')).toBeAttached();
  });

  // Regression guard for the GSC sanity-check finding: every blog post used
  // to share /og-default.png as its og:image + JSON-LD image, which weakened
  // social snippets and Discover surfacing. The build-time title-card
  // generator (`scripts/generate-title-cards.mjs`) now writes per-post PNGs
  // to /og-cards/{slug}.png. Assert two posts advertise DISTINCT images, and
  // that neither falls back to the default — if the generator silently
  // breaks or the renderer regresses, this test catches it.
  test('blog posts advertise distinct per-post og:image', async ({ page }) => {
    await page.goto('/blog/why-i-rebuilt-mod-pagespeed/');
    const a = await page.locator('meta[property="og:image"]').first().getAttribute('content');

    await page.goto('/blog/migrating-from-1x/');
    const b = await page.locator('meta[property="og:image"]').first().getAttribute('content');

    expect(a).toBeTruthy();
    expect(b).toBeTruthy();
    expect(a).not.toBe(b);
    expect(a).not.toMatch(/og-default\.png(\?|$)/);
    expect(b).not.toMatch(/og-default\.png(\?|$)/);
    // Cards carry a `?v=` cache-busting query, so match the filename, not EOL.
    expect(a).toMatch(/\/og-cards\/why-i-rebuilt-mod-pagespeed\.png(\?|$)/);
    expect(b).toMatch(/\/og-cards\/migrating-from-1x\.png(\?|$)/);
  });

  // The chart lightbox (cyclone-cache benchmark post) is an aria-modal dialog:
  // Tab must stay inside it while it is open, and closing returns focus to
  // the button that opened it.
  test.describe('chart lightbox', () => {
    const post = '/blog/cyclone-cache-vs-file-cache-benchmark/';

    test('traps Tab inside while open, Escape closes and restores focus', async ({ page }) => {
      await page.goto(post);
      const zoom = page.locator('.cyc-zoom').first();
      await zoom.scrollIntoViewIfNeeded();
      await zoom.click();
      const lb = page.locator('#cyc-lightbox');
      await expect(lb).toBeVisible();
      await expect(page.locator('.cyc-lb-close')).toBeFocused();

      const focusInside = () =>
        page.evaluate(() => {
          const el = document.activeElement;
          return Boolean(el && el.closest && el.closest('#cyc-lightbox'));
        });
      for (const key of ['Tab', 'Tab', 'Shift+Tab', 'Shift+Tab']) {
        await page.keyboard.press(key);
        expect(await focusInside()).toBe(true);
      }

      await page.keyboard.press('Escape');
      await expect(lb).toBeHidden();
      await expect(zoom).toBeFocused();
    });

    test('outside click closes the lightbox', async ({ page }) => {
      await page.goto(post);
      const zoom = page.locator('.cyc-zoom').first();
      await zoom.scrollIntoViewIfNeeded();
      await zoom.click();
      const lb = page.locator('#cyc-lightbox');
      await expect(lb).toBeVisible();
      // The backdrop is the dialog element itself; the panel is centred.
      await lb.click({ position: { x: 4, y: 4 } });
      await expect(lb).toBeHidden();
    });
  });
});

test.describe('Blog Markdown twins', () => {
  const post = 'pagespeed-installed-base-2026';

  test('a post advertises its Markdown twin and the server serves it', async ({
    page,
    request,
  }) => {
    await page.goto(`/blog/${post}/`);
    const alternate = page.locator('head link[rel="alternate"][type="text/markdown"]');
    await expect(alternate).toHaveCount(1);
    await expect(alternate).toHaveAttribute('href', `/blog/${post}.md`);

    const res = await request.get(`/blog/${post}.md`);
    expect(res.status()).toBe(200);
    expect(res.headers()['content-type']).toMatch(/^text\/markdown/);
    const body = await res.text();
    expect(body).toMatch(/^# The state of the PageSpeed installed base, 2026\n/);
    expect(body).toContain(`Canonical URL: https://modpagespeed.com/blog/${post}/`);
    expect(body).not.toContain('<svg');
  });

  test('an unknown post has no Markdown twin', async ({ request }) => {
    const res = await request.get('/blog/no-such-post.md');
    expect(res.status()).toBe(404);
  });
});

// Blog index thumbnails: each post card shows its social card as a small,
// sized, lazily loaded WebP whose URL carries the card's ?v= hash.
test.describe('Blog index thumbnails', () => {
  test('every card has a sized, decorative thumbnail; all but the first two are lazy', async ({
    page,
  }) => {
    await page.goto('/blog/');
    const cards = page.locator('main article');
    const thumbs = page.locator('main article img[data-blog-card-thumb]');
    const n = await cards.count();
    expect(n).toBeGreaterThan(10);
    await expect(thumbs).toHaveCount(n);
    const attrs = await thumbs.evaluateAll((imgs) =>
      imgs.map((img) => ({
        src: img.getAttribute('src') ?? '',
        alt: img.getAttribute('alt'),
        width: img.getAttribute('width'),
        height: img.getAttribute('height'),
        loading: img.getAttribute('loading'),
      })),
    );
    attrs.forEach((a, i) => {
      expect(a.alt, a.src).toBe('');
      expect(a.width, a.src).toBe('384');
      expect(a.height, a.src).toBe('202');
      expect(a.loading, a.src).toBe(i < 2 ? 'eager' : 'lazy');
    });
    const generated = attrs.filter((a) => a.src.startsWith('/og-cards/thumbs/'));
    expect(generated.length).toBeGreaterThan(n - 3);
    for (const a of generated)
      expect(a.src).toMatch(/^\/og-cards\/thumbs\/[\w-]+\.webp\?v=[0-9a-f]{8}$/);
  });

  test('a thumbnail and its post card share the ?v= hash; the thumbnail is a 384x202 WebP', async ({
    page,
    request,
  }) => {
    const slug = 'why-i-rebuilt-mod-pagespeed';
    await page.goto('/blog/');
    const src = await page
      .locator(`main article:has(a[href="/blog/${slug}/"]) img[data-blog-card-thumb]`)
      .getAttribute('src');
    await page.goto(`/blog/${slug}/`);
    const og = await page.locator('meta[property="og:image"]').getAttribute('content');
    const v = new URL(og!).searchParams.get('v');
    expect(v).toMatch(/^[0-9a-f]{8}$/);
    expect(src).toBe(`/og-cards/thumbs/${slug}.webp?v=${v}`);
    const res = await request.get(src!);
    expect(res.status()).toBe(200);
    const body = await res.body();
    expect(body.subarray(0, 4).toString('ascii')).toBe('RIFF');
    expect(body.subarray(8, 12).toString('ascii')).toBe('WEBP');
    expect(body.length).toBeLessThan(12000);
  });

  test('the thumbnails cause no layout shift while they load', async ({ page }) => {
    await page.addInitScript(() => {
      const w = window as unknown as { __thumbShift: number };
      w.__thumbShift = 0;
      new PerformanceObserver((list) => {
        for (const entry of list.getEntries()) {
          const shift = entry as unknown as { value: number; hadRecentInput: boolean };
          if (!shift.hadRecentInput) w.__thumbShift += shift.value;
        }
      }).observe({ type: 'layout-shift', buffered: true });
    });
    // Delay every thumbnail so the page lays out before any of them arrives.
    await page.route('**/og-cards/thumbs/**', async (route) => {
      await new Promise((r) => setTimeout(r, 400));
      await route.continue();
    });
    for (const width of [375, 1280]) {
      await page.setViewportSize({ width, height: 900 });
      await page.goto('/blog/', { waitUntil: 'load' });
      await page.mouse.wheel(0, 3000);
      await page.waitForTimeout(1200);
      const shift = await page.evaluate(
        () => (window as unknown as { __thumbShift: number }).__thumbShift,
      );
      expect(shift, `layout shift at ${width}px`).toBeLessThan(0.01);
    }
  });
});
