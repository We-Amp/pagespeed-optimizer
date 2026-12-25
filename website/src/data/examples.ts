// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Catalog for the live optimization-examples gallery (/examples/).
//
// Each entry maps to a hand-crafted demo page served by the module on its
// Apache demo host, demo-httpd-1.1.modpagespeed.com. The gallery frames that
// page twice:
//   before → <page>?PageSpeed=off                  (original, optimization off)
//   after  → <page>?PageSpeedFilters=<filters>     (only the listed filter(s))
//
// The `filters` string is the exact mod_pagespeed filter set the original
// open-source mod_pagespeed_example used to isolate each optimization, so the
// "after" frame shows that filter and (mostly) only that filter.
//
// Source of truth for the gallery. The build-time generator
// (tools/examples-gallery/generate.mjs) reads this catalog, fetches before/after
// from the live demo, and writes the measured impact + source diff into
// examples-data.json. Astro pages read both.

export const DEMO_ORIGIN = 'https://demo-httpd-1.1.modpagespeed.com';
export const DEMO_BASE = `${DEMO_ORIGIN}/mod_pagespeed_example`;

export type ExampleCategory = 'CSS' | 'JavaScript' | 'Images' | 'Caching' | 'HTML' | 'Resources';

export interface Example {
  /** URL slug: /examples/<slug>/ */
  slug: string;
  /** Display title. */
  title: string;
  /** Category for grouping on the index. */
  category: ExampleCategory;
  /** Demo page path relative to DEMO_BASE (no leading slash). */
  page: string;
  /** Exact PageSpeedFilters value applied for the "after" frame. */
  filters: string;
  /** One-line, plain-language explanation (brand voice: direct, honest). */
  blurb: string;
  /** Optional caveat shown on the detail page (e.g. depends on a third-party service). */
  note?: string;
  /**
   * What to look at: one sentence naming the change a visitor can see in the
   * optimized frame or the source diff.
   */
  look?: string;
  /** Release the example first shipped in (e.g. '1.15.0-r20'); drives a "New" badge in the gallery. */
  addedIn?: string;
  /**
   * Member filters of a compound name in `filters` that the demo visibly
   * exercises, checked against the measured output in examples-data.json
   * (e.g. a JPEG served as WebP). Lists the demo on those filters' topic pages.
   */
  shows?: string[];
}

/**
 * How an optimization manifests when it can't be shown as a server-side HTML
 * diff. Drives the detail-page note + a live-iframe caveat (see [slug].astro):
 *  - 'beacon': browser-gated — mod_pagespeed instruments the page, a real
 *    browser reports back, then it serves the optimized form and re-measures
 *    periodically (~5 min). No diff is capturable over HTTP, and the optimized
 *    frame can briefly revert to the original after a re-instrument.
 *  - 'header': works at the HTTP response-header / document-head hint level, so
 *    it leaves no change in the page body to diff.
 *  - 'browser': applies only to browsers mod_pagespeed recognizes as
 *    supporting it (a user-agent check), so a plain HTTP capture gets the
 *    original page back.
 *  - 'config': needs configuration or content the public demo doesn't provide
 *    (e.g. a recognized JS library).
 */
export type Mechanism = 'beacon' | 'header' | 'browser' | 'config';

export const MECHANISM: Record<string, Mechanism> = {
  lazyload_images: 'browser',
  defer_javascript: 'browser',
  // Image inlining, and so deduplication, is user-agent gated.
  dedup_inlined_images: 'browser',
  // Acts only for mobile user agents.
  resize_mobile_images: 'browser',
  resize_rendered_image_dimensions: 'beacon',
  inline_preview_images: 'beacon',
  prioritize_critical_css: 'beacon',
  hint_preload_subresources: 'header',
  insert_dns_prefetch: 'browser',
  prioritize_critical_images: 'beacon',
};

export const CATEGORY_ORDER: ExampleCategory[] = [
  'Images',
  'CSS',
  'JavaScript',
  'HTML',
  'Caching',
  'Resources',
];

export const CATEGORY_BLURB: Record<ExampleCategory, string> = {
  Images:
    'Recompress, convert, resize, inline and lazy-load images: usually the biggest saving on a page.',
  CSS: 'Minify, combine, inline and reorder stylesheets to cut requests and unblock rendering.',
  JavaScript:
    'Minify, combine, inline and defer scripts to send fewer bytes and unblock rendering.',
  HTML: 'Rewrite the markup itself: whitespace, comments, quotes, attributes, and a few structural fixes.',
  Caching: 'Give resources content-hashed URLs so browsers can cache them for a year.',
  Resources:
    'Connection and preload hints, speculation rules and URL rewriting that start fetches earlier.',
};

