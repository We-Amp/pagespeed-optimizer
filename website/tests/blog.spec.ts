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

  test('blog index topic chips link to tag pages', async ({ page }) => {
    await page.goto('/blog/');
    const topics = page.getByRole('navigation', { name: 'Blog topics' });
    await expect(topics.getByRole('link', { name: /^All posts/ })).toHaveAttribute(
      'aria-current',
      'page',
    );
    const nginx = topics.getByRole('link', { name: /^nginx \d+$/ });
    await expect(nginx).toHaveAttribute('href', '/blog/tag/nginx/');
    await nginx.click();
    await expect(page).toHaveURL(/\/blog\/tag\/nginx\/$/);
    await expect(page.locator('main h1')).toHaveText('Posts tagged nginx');
    await expect(
      page.getByRole('navigation', { name: 'Blog topics' }).getByRole('link', { name: /^nginx/ }),
    ).toHaveAttribute('aria-current', 'page');
    // The page lists only the posts that carry the tag, and is not indexed.
    const count = await page.locator('main article').count();
    const label = await topics.getByRole('link', { name: /^nginx/ }).textContent();
    expect(label).toContain(String(count));
    await expect(page.locator('meta[name="robots"]')).toHaveAttribute('content', /noindex/);
  });

  test('post tags link to their tag pages', async ({ page }) => {
    await page.goto('/blog/critical-css-heuristics/');
    const tags = page.getByRole('group', { name: 'Tags' }).getByRole('link');
    expect(await tags.count()).toBeGreaterThan(0);
    const first = tags.first();
    const tag = (await first.textContent())!.trim();
    await expect(first).toHaveAttribute('href', `/blog/tag/${tag}/`);
    await first.click();
    await expect(page.locator(`main a[href="/blog/critical-css-heuristics/"]`)).toBeAttached();
  });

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

// Blog index thumbnails: only a post with its own coverImage shows one (the
// generated title cards repeat the title), sized and boxed so it causes no
// layout shift, with alt text from the post.
test.describe('Blog index thumbnails', () => {
  test('only posts with their own cover image show a thumbnail', async ({ page }) => {
    await page.goto('/blog/');
    const thumbs = page.locator('main article img[data-blog-card-thumb]');
    await expect(thumbs).toHaveCount(1);
    await expect(page.locator('main img[src*="/og-cards/"]')).toHaveCount(0);
    const thumb = page.locator(
      'main article:has(a[href="/blog/economics-of-image-optimization/"]) img[data-blog-card-thumb]',
    );
    await expect(thumb).toHaveAttribute(
      'src',
      '/images/economics-of-image-optimization-card-384.webp',
    );
    await expect(thumb).toHaveAttribute('width', '384');
    await expect(thumb).toHaveAttribute('height', '202');
    await expect(thumb).toHaveAttribute('loading', /^(lazy|eager)$/);
    const alt = await thumb.getAttribute('alt');
    expect(alt).toMatch(/^Chart of monthly cost/);
    const box = await thumb.boundingBox();
    expect(Math.round((box!.width / box!.height) * 100) / 100).toBeCloseTo(1.9, 1);
  });

  test('the cover thumbnail is a small 384x202 WebP', async ({ request }) => {
    const res = await request.get('/images/economics-of-image-optimization-card-384.webp');
    expect(res.status()).toBe(200);
    const body = await res.body();
    expect(body.subarray(0, 4).toString('ascii')).toBe('RIFF');
    expect(body.subarray(8, 12).toString('ascii')).toBe('WEBP');
    expect(body.length).toBeLessThan(12000);
  });

  test('the thumbnail causes no layout shift while it loads', async ({ page }) => {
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
    // Delay the image so the page lays out before it arrives.
    await page.route('**/images/economics-of-image-optimization-card*', async (route) => {
      await new Promise((r) => setTimeout(r, 400));
      await route.continue();
    });
    for (const width of [375, 1280]) {
      await page.setViewportSize({ width, height: 900 });
      await page.goto('/blog/', { waitUntil: 'load' });
      await page
        .locator('main article:has(a[href="/blog/economics-of-image-optimization/"])')
        .scrollIntoViewIfNeeded();
      await page.waitForTimeout(1200);
      const shift = await page.evaluate(
        () => (window as unknown as { __thumbShift: number }).__thumbShift,
      );
      expect(shift, `layout shift at ${width}px`).toBeLessThan(0.01);
    }
  });
});
