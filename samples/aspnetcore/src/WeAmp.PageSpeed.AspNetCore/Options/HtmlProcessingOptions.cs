// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

namespace WeAmp.PageSpeed.AspNetCore;

/// <summary>
/// Configuration for HTML processing features.
/// Supports hot-reload via IOptionsMonitor.
/// </summary>
public sealed class HtmlProcessingOptions
{
    /// <summary>
    /// Enable critical CSS extraction and inlining. Off holds for the first
    /// answer; the page the worker stores can still get critical CSS when a
    /// stylesheet comes after page content.
    /// </summary>
    public bool EnableCriticalCss { get; set; } = true;

    /// <summary>Enable lazy loading for below-the-fold images.</summary>
    public bool EnableLazyLoad { get; set; } = true;

    /// <summary>
    /// Add missing width and height attributes to images. Off by default since
    /// 2.14: a style rule that sets only one of the two stretches an image that
    /// has both attributes. Set to true for sites whose rules with only a width
    /// also have <c>height: auto</c>, and those with only a height
    /// <c>width: auto</c>.
    /// </summary>
    public bool EnableImageDimensions { get; set; } = false;

    /// <summary>Enable LCP image preload hint generation.</summary>
    public bool EnableLcpPreload { get; set; } = true;

    /// <summary>Enable preconnect hints for third-party origins.</summary>
    public bool EnablePreconnect { get; set; } = true;

    /// <summary>Speculation rules for prefetching. Has no effect in this package.</summary>
    public bool EnableSpeculationRules { get; set; } = false;

    /// <summary>
    /// Defer render-blocking stylesheets to non-blocking loading (a
    /// rel="preload" as="style" swap + a CSP-safe external loader served at a content-hashed path under
    /// /pagespeed_static/, e.g. /pagespeed_static/async_css.&lt;hash&gt;.js),
    /// keeping a &lt;noscript&gt; fallback. Requires critical CSS (only fires when
    /// critical CSS was inlined).
    /// Off by default in the in-process middleware (opt-in), because the host
    /// must also serve the loader path. NOTE: the nginx/worker front-end ENABLES
    /// this by default whenever critical CSS is present (disable with
    /// --no-async-css); the C library / ps_html_config_init surface defaults it
    /// off. Enable here for parity with a default nginx deployment.
    /// </summary>
    public bool EnableAsyncCss { get; set; } = false;

    /// <summary>
    /// No longer used; the setting has no effect. The in-process HTML
    /// processing has no script deferral, and the worker the package starts
    /// runs without the browser analysis that script deferral needs. Kept so
    /// existing code and configuration keep compiling and binding.
    /// </summary>
    [Obsolete("Has no effect: the ASP.NET Core middleware does not defer scripts. The setting is ignored.")]
    public bool EnableScriptDeferral { get; set; } = true;

    /// <summary>Default viewport for HTML processing.</summary>
    public PageSpeedViewport Viewport { get; set; } = PageSpeedViewport.Desktop;

    /// <summary>Maximum HTML size to process (bytes). Default: 5 MB.</summary>
    public int MaxHtmlSizeBytes { get; set; } = 5 * 1024 * 1024;

    /// <summary>Maximum CSS size to process (bytes). Default: 2 MB.</summary>
    public int MaxCssSizeBytes { get; set; } = 2 * 1024 * 1024;
}