export const EXAMPLES: Example[] = [
  // ---------------------------------------------------------------- Images
  {
    slug: 'rewrite_images',
    title: 'Optimize images',
    category: 'Images',
    page: 'rewrite_images.html',
    filters: 'rewrite_images,inline_images,resize_images,insert_image_dimensions',
    blurb:
      'Recompresses images, converts them to WebP for browsers that accept it, resizes them to their display size, and inlines small ones.',
    look: 'Each image URL gains a .pagespeed. name ending in .webp, the thumbnail is resized to 256x192, and the small cup image becomes an inline data: URL; the image marked data-pagespeed-no-transform keeps its original URL.',
    shows: ['convert_jpeg_to_webp', 'convert_to_webp_lossless'],
  },
  {
    slug: 'convert_jpeg_to_avif',
    title: 'Convert JPEG to AVIF',
    category: 'Images',
    page: 'convert_jpeg_to_avif.html',
    filters: 'convert_jpeg_to_avif',
    blurb:
      'Re-encodes photographic JPEGs as AVIF for browsers that accept it, when the AVIF comes out smaller.',
    note: 'Your browser must accept AVIF (it sends Accept: image/avif) for the optimized frame to show it.',
    look: 'The photo URL in the diff ends in .avif, and the measured impact shows the bytes saved against the JPEG.',
  },
  {
    slug: 'convert_to_avif_animated',
    title: 'Convert animated GIF to AVIF',
    category: 'Images',
    page: 'convert_to_avif_animated.html',
    filters: 'convert_to_avif_animated',
    blurb: 'Re-encodes animated GIFs as animated AVIF for browsers that accept it.',
    note: 'Your browser must accept AVIF (it sends Accept: image/avif) for the optimized frame to show it.',
    look: 'The GIF URL in the diff ends in .avif.',
  },
  {
    slug: 'prioritize_critical_images',
    title: 'Prioritize critical images',
    category: 'Images',
    page: 'prioritize_critical_images.html',
    filters: 'prioritize_critical_images',
    blurb:
      'Adds fetchpriority=high to the images real browsers reported above the fold (at most two per page), so the browser fetches them first.',
    look: 'Once a real browser has reported back, the photo tag in the optimized page carries fetchpriority="high".',
  },
  {
    slug: 'responsive_images',
    title: 'Responsive images',
    category: 'Images',
    page: 'responsive_images.html',
    filters:
      'responsive_images,responsive_images_zoom,rewrite_images,inline_images,resize_images,insert_image_dimensions',
    blurb: 'Serves a srcset so each device downloads an image sized for its screen.',
    look: 'Each resized image gains a srcset with larger versions for high-density screens; the full-size photo and the inlined small image get none.',
    shows: ['convert_jpeg_to_webp', 'convert_to_webp_lossless'],
  },
  {
    slug: 'resize_mobile_images',
    title: 'Resize images for mobile',
    category: 'Images',
    page: 'resize_mobile_images.html',
    filters: 'resize_mobile_images',
    blurb:
      'Like inline preview images, with a placeholder scaled down further for mobile browsers; the full image replaces it once the page has loaded.',
    note: 'Acts only for mobile browsers, after a real visit has reported which images sit above the fold. Open the optimized frame on a phone.',
    look: 'In this desktop capture the only change is a <noscript> fallback for visitors without JavaScript, so both frames look the same. The smaller preview appears only on a phone, after a real visit has reported which images sit above the fold.',
  },
  {
    slug: 'resize_rendered_image_dimensions',
    title: 'Resize to rendered dimensions',
    category: 'Images',
    page: 'resize_rendered_dimensions/image_resize_using_rendered_dimensions.html',
    filters: 'resize_rendered_image_dimensions',
    blurb: 'Resizes an image to the dimensions it is actually rendered at on the page.',
    look: 'A script sets the photo to 150x100; once a real browser has reported that size, the photo is served at 150x100, a much smaller file.',
  },
  {
    slug: 'inline_preview_images',
    title: 'Inline preview images',
    category: 'Images',
    page: 'inline_preview_images.html',
    filters: 'inline_preview_images',
    blurb: 'Shows an inlined low-quality placeholder until the full image loads.',
    look: 'Until a real browser has reported which images sit above the fold, the only change is a <noscript> fallback for visitors without JavaScript, so both frames look the same. After that, the photo shows a blurry inline preview first, which the full image replaces once the page has loaded.',
  },
  {
    slug: 'lazyload_images',
    title: 'Lazy-load images',
    category: 'Images',
    page: 'lazyload_images.html',
    filters: 'lazyload_images',
    blurb:
      'Adds loading="lazy" to images so the browser fetches off-screen ones only as the visitor scrolls near them; older browsers get a small script instead.',
    look: 'Every image tag except the first gains loading="lazy" (the first stays eager in case it is the main image); scroll the optimized frame and the lower images load only as they come into view.',
  },
  {
    slug: 'sprite_images',
    title: 'Sprite images',
    category: 'Images',
    page: 'sprite_images.html',
    filters: 'rewrite_css,sprite_images',
    blurb: 'Combines PNG and GIF background images referenced in CSS into a single sprite.',
    look: 'The stylesheet link gains a .pagespeed. name; that stylesheet points the PNG and GIF backgrounds at one sprite image, while the JPEG stays separate.',
  },
  {
    slug: 'dedup_inlined_images',
    title: 'Deduplicate inlined images',
    category: 'Images',
    page: 'dedup_inlined_images.html',
    filters: 'inline_images,dedup_inlined_images',
    blurb:
      'Sends the data of a repeated inlined image once; the repeats reuse it through a short script.',
    look: 'The first copy of each small image is an inline data: URL; the repeats carry no image data of their own.',
  },

  // ------------------------------------------------------------------- CSS
  {
    slug: 'rewrite_css',
    title: 'Minify CSS',
    category: 'CSS',
    page: 'rewrite_css.html',
    filters: 'rewrite_css',
    blurb: 'Strips whitespace and comments, then rewrites CSS to the smallest equivalent form.',
    look: 'The <style> block shrinks to one line without its comment, #cccccc becomes #ccc, and the linked stylesheet gets a .pagespeed. URL.',
  },
  {
    slug: 'combine_css',
    title: 'Combine CSS',
    category: 'CSS',
    page: 'combine_css.html',
    filters: 'combine_css',
    blurb: 'Combines multiple stylesheet files into one to cut HTTP requests.',
    look: 'Four <link> tags become one, whose URL joins the four file names with a plus sign.',
  },
  {
    slug: 'inline_css',
    title: 'Inline CSS',
    category: 'CSS',
    page: 'inline_css.html',
    filters: 'inline_css',
    blurb:
      'Inlines small external stylesheets (up to 2 KB by default) to remove a render-blocking request.',
    look: 'Three <link> tags become <style> blocks with the same CSS; the print stylesheet and the one with an unreadable media query stay links.',
  },
  {
    slug: 'outline_css',
    title: 'Outline CSS',
    category: 'CSS',
    page: 'outline_css.html',
    filters: 'outline_css',
    blurb:
      'Moves large inline <style> blocks (3,000 bytes or more by default) into external files the browser can cache.',
    note: 'The docs rate this filter experimental: test it before you enable it.',
    look: 'The large <style> block becomes a <link> to a .pagespeed. file; the small one stays inline.',
  },
  {
    slug: 'move_css_to_head',
    title: 'Move CSS to head',
    category: 'CSS',
    page: 'move_css_to_head.html',
    filters: 'move_css_to_head',
    blurb: 'Moves stylesheets into the <head> so the browser finds them sooner.',
    look: 'The <link> at the end of the body moves into the <head>.',
  },
  {
    slug: 'move_css_above_scripts',
    title: 'Move CSS above scripts',
    category: 'CSS',
    page: 'move_css_above_scripts.html',
    filters: 'move_css_above_scripts',
    blurb: 'Reorders CSS ahead of scripts so styles are not blocked by JavaScript.',
    look: 'The stylesheet <link> moves above the <script> tag.',
  },
  {
    slug: 'flatten_css_imports',
    title: 'Flatten CSS @imports',
    category: 'CSS',
    page: 'flatten_css_imports.html',
    filters: 'rewrite_css,flatten_css_imports',
    blurb: 'Replaces @import rules with the imported CSS to avoid chained requests.',
    look: 'The @import line is replaced by the minified CSS of the files it imported.',
  },
  {
    slug: 'inline_import_to_link',
    title: 'Convert @import to link',
    category: 'CSS',
    page: 'inline_import_to_link.html',
    filters: 'inline_import_to_link',
    blurb: 'Rewrites a <style> that only @imports into an equivalent <link>.',
    look: 'Each <style> block that held only @import rules becomes one <link> per imported file.',
  },
  {
    slug: 'inline_google_font_css',
    title: 'Inline Google Fonts CSS',
    category: 'CSS',
    page: 'inline_google_font_css.html',
    filters: 'inline_google_font_css',
    blurb: 'Inlines the small font-loading CSS that the Google Fonts API serves.',
    note: 'Fetches font CSS from the Google Fonts API to demonstrate.',
    look: 'The link to fonts.googleapis.com becomes a <style> block with the @font-face rules, plus a preconnect hint for the font host.',
  },
  {
    slug: 'fallback_rewrite_css_urls',
    title: 'Fallback CSS URL rewriting',
    category: 'CSS',
    page: 'fallback_rewrite_css_urls.html',
    filters: 'fallback_rewrite_css_urls,rewrite_css,rewrite_images',
    blurb: 'Rewrites URLs inside CSS even when the stylesheet cannot be fully parsed.',
    look: 'Inside the <style> block the parser cannot read, the image URL still changes to an optimized .webp.',
    shows: ['convert_to_webp_lossless'],
  },
  {
    slug: 'prioritize_critical_css',
    title: 'Prioritize critical CSS',
    category: 'CSS',
    page: 'prioritize_critical_css.html',
    filters: 'rewrite_css,flatten_css_imports,inline_import_to_link,prioritize_critical_css',
    blurb: 'Inlines above-the-fold CSS and loads the rest after first paint.',
    look: 'Once a real browser has reported back, the rules this page uses sit in a <style> block at the top, and the full stylesheets load after the page renders.',
  },
  {
    slug: 'rewrite_style_attributes',
    title: 'Rewrite style attributes',
    category: 'CSS',
    page: 'rewrite_style_attributes.html',
    filters: 'rewrite_style_attributes,rewrite_css,rewrite_images',
    blurb: 'Applies CSS rewriting to inline style="" attributes.',
    look: 'The yellow box style loses its spaces and yellow becomes #ff0; the background image URL in the second style attribute ends in .webp.',
    shows: ['convert_jpeg_to_webp'],
  },
  {
    slug: 'rewrite_style_attributes_with_url',
    title: 'Rewrite style attributes with url()',
    category: 'CSS',
    page: 'rewrite_style_attributes.html',
    filters: 'rewrite_style_attributes_with_url,rewrite_css,rewrite_images',
    blurb: 'Rewrites inline style attributes only when they contain a url() reference.',
    look: 'Only the style attribute with a url() changes, to a .webp image; the yellow box style keeps its spaces.',
    shows: ['convert_jpeg_to_webp'],
  },
  {
    slug: 'rewrite_css_extend_cache',
    title: 'Cache-extend images in CSS',
    category: 'CSS',
    page: 'rewrite_css_images.html',
    filters: 'rewrite_css,extend_cache',
    blurb: 'Rewrites image URLs inside CSS to content-hashed, cacheable URLs.',
    look: 'The background image URL inside the CSS gains a .pagespeed. name with a content hash and keeps its PNG format.',
  },
  {
    slug: 'rewrite_css_rewrite_images',
    title: 'Recompress images in CSS',
    category: 'CSS',
    page: 'rewrite_css_images.html',
    filters: 'rewrite_css,rewrite_images',
    blurb: 'Recompresses images referenced from inside stylesheets.',
    look: 'The background image URL inside the CSS ends in .webp.',
    shows: ['convert_to_webp_lossless'],
  },

  // ------------------------------------------------------------ JavaScript
  {
    slug: 'rewrite_javascript',
    title: 'Minify JavaScript',
    category: 'JavaScript',
    page: 'rewrite_javascript.html',
    filters: 'rewrite_javascript',
    blurb: 'Strips comments and whitespace from JavaScript.',
    look: 'The scripts lose their comments and whitespace, and both frames print the same output.',
    shows: ['rewrite_javascript_external', 'rewrite_javascript_inline'],
  },
  {
    slug: 'combine_javascript',
    title: 'Combine JavaScript',
    category: 'JavaScript',
    page: 'combine_javascript.html',
    filters: 'combine_javascript',
    blurb: 'Combines multiple script files into one to cut HTTP requests.',
    note: 'The combined file wraps each script so they still run in their original order, which can make it slightly larger than the parts. The saving is one request instead of two.',
    look: 'Two <script> tags become one combined file, followed by two short eval calls that run each part in order.',
  },
  {
    slug: 'inline_javascript',
    title: 'Inline JavaScript',
    category: 'JavaScript',
    page: 'inline_javascript.html',
    filters: 'inline_javascript',
    blurb: 'Inlines small external scripts to remove a request.',
    look: "The <script src> tag becomes an inline <script> holding the file's code.",
  },
  {
    slug: 'outline_javascript',
    title: 'Outline JavaScript',
    category: 'JavaScript',
    page: 'outline_javascript.html',
    filters: 'outline_javascript',
    blurb:
      'Moves large inline <script> blocks (3,000 bytes or more by default) into external files the browser can cache.',
    note: 'The docs rate this filter experimental: test it before you enable it.',
    look: 'The large inline script becomes a <script src> pointing at a .pagespeed. file; the small one stays inline.',
  },
  {
    slug: 'defer_javascript',
    title: 'Defer JavaScript',
    category: 'JavaScript',
    page: 'defer_javascript.html',
    filters: 'defer_javascript',
    blurb: 'Defers script execution until the page has loaded.',
    look: "In the optimized frame the stars and images appear before the script output; in the diff each script's type becomes text/psajs.",
  },

  // ------------------------------------------------------------------ HTML
  {
    slug: 'collapse_whitespace',
    title: 'Collapse whitespace',
    category: 'HTML',
    page: 'collapse_whitespace.html',
    filters: 'collapse_whitespace',
    blurb: 'Removes redundant whitespace from the HTML.',
    look: 'Runs of spaces and blank lines shrink to one space or line break, except inside <pre>.',
  },
  {
    slug: 'remove_comments',
    title: 'Remove comments',
    category: 'HTML',
    page: 'remove_comments.html',
    filters: 'remove_comments',
    blurb: 'Strips HTML comments from the markup.',
    look: "The comments disappear, except google_ad_section_start, which matches this server's RetainComment setting.",
  },
  {
    slug: 'remove_quotes',
    title: 'Remove quotes',
    category: 'HTML',
    page: 'remove_quotes.html',
    filters: 'remove_quotes',
    blurb: 'Removes quotes around HTML attribute values where they are not required.',
    look: 'Attribute values lose their quotes where HTML allows it; the empty alt="" keeps them.',
  },
  {
    slug: 'elide_attributes',
    title: 'Elide attributes',
    category: 'HTML',
    page: 'elide_attributes.html',
    filters: 'elide_attributes',
    blurb:
      'Drops what the browser assumes anyway: boolean values like disabled="disabled", and defaults like method="get" on a form.',
    look: 'disabled="disabled" on the button becomes plain disabled.',
  },
  {
    slug: 'combine_heads',
    title: 'Combine heads',
    category: 'HTML',
    page: 'combine_heads.html',
    filters: 'combine_heads',
    blurb: 'Merges multiple <head> elements into one.',
    look: 'The second <head> at the end of the page disappears, and its stylesheet link moves into the first.',
  },
  {
    slug: 'pedantic',
    title: 'Pedantic',
    category: 'HTML',
    page: 'pedantic.html',
    filters: 'pedantic',
    blurb:
      'For HTML4 pages, adds the type attributes a validator expects on <script> and <style> tags. It makes the page slightly larger.',
    look: 'The <style> and <script> tags gain type="text/css" and type="text/javascript".',
  },
  {
    slug: 'add_instrumentation',
    title: 'Add instrumentation',
    category: 'HTML',
    page: 'add_instrumentation.html',
    filters: 'add_instrumentation',
    blurb:
      "Adds a 4 KB script that reports each real visit's load time and Core Web Vitals (LCP, CLS, INP) to your nginx or IIS server. Not recorded on Apache.",
    look: 'The page gains a one-line timing script at the end of the head and the reporting script before </body>.',
  },

  // --------------------------------------------------------------- Caching
  {
    slug: 'extend_cache',
    title: 'Extend cache',
    category: 'Caching',
    page: 'extend_cache.html',
    filters: 'extend_cache',
    blurb: 'Rewrites resource URLs to content-hashed names so they cache for a year.',
    look: 'The image URL gains a .pagespeed. name with a content hash, served with a one-year cache lifetime.',
  },
  {
    slug: 'extend_cache_pdfs',
    title: 'Extend cache (PDFs)',
    category: 'Caching',
    page: 'extend_cache_pdfs.html',
    filters: 'extend_cache_pdfs',
    blurb: 'Applies cache extension to linked PDF files.',
    look: 'The links to example.pdf, including the one with a query string, gain .pagespeed. names; the .notpdf link does not.',
  },
  {
    slug: 'optimize_for_bandwidth',
    title: 'Optimize for bandwidth',
    category: 'Caching',
    page: 'optimize_for_bandwidth.html',
    filters: '+rewrite_css,+rewrite_javascript,-insert_speculation_rules',
    blurb:
      'Optimizes resources in place without changing their URLs, so the page stays safe behind any cache.',
    note: 'The demo host runs this page at the OptimizeForBandwidth level.',
    look: 'Every script, stylesheet and image URL stays as written, while the inline script and style are minified; open the links in the table to compare each plain URL with its ?PageSpeed=off original.',
  },

  // ------------------------------------------------------------- Resources
  {
    slug: 'insert_dns_prefetch',
    title: 'Insert DNS prefetch',
    category: 'Resources',
    page: 'insert_dns_prefetch.html',
    filters: 'insert_dns_prefetch',
    blurb:
      'Adds preconnect hints for the first two third-party hosts a page uses, and dns-prefetch hints for the rest.',
    note: "The hints appear once the module has seen the page's third-party hosts on earlier visits.",
    look: 'The head gains <link rel="preconnect"> hints for the two third-party hosts the page loads from.',
  },
  {
    slug: 'hint_preload_subresources',
    title: 'Preload subresources',
    category: 'Resources',
    page: 'hint_preload_subresources.html',
    filters: 'hint_preload_subresources',
    blurb: 'Emits preload hints for CSS and JavaScript the page will need.',
    note: 'The hints appear from the second load of the page on.',
    look: "The response carries Link: rel=preload headers for the stylesheets and the script, not the image; your browser's network panel shows them.",
  },
  {
    slug: 'insert_speculation_rules',
    title: 'Insert speculation rules',
    category: 'Resources',
    page: 'insert_speculation_rules.html',
    filters: 'insert_speculation_rules',
    blurb:
      'Adds a speculation-rules block so supporting browsers prefetch a same-origin link as the visitor starts to interact with it.',
    look: 'Before </body> the page gains a <script type="speculationrules"> block; hover a link and a supporting browser prefetches it.',
  },
  {
    slug: 'trim_urls',
    title: 'Trim URLs',
    category: 'Resources',
    page: 'trim_urls.html',
    filters: 'trim_urls',
    blurb: 'Shortens resource URLs to relative form where it is safe to do so.',
    look: 'The image URL /mod_pagespeed_example/images/Puzzle.jpg becomes images/Puzzle.jpg.',
  },
  {
    slug: 'map_proxy_domain',
    title: 'Proxy external resources',
    category: 'Resources',
    page: 'proxy_external_resource.html',
    filters: 'rewrite_images',
    blurb:
      'Fetches images from a trusted host that does not run mod_pagespeed, optimizes them, and serves them from your own domain.',
    note: 'Uses the MapProxyDomain directive, not a filter: this demo host maps a path on itself to www.gstatic.com.',
    look: 'The image URL moves from www.gstatic.com to a path on the demo host and ends in .webp.',
  },
];

/**
 * The examples that apply a filter: those whose `filters` value names it
 * (a leading `+` enables, a leading `-` disables and does not count) or whose
 * `shows` list does. Catalog order.
 */
export function examplesApplying(name: string): Example[] {
  return EXAMPLES.filter(
    (ex) =>
      ex.filters
        .split(',')
        .map((f) => f.trim().replace(/^\+/, ''))
        .includes(name) || !!ex.shows?.includes(name),
  );
}

/** before-frame URL (optimization off). */
export function beforeUrl(ex: Example): string {
  return `${DEMO_BASE}/${ex.page}?PageSpeed=off`;
}

/** after-frame URL (only the listed filter(s) applied). */
export function afterUrl(ex: Example): string {
  return `${DEMO_BASE}/${ex.page}?PageSpeedFilters=${encodeURIComponent(ex.filters)}`;
}
