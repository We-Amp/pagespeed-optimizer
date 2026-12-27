# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""mod_pagespeed E2E Browser Tests (Playwright).

Headless browser tests verifying that optimized content renders correctly,
JavaScript executes after minification, performance metrics are acceptable,
and cross-browser content negotiation works.

A page that loads is no proof that it was optimized: until the worker is
done, nginx serves the original files.  Tests about optimized content use the
optimized_page fixture or wait for the optimized file, and fail when only the
original came.

Requires Docker Compose services to be running (managed by conftest.py)
and Playwright browsers installed (run_browser_tests.sh handles this).
"""

import time

import pytest
import requests
from common.page_load import load_page
from conftest import NGINX_URL, ORIGIN_URL, image_format_of

PAGE_URL = f"{NGINX_URL}/browser-test.html"
# The files of browser-test.html that the worker makes smaller.
TEXT_FILES = ("style.css", "responsive.css", "app.js", "interactive.js")
IMAGE_FILE = "photo.jpg"
# Long enough for a small, busy runner; short enough that a run in which every
# test waits in vain still ends inside the job's time limit.
OPTIMIZE_TIMEOUT = 60.0


def _load_files(browser, **context_options):
    """Load the test page in a new context (so with an empty browser cache).

    Returns {file name: (Content-Type, X-PageSpeed, Accept, body)}.
    """
    context = browser.new_context(**context_options)
    try:
        page = context.new_page()
        responses = []
        page.on("response", lambda r: responses.append(r))
        load_page(page, PAGE_URL, wait_until="networkidle")
        files = {}
        for r in responses:
            name = r.url.rsplit("/", 1)[-1]
            if name in (*TEXT_FILES, IMAGE_FILE):
                files[name] = (
                    r.headers.get("content-type", "<absent>"),
                    r.headers.get("x-pagespeed", "<absent>"),
                    r.request.all_headers().get("accept", "<absent>"),
                    r.body(),
                )
        return files
    finally:
        context.close()


def _why_not_optimized(files, name, limit):
    """Say what is wrong when the browser did not get an optimized file.

    An image must be a WebP or AVIF, by Content-Type and by its first bytes,
    and every file must be smaller than limit.  Returns None when all is well.
    """
    if name not in files:
        return f"{name}: the browser did not load it"
    content_type, x_pagespeed, accept, body = files[name]
    problem = None
    if name == IMAGE_FILE:
        got = image_format_of(body)
        if got not in ("webp", "avif"):
            problem = f"still {got}, not WebP or AVIF"
        elif content_type != f"image/{got}":
            problem = f"the file is {got} but its Content-Type says otherwise"
    if problem is None and len(body) >= limit:
        problem = "not smaller"
    if problem is None:
        return None
    return (
        f"{name}: {problem}: {len(body)} bytes, limit {limit}, "
        f"Content-Type: {content_type}, X-PageSpeed: {x_pagespeed}, "
        f"the browser sent Accept: {accept}"
    )


def _wait_until_optimized(browser, names, limits=None, **context_options):
    """Load the page until the browser gets every named file optimized.

    A file must be smaller than the origin's, or than its entry in limits.
    Returns the files of the last load; fails the test after OPTIMIZE_TIMEOUT.
    """
    limits = dict(limits or {})
    for name in names:
        if name not in limits:
            original = requests.get(f"{ORIGIN_URL}/{name}", timeout=5)
            assert original.status_code == 200, f"The origin has no {name}"
            limits[name] = len(original.content)
    deadline = time.time() + OPTIMIZE_TIMEOUT
    while True:
        files = _load_files(browser, **context_options)
        problems = [p for n in names if (p := _why_not_optimized(files, n, limits[n]))]
        if not problems:
            return files
        if time.time() > deadline:
            pytest.fail(
                f"{browser.browser_type.name} got no optimized file within "
                f"{OPTIMIZE_TIMEOUT:.0f} s:\n" + "\n".join(problems)
            )
        time.sleep(2)


@pytest.fixture(scope="module")
def optimized_page(chromium):
    """Wait until Chromium gets all files of the test page optimized."""
    return _wait_until_optimized(chromium, (*TEXT_FILES, IMAGE_FILE))


# ── Group A: Rendering Correctness After Optimization ───────────────


@pytest.mark.usefixtures("optimized_page")
class TestRenderingCorrectness:
    """Verify optimized content renders correctly in a real browser."""

    def test_css_preserves_visual_rendering(self, page):
        """Computed styles match expectations after CSS minification."""
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        # Check that external CSS is applied (font-family from style.css)
        body_font = page.evaluate("window.getComputedStyle(document.body).fontFamily")
        assert "Arial" in body_font or "sans-serif" in body_font, (
            f"Expected Arial/sans-serif font, got: {body_font}"
        )

        # Check inline styles applied (hero background)
        hero_bg = page.evaluate(
            "window.getComputedStyle(document.querySelector('.hero')).backgroundColor"
        )
        # #0066cc = rgb(0, 102, 204)
        assert hero_bg != "" and hero_bg != "rgba(0, 0, 0, 0)", (
            f"Hero background not applied: {hero_bg}"
        )

    def test_images_display_after_transcoding(self, page):
        """Images load and display with correct dimensions after
        transcoding."""
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        # JPEG image loaded
        jpeg_complete = page.evaluate("document.getElementById('img-jpeg').complete")
        jpeg_width = page.evaluate("document.getElementById('img-jpeg').naturalWidth")
        assert jpeg_complete is True, "JPEG image did not complete loading"
        assert jpeg_width > 0, f"JPEG naturalWidth is {jpeg_width}"

    def test_animated_gif_loads(self, page):
        """Animated GIF element loads with correct dimensions."""
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        gif_complete = page.evaluate("document.getElementById('img-gif').complete")
        gif_width = page.evaluate("document.getElementById('img-gif').naturalWidth")
        assert gif_complete is True, "GIF image did not complete loading"
        assert gif_width > 0, f"GIF naturalWidth is {gif_width}"


# ── Group B: JavaScript Execution After Minification ────────────────


@pytest.mark.usefixtures("optimized_page")
class TestJavaScriptExecution:
    """Verify JS works correctly after minification pipeline."""

    def _load_page_with_console(self, page):
        """Load browser-test.html and capture console messages."""
        messages = []
        errors = []
        page.on("console", lambda msg: messages.append(msg))
        page.on("pageerror", lambda exc: errors.append(str(exc)))
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")
        return messages, errors

    def test_no_console_errors(self, page):
        """Zero console.error or pageerror events during page load."""
        messages, errors = self._load_page_with_console(page)
        error_messages = [m for m in messages if m.type == "error"]
        assert len(errors) == 0, f"Page errors: {errors}"
        assert len(error_messages) == 0, (
            f"Console errors: {[m.text for m in error_messages]}"
        )

    def test_init_app_executed(self, page):
        """app.js initApp() ran and logged initialization message."""
        messages, _ = self._load_page_with_console(page)
        texts = [m.text for m in messages]
        assert any("PageSpeed E2E test app initialized" in t for t in texts), (
            f"initApp() message not found in console: {texts}"
        )

    def test_dom_manipulation_works(self, page):
        """interactive.js updated #js-output text content."""
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        output_text = page.text_content("#js-output")
        assert output_text == "JavaScript executed successfully", (
            f"Expected JS output text, got: {output_text!r}"
        )

        js_loaded = page.get_attribute("#js-output", "data-js-loaded")
        assert js_loaded == "true", f"data-js-loaded attribute: {js_loaded!r}"

    def test_event_handlers_work(self, page):
        """Clicking #test-button triggers handler that updates text."""
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        page.click("#test-button")

        button_text = page.text_content("#test-button")
        assert button_text == "Button was clicked", (
            f"Button text after click: {button_text!r}"
        )

        clicked_attr = page.get_attribute("#test-button", "data-clicked")
        assert clicked_attr == "true", f"data-clicked attribute: {clicked_attr!r}"

    def test_dynamic_dom_creation(self, page):
        """interactive.js creates 3 <li> children in #dynamic-list."""
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        count = page.evaluate("document.querySelectorAll('#dynamic-list > li').length")
        assert count == 3, f"Expected 3 dynamic list items, got {count}"

    def test_performance_timing_works(self, page):
        """app.js logs page load timing via performance.now()."""
        messages, _ = self._load_page_with_console(page)
        texts = [m.text for m in messages]
        assert any("Page loaded in" in t and "ms" in t for t in texts), (
            f"Performance timing message not found: {texts}"
        )


