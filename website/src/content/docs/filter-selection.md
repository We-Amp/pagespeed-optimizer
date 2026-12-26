---
title: 'Filter selection'
description: 'Choose which mod_pagespeed filters run: RewriteLevel presets, the CoreFilters default, EnableFilters, DisableFilters, ForbidFilters and thresholds.'
order: 41
group: 'Filters'
menu: true
lastUpdated: 2026-12-26
---

mod_pagespeed applies a set of filters to optimize your pages. You control which filters run through the `RewriteLevel` directive and per-filter enable/disable directives.

For what each filter does, see the [PageSpeed filters](/docs/filters/) table. This page covers how to select them. For where the filters fit in the wider work, and what no filter can do, see [PageSpeed optimization](/pagespeed-optimization/).

## Where to put a setting {#where}

| Server | File | After the change |
| --- | --- | --- |
| nginx | the `server` block of your site, for example in `/etc/nginx/sites-available/` or `/etc/nginx/conf.d/` | `sudo nginx -t && sudo systemctl reload nginx` |
| Apache | the virtual host of your site. For all sites: `/etc/apache2/mods-available/pagespeed.conf`, on Enterprise Linux `/etc/httpd/conf.d/pagespeed.conf` | `sudo apachectl configtest && sudo systemctl reload apache2` (`httpd` on Enterprise Linux) |
| IIS | `pagespeed.config` in the root folder of your site | nothing: IIS reads the change by itself |

Then load the page twice, a few seconds apart. The first view after a change can still
have the original file names.

## Your first change {#first-change}

The default set already optimizes images, stylesheets and scripts. Use it as it is
first, and then change one thing at a time.

