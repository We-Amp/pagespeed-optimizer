---
title: 'mod_pagespeed and scoped CSS: shadow DOM, @scope'
description: 'How mod_pagespeed handles <style scoped>, styles in declarative shadow DOM and the CSS @scope rule: which filters move them, and the workaround.'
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
HTML parser was not `<template>`-aware at all. The archive is read-only, so
#965 still shows as open.

The short answer, per feature:

- **`<style scoped>`**: mod_pagespeed leaves it where you put it. No current
  browser scopes it, so its rules already apply to the whole page.
- **Styles inside `<template>`, including declarative shadow DOM**: before
  mod_pagespeed VERSION_TBD, `move_css_to_head`, `move_css_above_scripts`,
  `combine_css` and `prioritize_critical_css` can pull a `<style>` or
  stylesheet `<link>` out of a shadow root. The component loses its styles and
  the page picks them up. Fixed in VERSION_TBD
  ([We-Amp/mod_pagespeed#1013](https://github.com/We-Amp/mod_pagespeed/issues/1013));
  the [workaround](#workaround-for-earlier-versions) for earlier versions is
  one `DisableFilters` line.
- **`@scope`**: CSS rewriting passes it through unchanged. A prelude-less
  `@scope` takes its scope from its parent element. From VERSION_TBD an inline
  `<style>` holding one stays in place; a linked stylesheet holding one can
  still move. Give the rule an explicit selector.
- **Scripts and images inside `<template>`**: not fixed yet
  ([#1014](https://github.com/We-Amp/mod_pagespeed/issues/1014)); the
  workaround covers it.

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

The meaning of that `<style>` element depends on where it sits, and that is the
problem for an optimizer. Filters such as `move_css_to_head` assume a
stylesheet means the same thing anywhere in the document, so gathering
stylesheets into `<head>` changes when they load and nothing else. Move a
scoped block to `<head>` and its rules cover the whole page.

The attribute never shipped broadly. Firefox supported it from version 21 to 54
and then removed it; Chrome had it behind a flag from version 20 to 36 and
dropped it. The HTML standard removed it, and [caniuse](https://caniuse.com/style-scoped)
lists it as deprecated with `@scope` as the replacement.

## What replaced it

**Shadow DOM.** A web component attaches a shadow root, and styles inside that
root apply only to the shadow tree. Page styles do not reach in, apart from
inherited properties and custom properties, and the component's styles do not
leak out. For server-rendered pages there is declarative shadow DOM: a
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
16.4 and Firefox since 123, so all three engines have supported it since February 2024
([caniuse](https://caniuse.com/declarative-shadow-dom),
[web.dev](https://web.dev/articles/declarative-shadow-dom)). Lit's server
renderer (`@lit-labs/ssr`) emits each component's shadow root this way and the
client hydrates it ([Lit docs](https://lit.dev/docs/ssr/client-usage/)).

**The `@scope` at-rule.** The CSS-only successor. A scope root and an
optional scope limit restrict which elements a block of rules can match:

```css
@scope (.article-body) to (figure) {
  img { border: 1px solid #ccc; }
}
```

That styles images inside `.article-body`, but not images inside a `<figure>`
within it. `@scope` is supported in Chrome and Edge 118, Safari 17.4 and
Firefox 146 ([caniuse](https://caniuse.com/css-cascade-scope)); MDN marks it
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

Three rules follow from how browsers treat this markup.

**Template content is inert.** The parser puts the children of a `<template>`
into a separate document fragment. Nothing in it renders, no stylesheet in it
applies to the page, and scripts can clone or rewrite it before it is used. A
declarative shadow root is the case where the parser attaches a shadow root to
the parent element right away and puts the template's content in it. That
content belongs to the shadow tree, not to the page.

**A shadow boundary changes what a style means.** A `<style>` inside a shadow
root styles the shadow tree. The same `<style>` in `<head>` styles the
document. Moving it across the boundary is not a load-order change. Take the
`<user-card>` example above and move its `<style>` to `<head>`: the card's
paragraph loses its styles, and every `<p>` on the page gets `margin: 0` and
weight 600. A stylesheet `<link>` inside the template behaves the same way, and
merging it into a combined page-level stylesheet breaks it the same way.

**Position-dependent styles stay put.** A `<style scoped>` block and a
prelude-less `@scope` block get their scope from their parent element. Move
them and they apply somewhere else.

Rewriting a stylesheet in place is still fine: minifying a `<style>` inside a
template does not change which elements it applies to.

## What mod_pagespeed does with each

**`<style scoped>`.** The two filters that relocate stylesheets,
[`move_css_to_head`](/docs/filters/move_css_to_head/) and
[`move_css_above_scripts`](/docs/filters/move_css_above_scripts/), treat a
`<style scoped>` block as a barrier, the same way they treat `<noscript>`: the
block stays where the author put it, and styles after it are not moved past it.
`outline_css`, `inline_import_to_link` and the critical CSS filters skip scoped
blocks too. That is what #965 asked for.

**`@scope`.** The CSS parser keeps at-rules it does not interpret as verbatim
text, so an `@scope` block passes through `rewrite_css` unchanged: the rules
inside it are not minified, and not damaged either. Before VERSION_TBD the move
filters could lift a body `<style>` holding a prelude-less `@scope` block out
of its section. From VERSION_TBD they leave such a `<style>` where it is and do
not move later styles past it, since that would change the order of rules in
the cascade. `combine_css` does not append such a stylesheet to a combination that
starts with another one, and `prioritize_critical_css` leaves it as it is.

Two cases are not covered. A linked stylesheet holding such a rule can still be
moved, because the move filters decide before the stylesheet's content is
fetched. A stylesheet pulled in through `@import` is not checked. So the advice
stays the same: give the rule an explicit prelude (`@scope (.pricing)`) and it
means the same thing wherever the stylesheet ends up.

**Templates and declarative shadow DOM.** Before the fix for
[We-Amp/mod_pagespeed#1013](https://github.com/We-Amp/mod_pagespeed/issues/1013),
the CSS filters did not treat `<template>` as a boundary. The move filters
could lift a `<style>` or stylesheet `<link>` out of a declarative shadow
root, and `combine_css`, which is a core filter, could merge a `<link>` inside
a template with stylesheet links before it. The result is the failure described
above: an unstyled component and its rules applied to the page.

This is fixed in mod_pagespeed VERSION_TBD. CSS filters no longer move,
combine or defer stylesheets into, out of or across any `<template>`, with or
without `shadowrootmode`. That covers `move_css_to_head`,
`move_css_above_scripts`, `combine_css` and `prioritize_critical_css`. A
`<script>` or `</head>` inside a template is never used as the place to move
page styles to. The markup around a template is optimized as before.

Two parser fixes back this up: a stray end tag inside a template no longer
closes it early ([#1015](https://github.com/We-Amp/mod_pagespeed/pull/1015)),
and a `</template>` inside SVG `<foreignObject>` now closes the template, as in
a browser ([#1018](https://github.com/We-Amp/mod_pagespeed/pull/1018)).

**Scripts and images inside templates.** Some script and image filters still
treat template content as page content. `combine_javascript` can merge a
template's script with page scripts, `defer_javascript` rewrites scripts it
cannot find again at run time, and `lazyload_images`, `dedup_inlined_images`,
`defer_iframe` and `inline_preview_images` can put their helper script inside
a template, where it never runs. That is tracked in
[#1014](https://github.com/We-Amp/mod_pagespeed/issues/1014) and not fixed
yet.

## Workaround for earlier versions

On versions before VERSION_TBD, four CSS filters are involved. Check first
with a single request:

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

On any version, if a page has scripts or lazy-loaded images inside
templates, also disable the script and image filters from the list above on
those paths until #1014 ships. Only the ones you have enabled matter;
`combine_javascript` is a core filter. For nginx:

```nginx
location /app/ {
    pagespeed DisableFilters combine_javascript,defer_javascript,lazyload_images,dedup_inlined_images,defer_iframe,inline_preview_images;
}
```

The Apache and IIS forms follow the same pattern as above.

If a component still changes with these off, remove the other CSS filters one
at a time through the same query parameter and disable the one that makes the
difference. The [CSS filters reference](/docs/css-filters/) lists them, and
[Filter selection](/docs/filter-selection/#disablefilters) explains how
`DisableFilters` combines with the rest of your configuration.

## Checklist for site owners

- Search your templates for `<style scoped>`. Browsers ignore the attribute, so
  the rules already apply to the whole page. Replace it with `@scope` or a
  component.
- Prefer `@scope (selector)` over a prelude-less `@scope`, above all in a
  linked stylesheet, if your pages run `move_css_to_head` or
  `move_css_above_scripts`.
- If you server-render web components, view the source of an optimized page and
  confirm each `<template shadowrootmode>` still holds its own `<style>`,
  `<link>` and `<script>` elements.
- Run the query-parameter comparison above before and after an upgrade.
  [Is it working?](/docs/is-it-working/) has the steps for checking what the
  module changed.
- Purge cached HTML in any CDN after you upgrade or change filters, so visitors
  stop getting pages rewritten under the old configuration.

For the other archived upstream issues and the versions that fixed them, see
[Long-standing upstream issues, resolved](/blog/long-standing-upstream-issues-resolved/).

---

*mod_pagespeed is an open-source project originally developed at Google; the current mod_pagespeed is developed by We-Amp B.V. and is not affiliated with or endorsed by Google.*