# ── Group C: Performance Metrics ────────────────────────────────────


@pytest.mark.usefixtures("optimized_page")
class TestPerformanceMetrics:
    """Verify optimization doesn't degrade performance metrics."""

    def test_fcp_within_bounds(self, page):
        """First Contentful Paint < 5000ms (generous for Docker)."""
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        fcp = page.evaluate("""() => {
            const entries = performance.getEntriesByType('paint');
            const fcp = entries.find(
                e => e.name === 'first-contentful-paint'
            );
            return fcp ? fcp.startTime : null;
        }""")

        if fcp is not None:
            assert fcp < 5000, f"FCP too slow: {fcp:.0f}ms (limit: 5000ms)"

    def test_no_layout_shifts(self, page):
        """CLS < 0.1 (optimization didn't introduce layout shifts)."""
        # Inject PerformanceObserver before navigation
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        cls = page.evaluate("""() => {
            return new Promise(resolve => {
                let clsValue = 0;
                const observer = new PerformanceObserver(list => {
                    for (const entry of list.getEntries()) {
                        if (!entry.hadRecentInput) {
                            clsValue += entry.value;
                        }
                    }
                });
                try {
                    observer.observe({
                        type: 'layout-shift', buffered: true
                    });
                } catch(e) {
                    resolve(0);
                    return;
                }
                // Give time for any pending shifts
                setTimeout(() => {
                    observer.disconnect();
                    resolve(clsValue);
                }, 1000);
            });
        }""")

        assert cls < 0.1, f"CLS too high: {cls} (limit: 0.1)"

    def test_optimized_resources_smaller(self, chromium):
        """CSS, JS and the image are smaller in the browser than at the origin."""
        _wait_until_optimized(chromium, (*TEXT_FILES, IMAGE_FILE))