A good first change is [`remove_comments`](/docs/html-filters/#remove_comments): it
takes the HTML comments out of the page, and you can see that in the page source. Do
not use it if a script on your page reads its comments, and keep notices that must stay with
`RetainComment`. The [filter list](/docs/filters/) marks filters that need more care,
such as `defer_javascript`, with "Test first": try those on one request before you
turn them on.

### Try a filter on one request {#try-a-filter}

You can turn a filter off for one request without any setup. Add this to the address of
a page and compare:

```text
?PageSpeedFilters=-rewrite_images
```

To turn on a filter that is not in the default set, you need a token. Without it you get
the page as it was, and no message. Choose a secret word and set it:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RequestOptionOverride <your-token>;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRequestOptionOverride <your-token>
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RequestOptionOverride <your-token>
```

</div>

Then add both parameters to the address, and load the page twice:

```text
?PageSpeedFilters=+remove_comments&PageSpeedRequestOptionOverride=<your-token>
```

While the token is set, turning a filter off for one request needs it too. Remove the
line when you are done. All rules are under
[Request options](/docs/configuration/#request-options).

## RewriteLevel

The `RewriteLevel` directive sets the baseline set of filters. Three levels are available:

### CoreFilters (default)

A production-safe set of filters enabled by default. This level balances optimization impact with broad compatibility. Most deployments should start here and add or remove individual filters as needed.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RewriteLevel CoreFilters;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRewriteLevel CoreFilters
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RewriteLevel CoreFilters
```

</div>

### PassThrough

No filters are enabled by default. Use this level when you want full control over exactly which filters run. You then enable individual filters with `EnableFilters`.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RewriteLevel PassThrough;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRewriteLevel PassThrough
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RewriteLevel PassThrough
```

</div>

### OptimizeForBandwidth

Optimizes resources in place without altering HTML structure. Images are recompressed, CSS and JavaScript are minified, but no URLs are rewritten and the page structure is left as authored. Inline `<script>` and `<style>` contents in the HTML are still minified. This level is safe for environments where URL stability is critical.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RewriteLevel OptimizeForBandwidth;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRewriteLevel OptimizeForBandwidth
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RewriteLevel OptimizeForBandwidth
```

</div>

## CoreFilters

When `RewriteLevel` is set to `CoreFilters` (the default), the following filters are enabled:

- [`add_head`](/docs/html-filters/#add_head) — adds a `<head>` element if one is missing
- [`combine_css`](/docs/css-filters/#combine_css) — combines multiple CSS files into one
- [`combine_javascript`](/docs/javascript-filters/#combine_javascript) — combines multiple JavaScript files into one
- [`convert_meta_tags`](/docs/html-filters/#convert_meta_tags) — converts `<meta http-equiv>` tags to response headers
- [`extend_cache`](/docs/cache-control/#extend_cache) — extends cache lifetime of resources by content-hashing URLs
- [`fallback_rewrite_css_urls`](/docs/css-filters/#fallback_rewrite_css_urls) — rewrites URLs in CSS even when CSS parsing fails
- [`flatten_css_imports`](/docs/css-filters/#flatten_css_imports) — inlines `@import` rules in CSS
- [`inline_css`](/docs/css-filters/#inline_css) — inlines small CSS files into HTML
- [`inline_import_to_link`](/docs/css-filters/#inline_import_to_link) — converts CSS `@import` to `<link>` tags
- [`inline_javascript`](/docs/javascript-filters/#inline_javascript) — inlines small JavaScript files into HTML
- [`rewrite_css`](/docs/css-filters/#rewrite_css) — minifies CSS
- [`rewrite_images`](/docs/image-filters/#rewrite_images) — recompresses and resizes images
- [`rewrite_javascript`](/docs/javascript-filters/#rewrite_javascript) — minifies JavaScript
- [`rewrite_style_attributes_with_url`](/docs/css-filters/#rewrite_style_attributes) — rewrites URLs in `style` attributes

## Enabling and disabling filters

### EnableFilters

Adds filters on top of those already active from the RewriteLevel. Accepts a comma-separated list of filter names.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed EnableFilters collapse_whitespace,remove_comments;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedEnableFilters collapse_whitespace,remove_comments
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed EnableFilters collapse_whitespace,remove_comments
```

</div>

### DisableFilters

Removes filters from the active set. Use this to turn off specific CoreFilters you do not want.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed DisableFilters combine_css,combine_javascript;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDisableFilters combine_css,combine_javascript
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed DisableFilters combine_css,combine_javascript
```

</div>

### ForbidFilters

Blocks filters from being enabled by any means, including query parameters and `.htaccess` overrides. Use this to lock down your configuration in multi-tenant or shared-hosting environments.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed ForbidFilters inline_javascript,inline_css;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedForbidFilters inline_javascript,inline_css
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed ForbidFilters inline_javascript,inline_css
```

</div>

### ForbidAllDisabledFilters

Automatically forbids every filter that is not currently enabled. This prevents users from enabling additional filters via query parameters or `.htaccess`.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed ForbidAllDisabledFilters on;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedForbidAllDisabledFilters on
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed ForbidAllDisabledFilters on
```

</div>

On pages mod_pagespeed recognizes as hydrated, some filters do not run. See
[Hydrated pages](/docs/hydrated-pages/).

## Choosing which URLs are optimized {#allow-disallow}

`Disallow` keeps the module away from URLs that match a pattern; `Allow` lets it back in. By default everything is allowed, except the WordPress admin pages (`/wp-admin/`) and the files of TinyMCE, CKEditor and Scriptaculous, which can break when they change. An `Allow` line that matches these turns them on again.

- **The last matching line wins**, so put the general rule first and the exceptions after it.
- **The pattern is compared with the full URL**, including `https://`, the host name and the query string. Start with `*` to skip the first part. `*.css` does not match `main.css?v=2`; `*.css*` does.
- `*` stands for any number of characters, also `/`. `?` stands for exactly one character.
- **The rules apply to pages and to the files in them.** If a page is disallowed, nothing in it is changed. If a page is allowed, each file in it still has to be allowed.
- **The rules of the page count, not those of the file's directory.** A `Disallow` in the `location` or `<Location>` for `/static/` does not stop a page in `/` from using an optimized `/static/main.css`. Put such a rule at server level, or in the block that serves the pages.

### Leave some files alone

Use this for a script that breaks when its name or content changes, or for an image that counts visits, which must be requested from your server each time:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed Disallow "*/js/editor.js*";
pagespeed Disallow "*/stats/pixel.gif*";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDisallow "*/js/editor.js*"
ModPagespeedDisallow "*/stats/pixel.gif*"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed Disallow "*/js/editor.js*"
pagespeed Disallow "*/stats/pixel.gif*"
```

</div>

### Optimize one part of the site only

Turn everything off, then allow the pages and the files they use. Here everything under `/shop/` and `/assets/` is optimized, except the captcha images:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed Disallow "*";
pagespeed Allow "*/shop/*";
pagespeed Allow "*/assets/*";
pagespeed Disallow "*/shop/captcha/*";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDisallow "*"
ModPagespeedAllow "*/shop/*"
ModPagespeedAllow "*/assets/*"
ModPagespeedDisallow "*/shop/captcha/*"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed Disallow "*"
pagespeed Allow "*/shop/*"
pagespeed Allow "*/assets/*"
pagespeed Disallow "*/shop/captcha/*"
```

</div>

### Which tool for which job

| You want to exclude | Use |
| --- | --- |
| A page, a file or a directory | `Disallow` |
| One filter, everywhere or in one part of the site | [`DisableFilters`](#disablefilters) |
| One image in the page | the [`data-pagespeed-no-transform`](/pagespeed-markers/#data-pagespeed-no-transform) attribute |
| One script, from deferring and combining | the [`data-pagespeed-no-defer`](/pagespeed-markers/#data-pagespeed-no-defer) attribute |
| Very large files | [`MaxCacheableContentLength`](/docs/configuration/#maxcacheablecontentlength); files over 16 MB are left alone by default |

If access rules or cookies differ per directory, also set [`CombineAcrossPaths off`](/docs/configuration/#combineacrosspaths), so that files from different directories are not combined into one.

## Checking your filter configuration

Open the Configuration page of the admin console, `/pagespeed_global_admin/#/configuration`, at the address of your site, to see the active filters and their settings. This page reflects the running configuration after all directives are applied. By default it answers only on the server itself. The nginx install guide turns it on in [step 5](/docs/installation-module/#native-nginx-module), and step 7 shows how to open it from your own computer. See the [admin console](/docs/admin-console/) page for how to enable and restrict it.

## Tuning parameters

Several directives control size thresholds and quality levels for filter behavior. The table below lists commonly adjusted parameters with their defaults.

| Parameter                   | Default | Description                                                                                |
| --------------------------- | ------- | ------------------------------------------------------------------------------------------ |
| `CssInlineMaxBytes`         | 2048    | Maximum size (bytes) of a CSS file to inline into HTML                                     |
| `JsInlineMaxBytes`          | 2048    | Maximum size (bytes) of a JavaScript file to inline into HTML                              |
| `ImageInlineMaxBytes`       | 3072    | Maximum size (bytes) of an image to inline as a data URI                                   |
| `ImageRecompressionQuality` | 85      | Quality level (-1 to 100; -1 uses the source image's quality) for image formats without a quality setting of their own, normally JPEG; see [the order](/docs/image-filters/#quality-order) |
| `WebpRecompressionQuality`  | 80      | Quality level for WebP images. To make images smaller in both formats, lower both values |
| `CssFlattenMaxBytes`        | 1024000 | Maximum size (bytes) of CSS after flattening `@import` rules                               |

Since v1.15.0+r18, out-of-range values for bounded parameters fail configuration load instead of being silently clamped, so check ranges when tuning.

Set these [in the file of your site](#where):

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed CssInlineMaxBytes 4096;
pagespeed ImageRecompressionQuality 75;
pagespeed WebpRecompressionQuality 75;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedCssInlineMaxBytes 4096
ModPagespeedImageRecompressionQuality 75
ModPagespeedWebpRecompressionQuality 75
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed CssInlineMaxBytes 4096
pagespeed ImageRecompressionQuality 75
pagespeed WebpRecompressionQuality 75
```

</div>

## URL preservation

By default, mod_pagespeed rewrites resource URLs to include content hashes for cache extension. If you use a CDN or other infrastructure that requires stable, unchanged URLs, set the URL-preservation options for the affected resource types:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed ImagePreserveURLs on;
pagespeed CssPreserveURLs on;
pagespeed JsPreserveURLs on;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedImagePreserveURLs on
ModPagespeedCssPreserveURLs on
ModPagespeedJsPreserveURLs on
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed ImagePreserveURLs on
pagespeed CssPreserveURLs on
pagespeed JsPreserveURLs on
```

</div>

With URL preservation enabled, mod_pagespeed still optimizes the resource content (recompression, minification) but serves it at the original URL. The optimized variant is loaded on the first request and served on subsequent requests via the in-place resource optimization flow.

A filter that you enable by name can still change the HTML. With these options on, or with `RewriteLevel OptimizeForBandwidth`, `EnableFilters inline_css,inline_javascript,combine_javascript` does what it says: files are inlined and scripts are combined. `combine_css` and `extend_cache` have no effect on a type whose URLs are preserved. To use them, turn the option off for that type:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RewriteLevel OptimizeForBandwidth;
pagespeed CssPreserveURLs off;
pagespeed EnableFilters combine_css;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRewriteLevel OptimizeForBandwidth
ModPagespeedCssPreserveURLs off
ModPagespeedEnableFilters combine_css
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RewriteLevel OptimizeForBandwidth
pagespeed CssPreserveURLs off
pagespeed EnableFilters combine_css
```

</div>

## Links

- [PageSpeed filters](/docs/filters/) — every filter, what it does and which level enables it
- [Configuration](/docs/configuration/) — general configuration directives
- [Run an A/B experiment](/docs/experiments/) — measure a filter on part of your visitors
