---
title: 'mod_pagespeed and scoped CSS: shadow DOM, @scope'
description: 'Which mod_pagespeed filters move <style scoped>, styles in declarative shadow DOM and the CSS @scope rule, what changed, and the workaround for older versions.'
date: 2026-11-29
author: 'Otto van der Schaaf'
tags: ['css', 'mod_pagespeed', 'web-components', 'filters', 'history']
product: '1.1'
draft: true
---

Two issues in the archived Apache Incubator tracker cover mod_pagespeed and
scoped CSS. [#625, "Handle scoped CSS when browsers support it"](https://github.com/apache/incubator-pagespeed-mod/issues/625)
was filed in 2013, when `<style scoped>` was still in the HTML draft, and it
already named web components as the harder case. It was merged into
[#965, "Don't relocate scoped style tags"](https://github.com/apache/incubator-pagespeed-mod/issues/965),
a 2014 report of a page whose layout broke because mod_pagespeed moved a
scoped style block into `<head>`. A 2016 comment on #965 pointed out that the
HTML parser did not know about `<template>` at all. The archive is read-only,
so #965 still shows as open.

Status today:

- `<style scoped>`: left where you put it. No current browser scopes it.
- Styles inside `<template>`, including declarative shadow DOM: before
  mod_pagespeed VERSION_TBD, four CSS filters can pull a `<style>` or
  stylesheet `<link>` out of a shadow root. Fixed in VERSION_TBD
  ([We-Amp/mod_pagespeed#1013](https://github.com/We-Amp/mod_pagespeed/issues/1013)).
  For earlier versions the [workaround](#workaround-for-earlier-versions) is
  one `DisableFilters` line.
- `@scope`: passes through CSS rewriting unchanged. From VERSION_TBD an inline
  `<style>` holding a prelude-less `@scope` stays in place; a linked
  stylesheet can still move, so give the rule a selector.
- Scripts and images inside `<template>`: left alone from VERSION_TBD
  ([#1019](https://github.com/We-Amp/mod_pagespeed/pull/1019)).

## What scoped CSS meant in 2013

Put a `<style scoped>` element inside a section of the page, and its rules
apply only to that section:

```html
<article>
  <style scoped>
    p { color: firebrick; }
  </style>
  <p>Red.</p>
</article>
<p>Not red.</p>
```

That element means something different depending on where it sits, and an
optimizer moves elements around. Filters such as `move_css_to_head` assume a
stylesheet means the same thing anywhere in the document, so gathering
stylesheets into `<head>` changes only when they load. Move a scoped block to
`<head>` and its rules cover the whole page.

The attribute never shipped broadly. Firefox had it from version 21 to 54,
and Chrome only behind a flag from 20 to 36. The
HTML standard dropped it, and [caniuse](https://caniuse.com/style-scoped)
lists it as deprecated with `@scope` as the replacement.

## What replaced it

Shadow DOM took its place. A web component attaches a shadow root, and styles inside that
root apply only to the shadow tree. Page styles do not reach in, apart from
inherited and custom properties, and the component's styles do not leak out.
For server-rendered pages there is declarative shadow DOM: a
`<template shadowrootmode="open">` element that the HTML parser turns into a
shadow root on its parent element.

```html
<user-card>
  <template shadowrootmode="open">
    <style>
      p { margin: 0; font-weight: 600; }
    </style>
    <p><slot></slot></p>
  </template>
  Ada Lovelace
</user-card>
```

Chrome and Edge have supported `shadowrootmode` since version 111, Safari since
16.4 and Firefox since 123, so all three engines have had it since February 2024
([caniuse](https://caniuse.com/declarative-shadow-dom),
[web.dev](https://web.dev/articles/declarative-shadow-dom)). Lit's server
renderer (`@lit-labs/ssr`) emits each component's shadow root this way and the
client hydrates it ([Lit docs](https://lit.dev/docs/ssr/client-usage/)).

The `@scope` at-rule is the CSS-only successor. A scope root and an optional
scope limit restrict which elements a block of rules can match:

```css
@scope (.article-body) to (figure) {
  img { border: 1px solid #ccc; }
}
```

Images inside `.article-body` get the border, except those in a `<figure>`. `@scope` is supported in Chrome and Edge 118, Safari 17.4 and
Firefox 146 ([caniuse](https://caniuse.com/css-cascade-scope)). MDN marks it
[Baseline 2026, newly available](https://developer.mozilla.org/en-US/docs/Web/CSS/@scope).

Leave the prelude out and you get the old positional meaning back. The scope
root becomes the parent element of the stylesheet's owner node, the `<style>`
or `<link>` that holds the rule ([CSS Cascade 6](https://drafts.csswg.org/css-cascade-6/#scope-limits)):

```html
<section class="pricing">
  <style>
    @scope {
      h2 { font-size: 1.25rem; }
    }
  </style>
  <h2>Plans</h2>
</section>
```

That block means "the section I am in", as `<style scoped>` did.

## What an optimizer must not do

Template content is inert. The parser puts the children of a `<template>`
into a separate document fragment. Nothing in it renders, and no stylesheet in
it applies to the page. For a
declarative shadow root, the parser attaches a shadow root to the parent
element right away and puts the template's content there.

Moving a style across a shadow boundary changes what it styles. Take the
`<style>` from the `<user-card>` example to `<head>` and the card's paragraph loses its styles, while every `<p>` on the page gets
`margin: 0` and weight 600. A stylesheet `<link>` inside the template breaks
the same way when it is merged into a page-level combined stylesheet.

A `<style scoped>` block or a prelude-less `@scope` block takes its scope from
its parent element, so it has to stay where it is.

Rewriting in place is safe. Minifying a `<style>` inside a template doesn't
change which elements it matches.

## What mod_pagespeed does with each

### `<style scoped>`

The two filters that relocate stylesheets,
[`move_css_to_head`](/docs/filters/move_css_to_head/) and
[`move_css_above_scripts`](/docs/filters/move_css_above_scripts/), treat a
`<style scoped>` block as a barrier, as they do `<noscript>`. The block stays
where the author put it and later styles are not moved past it.
`outline_css`, `inline_import_to_link` and the critical CSS filters skip scoped
blocks too. That is what #965 asked for.

### `@scope`

The CSS parser keeps at-rules it does not interpret as verbatim text, so an
`@scope` block passes through `rewrite_css` unchanged and unminified. Before
VERSION_TBD the move filters could lift a body `<style>` holding a
prelude-less `@scope` block out of its section. From VERSION_TBD they leave
such a `<style>` where it is and do not move later styles past it, since that
would reorder rules in the cascade. `combine_css` no longer appends such a
stylesheet to a combination that starts with another one, and
`prioritize_critical_css` leaves it alone.

This misses two cases. A linked stylesheet holding such a rule can still be
moved, because the move filters decide before the stylesheet's content is
fetched. A stylesheet pulled in through `@import` is not checked. Give the rule
an explicit prelude (`@scope (.pricing)`) and it means the same thing wherever
the stylesheet ends up.

### Templates and declarative shadow DOM

Before the fix for
[We-Amp/mod_pagespeed#1013](https://github.com/We-Amp/mod_pagespeed/issues/1013),
the CSS filters did not treat `<template>` as a boundary. The move filters
could lift a `<style>` or stylesheet `<link>` out of a declarative shadow
root, and `combine_css`, a core filter, could merge a `<link>` inside a
template with stylesheet links before it.

From mod_pagespeed VERSION_TBD, `move_css_to_head`, `move_css_above_scripts`,
`combine_css` and `prioritize_critical_css` do not move, combine or defer
stylesheets into, out of or across any `<template>`, with or without
`shadowrootmode`. A `<script>` or `</head>` inside a template is never used as
the place to move page styles to. Markup around a template is optimized as
before.

The same release fixes two parser bugs around templates. A stray end tag
inside a template no longer closes it early
([#1015](https://github.com/We-Amp/mod_pagespeed/pull/1015)), and a
`</template>` inside SVG `<foreignObject>` now closes the template, as a
browser does ([#1018](https://github.com/We-Amp/mod_pagespeed/pull/1018)).

### Scripts and images inside templates

Before VERSION_TBD, some script and image filters treat template content as
page content. `combine_javascript` can merge a template's script with page
scripts, `defer_javascript` rewrites scripts it cannot find again at run time,
and `lazyload_images`, `dedup_inlined_images`, `defer_iframe` and
`inline_preview_images` can put their helper script inside a template, where it
never runs.

From VERSION_TBD these filters, `lazyload_images` in native mode included,
leave content inside a template alone and never insert a helper script inside
one ([#1019](https://github.com/We-Amp/mod_pagespeed/pull/1019)). With
`defer_javascript` on, scripts in a declarative shadow root are not deferred.
They run while the page is parsed, before the page's deferred scripts, so they
cannot rely on a deferred page script having run. Before VERSION_TBD they did
not run at all.

## Workaround for earlier versions

Before VERSION_TBD, four CSS filters are involved. To test, turn them off for
one request:

```
https://example.com/page/?PageSpeedFilters=-move_css_to_head,-move_css_above_scripts,-combine_css,-prioritize_critical_css
```

If you set a [`RequestOptionOverride`](/docs/configuration/#requestoptionoverride)
token, add `&PageSpeedRequestOptionOverride=<token>` or the module ignores the
filter list.

If the component renders correctly with that query and not without it, turn
the four filters off for the paths that serve web components. On Apache, in
the matching `<Location>` or `<Directory>` block, or in that directory's
`.htaccess` without the wrapper:

```apache
<Location /app/>
    ModPagespeedDisableFilters move_css_to_head,move_css_above_scripts,combine_css,prioritize_critical_css
</Location>
```

On nginx, in the `location` block:

```nginx
location /app/ {
    pagespeed DisableFilters move_css_to_head,move_css_above_scripts,combine_css,prioritize_critical_css;
}
```

On IIS, under a `path:` match rule in `pagespeed.config`:

```text
path:^/app/.*
pagespeed DisableFilters move_css_to_head,move_css_above_scripts,combine_css,prioritize_critical_css
```

On the same versions, if a page has scripts or lazy-loaded images inside
templates, also disable whichever of the script and image filters above you
have enabled on those paths (`combine_javascript` is a core filter). On
nginx:

```nginx
location /app/ {
    pagespeed DisableFilters combine_javascript,defer_javascript,lazyload_images,dedup_inlined_images,defer_iframe,inline_preview_images;
}
```

Apache and IIS follow the same pattern.

If a component still changes with these off, remove the other
[CSS filters](/docs/css-filters/) one at a time through the query parameter.
[Filter selection](/docs/filter-selection/#disablefilters) explains how
`DisableFilters` combines with the rest of your configuration.

## What to check on your site

- Search your templates for `<style scoped>`. Browsers ignore the attribute, so
  its rules already apply to the whole page. Replace it with `@scope` or a
  component.
- If your pages run `move_css_to_head` or `move_css_above_scripts`, give
  each `@scope` a selector (`@scope (.pricing)`), especially in a linked
  stylesheet.
- If you server-render web components, view the source of an optimized page and
  check that each `<template shadowrootmode>` still holds its own `<style>`,
  `<link>` and `<script>` elements.
- If you use `defer_javascript`, check that scripts inside a declarative
  shadow root do not depend on a deferred page script.
- Run the query-parameter comparison before and after an upgrade
  ([Is it working?](/docs/is-it-working/) has the steps).
- Purge cached HTML in any CDN after you upgrade or change filters.

For the other archived upstream issues and the versions that fixed them, see
[Long-standing upstream issues, resolved](/blog/long-standing-upstream-issues-resolved/).

---

*mod_pagespeed is an open-source project originally developed at Google; the current mod_pagespeed is developed by We-Amp B.V. and is not affiliated with or endorsed by Google.*