# ── Group D: Cross-Browser Content Negotiation ─────────────────────


class TestContentNegotiation:
    """Verify image format negotiation works across browser engines."""

    def test_chromium_gets_modern_format(self, chromium):
        """Chromium gets the photo as WebP or AVIF."""
        _wait_until_optimized(chromium, [IMAGE_FILE])

    def test_firefox_gets_modern_format(self, firefox):
        """Firefox gets the photo as WebP or AVIF."""
        _wait_until_optimized(firefox, [IMAGE_FILE])

    def test_webkit_gets_modern_format(self, webkit):
        """WebKit gets the photo as WebP or AVIF."""
        _wait_until_optimized(webkit, [IMAGE_FILE])

    def test_save_data_gets_smaller_image(self, chromium):
        """With Save-Data: on, Chromium gets a smaller WebP or AVIF."""
        normal = _wait_until_optimized(chromium, [IMAGE_FILE])[IMAGE_FILE][-1]
        _wait_until_optimized(
            chromium,
            [IMAGE_FILE],
            limits={IMAGE_FILE: len(normal)},
            extra_http_headers={"Save-Data": "on"},
        )


# ── Group E: Viewport Emulation ─────────────────────────────────────


@pytest.mark.usefixtures("optimized_page")
class TestViewportEmulation:
    """Verify responsive behavior at different viewport sizes."""

    def test_mobile_no_overflow(self, chromium):
        """iPhone viewport (375x667) has no horizontal overflow."""
        context = chromium.new_context(
            viewport={"width": 375, "height": 667},
            user_agent=(
                "Mozilla/5.0 (iPhone; CPU iPhone OS 16_0 like Mac OS X) "
                "AppleWebKit/605.1.15 (KHTML, like Gecko) "
                "Version/16.0 Mobile/15E148 Safari/604.1"
            ),
        )
        page = context.new_page()
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        scroll_width = page.evaluate("document.documentElement.scrollWidth")
        inner_width = page.evaluate("window.innerWidth")
        assert scroll_width <= inner_width, (
            f"Horizontal overflow on mobile: "
            f"scrollWidth={scroll_width} > innerWidth={inner_width}"
        )
        context.close()

    def test_desktop_content_centered(self, chromium):
        """Desktop viewport (1920x1080) has main content <= 1000px.

        style.css sets max-width: 960px with 20px padding on each side,
        so getBoundingClientRect().width includes padding = up to 1000px.
        """
        context = chromium.new_context(viewport={"width": 1920, "height": 1080})
        page = context.new_page()
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        main_width = page.evaluate(
            "document.querySelector('main').getBoundingClientRect().width"
        )
        assert main_width <= 1000, (
            f"Main content too wide on desktop: {main_width}px (max: 1000px)"
        )
        context.close()


# ── Group F: Error Detection ────────────────────────────────────────


@pytest.mark.usefixtures("optimized_page")
class TestErrorDetection:
    """Verify no errors during page load."""

    def test_all_resources_load(self, page):
        """Zero 4xx/5xx responses for sub-resources."""
        failed_requests = []

        def check_response(response):
            if response.status >= 400:
                failed_requests.append(f"{response.status} {response.url}")

        page.on("response", check_response)
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        assert len(failed_requests) == 0, f"Failed resource loads: {failed_requests}"

    def test_no_page_errors(self, page):
        """Zero uncaught exceptions during page load."""
        page_errors = []
        page.on("pageerror", lambda exc: page_errors.append(str(exc)))
        load_page(page, f"{NGINX_URL}/browser-test.html", wait_until="networkidle")

        assert len(page_errors) == 0, f"Uncaught exceptions: {page_errors}"
