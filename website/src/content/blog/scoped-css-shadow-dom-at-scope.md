---
title: 'mod_pagespeed and scoped CSS: shadow DOM and @scope'
description: 'What happened to <style scoped>, how mod_pagespeed treats shadow DOM, declarative shadow roots and the CSS @scope rule, and what to check on your pages.'
date: 2026-11-29
author: 'Otto van der Schaaf'
tags: ['css', 'mod_pagespeed', 'web-components', 'filters', 'history']
product: '1.1'
draft: true
---

If you searched for mod_pagespeed and scoped CSS, you probably landed on one of
two issues in the archived Apache Incubator tracker. [#625, "Handle scoped CSS
when browsers support it"](https://github.com/apache/incubator-pagespeed-mod/issues/625),
was filed in 2013 when `<style scoped>` was still in the HTML draft. It was
merged into [#965, "Don't relocate scoped style tags"](https://github.com/apache/incubator-pagespeed-mod/issues/965),
a 2014 report of a page whose layout broke because a scoped style block was
moved into `<head>`. The archive is read-only, so #965 still shows as open.

The short answer: `<style scoped>` is gone from the web platform, and
mod_pagespeed leaves it where you put it. The idea behind it lives on in shadow
DOM and in the CSS `@scope` rule, and both have their own rules about what an
HTML optimizer may move. This post covers each one, what mod_pagespeed does with
it, and what to check on your own pages.

## What scoped CSS meant in 2013

The proposal was simple. Put a `<style scoped>` element inside a section of the
page, and its rules apply only to that section:

```html
<article>
  <style scoped>
    p { color: firebrick; }
  </style>
  <p>Red.</p>
</article>
<p>Not red.</p>
```

The meaning of that `<style>` element depends on where it sits. That is the
whole problem for an optimizer. Filters such as `move_css_to_head` work on the
assumption that a stylesheet means the same thing anywhere in the document, so
gathering stylesheets into `<head>` changes when they load and nothing else.
Move a scoped block to `<head>` and its rules now cover the whole page.

The attribute never shipped broadly. Firefox supported it from version 21 to 54
and then removed it; Chrome kept it behind a flag and dropped it. The HTML
standard removed it, and [caniuse](https://caniuse.com/style-scoped) lists it as
deprecated with `@scope` as the replacement.

## What replaced it

Two features now cover what `<style scoped>` was for.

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
16.4 and Firefox since 123, so every major engine has it since 2024 ([caniuse](https://caniuse.com/declarative-shadow-dom),
[web.dev](https://web.dev/articles/declarative-shadow-dom)). Lit's server-side
renderer emits each component's shadow root this way and hydrates it on the
client ([Lit docs](https://lit.dev/docs/ssr/client-usage/)), and other
frameworks that render web components on the server do the same.

**The `@scope` at-rule.** This is the CSS-only successor. A scope root and an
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

There is one form of `@scope` that brings back the old positional meaning. In an
inline `<style>` element you can leave the prelude out, and the scope root
becomes the style element's parent:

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

That block means "the section I am in", exactly like `<style scoped>` did.

## What an optimizer must not do

Three rules follow from how browsers treat this markup.

**Template content is inert.** The parser puts the children of a `<template>`
into a separate document fragment. Nothing in it renders, no stylesheet in it
applies to the page, and scripts can clone or rewrite it before it is ever
used. A declarative shadow root is the special case where the parser attaches
that content to the parent element right away, but it still belongs to the
shadow tree, not to the page.

**A shadow boundary changes what a style means.** A `<style>` inside a shadow
root styles the shadow tree. The same `<style>` in `<head>` styles the
document. Moving it across the boundary is not a load-order change. Take the
`<user-card>` example above and move its `<style>` to `<head>`: the card's
paragraph loses its styles, and every `<p>` on the page gets `margin: 0` and
bold text. A stylesheet `<link>` inside the template has the same problem.
Combining it with page stylesheets or inlining it into a page-level `<style>`
breaks it the same way.

**Position-dependent styles stay put.** A `<style scoped>` block and a
prelude-less `@scope` block get their scope from their parent element. Move
them and they apply somewhere else, or nowhere.

What an optimizer can still do is rewrite the bytes of a stylesheet in place:
minifying a `<style>` inside a template does not change which elements it
applies to.

## What mod_pagespeed does with each

**`<style scoped>`.** The two filters that relocate stylesheets,
[`move_css_to_head`](/docs/filters/move_css_to_head/) and
[`move_css_above_scripts`](/docs/filters/move_css_above_scripts/), treat a
`<style scoped>` block as a barrier, the same way they treat `<noscript>`: the
block stays where the author put it, and styles after it are not moved past it.
The filters that outline styles into files, inline `@import`s or compute critical
CSS skip scoped blocks too. This is the fix #965 asked for, and the browsers
have since dropped the feature anyway.

**`@scope`.** The CSS parser keeps at-rules it does not interpret verbatim, so an
`@scope` block passes through CSS rewriting unchanged. The rules inside it are not
minified, but they are not damaged either. The move filters do not look inside a
`<style>` element, though. If a prelude-less `@scope` block sits in the `<body>`
and you run either move filter, the block can be moved out of its section. Give
the rule an explicit prelude (`@scope (.pricing)`) and it means the same thing
wherever it ends up.

**Templates and declarative shadow DOM.** Before the fix for
[We-Amp/mod_pagespeed#1013](https://github.com/We-Amp/mod_pagespeed/issues/1013),
CSS filters such as `move_css_to_head` could move a `<style>` or a stylesheet
`<link>` out of a `<template>`, including a declarative shadow root. The result
is the failure described above: an unstyled component and its rules applied to
the page. This is fixed in mod_pagespeed VERSION_TBD. Stylesheets inside a
template are no longer moved, combined or inlined across the template boundary,
and the markup around the template is optimized as before.

## Workaround for older versions

Neither move filter is a core filter, so on a default configuration you only
see this if you enabled one of them. Check first with a single request:

```
https://example.com/page/?PageSpeedFilters=-move_css_to_head,-move_css_above_scripts
```

If the component renders correctly with that query and not without it, turn the
two filters off for the paths that serve web components. On Apache, inside the
matching `<Location>` or `<Directory>` block, or in `.htaccess`:

```apache
<Location /app/>
    ModPagespeedDisableFilters move_css_to_head,move_css_above_scripts
</Location>
```

On nginx, in the `location` block:

```nginx
location /app/ {
    pagespeed DisableFilters move_css_to_head,move_css_above_scripts;
}
```

On IIS, under a `path:` match rule in `pagespeed.config`:

```text
path:^/app/.*
pagespeed DisableFilters move_css_to_head,move_css_above_scripts
```

If a component still changes with both filters off, compare responses with
other CSS filters removed one at a time through the same query parameter, and
disable the one that makes the difference. The full list of CSS filters is in
the [CSS filters reference](/docs/css-filters/). See
[Filter selection](/docs/filter-selection/#disablefilters) for how
`DisableFilters` combines with the rest of your configuration.

## Checklist for site owners

- Search your templates for `<style scoped>`. No current browser scopes it, so
  the rules already apply to the whole page. Replace it with `@scope` or a
  component.
- Prefer `@scope (selector)` over a prelude-less `@scope` in a body `<style>`
  if your pages run `move_css_to_head` or `move_css_above_scripts`.
- If you server-render web components, view the source of an optimized page and
  confirm each `<template shadowrootmode>` still holds its own `<style>` and
  `<link>` elements.
- Compare a component page with and without `?PageSpeedFilters=-move_css_to_head,-move_css_above_scripts`
  before and after an upgrade. [Is it working?](/docs/is-it-working/) has the
  steps for checking which filters ran.
- Purge cached HTML in any CDN after you upgrade or change filters, so visitors
  stop getting pages rewritten under the old configuration.

---

*mod_pagespeed is an open-source project originally developed at Google; the current mod_pagespeed is developed by We-Amp B.V. and is not affiliated with or endorsed by Google.*
