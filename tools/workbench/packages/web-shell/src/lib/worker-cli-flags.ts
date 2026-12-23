// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// ---------------------------------------------------------------------------
// The worker's command-line flag for each setting.
//
// cli-flags-worker-parity.test.ts checks this table against the worker's
// argument parser.
// ---------------------------------------------------------------------------

export type WorkerCliFlag =
  /** Takes the value as the next argument; `--flag=value` is refused. */
  | string
  /**
   * Bare flags that switch the setting on or off. A side that is missing is
   * the worker's default and needs no flag.
   */
  | { on?: string; off?: string };

export const WORKER_CLI_FLAGS: Readonly<Record<string, WorkerCliFlag>> = {
  // Image quality
  jpeg_quality: '--jpeg-quality',
  webp_quality: '--webp-quality',
  avif_quality: '--avif-quality',
  savedata_jpeg_quality: '--savedata-jpeg-quality',
  savedata_webp_quality: '--savedata-webp-quality',
  savedata_avif_quality: '--savedata-avif-quality',
  target_ssimulacra2: '--target-ssimulacra2',
  ssimulacra2_tolerance: '--ssimulacra2-tolerance',
  savedata_score_reduction: '--savedata-score-reduction',
  content_analysis: { off: '--no-content-analysis' },
  quality_verify: { off: '--no-quality-verify' },
  learned_quality: { off: '--no-learned-quality' },
  learned_quality_jpeg: { off: '--no-learned-quality-jpeg' },
  learned_quality_webp: { off: '--no-learned-quality-webp' },
  learned_quality_avif: { off: '--no-learned-quality-avif' },

  // Variants
  mobile_width: '--mobile-width',
  tablet_width: '--tablet-width',
  desktop_width: '--desktop-width',
  proactive_image_variants: { on: '--proactive-image-variants' },
  proactive_viewport_variants: { off: '--no-proactive-viewport-variants' },
  proactive_savedata_variants: { off: '--no-proactive-savedata-variants' },
  proactive_density_variants: { off: '--no-proactive-density-variants' },
  enable_warmup: { on: '--enable-warmup' },

  // Features
  html_mode: '--html-mode',
  disable_html: { on: '--disable-html' },
  disable_css: { on: '--disable-css' },
  disable_js: { on: '--disable-js' },
  disable_image: { on: '--disable-image' },
  disable_lazy_load: { on: '--no-lazy-load-images' },
  enable_image_dimensions: {
    on: '--enable-image-dimensions',
    off: '--no-image-dimensions',
  },
  disable_lcp_preload: { on: '--no-lcp-preload' },
  disable_preconnect_injection: { on: '--no-preconnect-injection' },
  enable_speculation_rules: { on: '--enable-speculation-rules' },
  disable_async_css: { on: '--no-async-css' },
  async_css_min_coverage: '--async-css-min-coverage',
  async_css_min_deferred_bytes: '--async-css-min-deferred-bytes',
  enable_script_deferral: {
    on: '--enable-script-deferral',
    off: '--no-script-deferral',
  },
  disable_css_import_flattening: { on: '--no-css-import-flattening' },

  // SVG
  svg_mode: '--svg-mode',
  svg_candidacy_threshold: '--svg-candidacy-threshold',
  svg_max_pixels: '--svg-max-pixels',
  svg_preset: '--svg-preset',
  svg_color_precision: '--svg-color-precision',
  svg_filter_speckle: '--svg-filter-speckle',
  svg_max_paths: '--svg-max-paths',
  svg_max_svg_bytes: '--svg-max-svg-bytes',
  svg_fidelity_threshold: '--svg-fidelity-threshold',
  svg_exclude_lcp: '--svg-exclude-lcp',
  svg_timeout_ms: '--svg-timeout-ms',

  // Compression and limits
  gzip_level: '--gzip-level',
  brotli_level: '--brotli-level',
  max_url_length: '--max-url-length',
  max_html_size: '--max-html-size',
  max_css_size: '--max-css-size',
  max_js_size: '--max-js-size',
  max_image_size: '--max-image-size',

  // Browser analysis: the worker does not report these, but a config saved
  // earlier can hold them.
  enable_browser_analysis: { on: '--enable-browser-analysis' },
  chrome_binary: '--chrome-binary',
  chrome_recycle_interval: '--chrome-recycle-interval',
  chrome_page_timeout: '--chrome-page-timeout',
  chrome_max_memory: '--chrome-max-memory',
  enable_browser_critical_css: { off: '--no-browser-critical-css' },
  browser_queue_size: '--browser-queue-size',
  browser_profile_ttl: '--browser-profile-ttl',
};

/**
 * What the worker uses when neither a flag nor its config file sets a value.
 * Not the presets of the settings page, which differ. A fraction is a 32-bit
 * float in the worker and is reported as one.
 */
export const WORKER_DEFAULTS: Readonly<Record<string, string | number | boolean>> = {
  jpeg_quality: 85,
  webp_quality: 75,
  avif_quality: 60,
  avif_speed: 6,
  savedata_jpeg_quality: 60,
  savedata_webp_quality: 50,
  savedata_avif_quality: 45,
  mobile_width: 480,
  tablet_width: 768,
  desktop_width: 0,
  proactive_image_variants: false,
  proactive_viewport_variants: true,
  proactive_savedata_variants: true,
  proactive_density_variants: true,
  content_analysis: true,
  quality_verify: true,
  learned_quality: true,
  learned_quality_jpeg: true,
  learned_quality_webp: true,
  learned_quality_avif: true,
  cache_mode: 'safe',
  html_mode: 'full',
  disable_css: false,
  disable_js: false,
  disable_image: false,
  disable_lazy_load: false,
  enable_image_dimensions: false,
  disable_lcp_preload: false,
  disable_preconnect_injection: false,
  enable_speculation_rules: false,
  enable_font_preload: false,
  disable_async_css: false,
  enable_script_deferral: false,
  disable_css_import_flattening: false,
  async_css_min_coverage: Math.fround(0.1),
  async_css_min_deferred_bytes: 15000,
  target_ssimulacra2: 70,
  savedata_score_reduction: 15,
  enable_warmup: false,
  ssimulacra2_tolerance: 5,
  gzip_level: 6,
  brotli_level: 6,
  svg_mode: 'detect',
  svg_candidacy_threshold: 50,
  svg_max_pixels: 65536,
  svg_preset: 1,
  svg_color_precision: 0,
  svg_filter_speckle: 4,
  svg_max_paths: 500,
  svg_max_svg_bytes: 262144,
  svg_fidelity_threshold: 55,
  svg_exclude_lcp: true,
  svg_timeout_ms: 500,
  quality_cap_margin: 10,
  no_quality_cap: false,
  max_url_length: 8192,
  max_html_size: 5242880,
  max_css_size: 2097152,
  max_js_size: 2097152,
  max_image_size: 10485760,
};

/** Deprecated settings the worker ignores: no flag, and nothing to report. */
export const IGNORED_SETTINGS: ReadonlySet<string> = new Set([
  'quality_cap_margin',
  'denoise_threshold',
  'denoise_sigma_spatial',
  'denoise_sigma_range',
  'enable_browser_lazy_loading',
  'enable_browser_lcp_preload',
  'enable_browser_image_sizing',
]);

/** Quote one argument for a POSIX shell, unless it is safe as it is. */
export function shellQuote(value: string): string {
  // Not with a leading `=`, which zsh expands.
  if (/^(?!=)[\w./:=@%+,-]+$/.test(value)) return value;
  return `'${value.replaceAll("'", `'\\''`)}'`;
}
