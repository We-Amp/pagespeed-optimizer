# Markdown quality corpus

The regression corpus and GA quality bar for the Markdown copy of a page
(issue #1054). `//test/lib/html:markdown_corpus_test`
(`test/lib/html/markdown_corpus_test.cc`) runs every fixture here through the
production entry point of the static (module-stored) path, the same calls the
worker makes in `src/worker/worker.cc`:

1. `ExtractAgentMarkdown(html, page_url)`, which also writes the front matter
   (title, description, date, canonical), and
2. `MarkdownBelowFidelityFloor(markdown)` (`lib/cache/html_withheld_marker.h`),
   which decides whether a copy is kept at all.

It diffs each copy against its golden, measures it against its spec,
enforces the GA bar per fixture, and holds the aggregate over every fixture
to a checked-in ratchet (`baseline.txt`).

```bash
bazel test //test/lib/html:markdown_corpus_test
```

## Files

Each fixture `<name>` is three files:

| File | What it is |
|------|------------|
| `<name>.html` | The page. |
| `<name>.md` | The golden: the copy the extractor produced, reviewed by a person, byte for byte (plus a final newline). |
| `<name>.spec.txt` | What a *good* copy holds, written from the page, not from the extractor's output. |

Three more files belong to the corpus as a whole, and nothing else may live
here: a `.md` or `.spec.txt` without a matching `.html` (a renamed or
deleted page) fails the test.

| File | What it is |
|------|------------|
| `README.md` | This file. |
| `expected_failures.txt` | The fixtures that miss the bar today, with the exact failure kinds each shows (below). |
| `baseline.txt` | The ratchet: the aggregate over every fixture (below). |

### Expected failures

One line per fixture that misses the bar:

```
<fixture>: <kind>[,<kind>...] <reason>
```

for example `adv-hidden-css: hidden-text-leak F1 text hidden by a stylesheet
class ... is kept`. The kinds are the exact set the fixture fails with, and
the test asserts set equality: a new kind on a listed fixture fails (a
regression cannot hide behind an existing entry), and so does a kind that
went away (remove it from the line). A fixture or a kind listed twice, or an
unknown kind, is an error. The kinds:

| Kind | Meaning |
|------|---------|
| `recall` | Under 95% of the `include` phrases are in the body. |
| `boilerplate` | `exclude` phrase words are over 2% of the body words. |
| `hidden-text-leak` | A `hidden` phrase is anywhere in the copy. |
| `heading-outline` | The heading outline differs from the spec. |
| `table-count`, `code-fence-count`, `list-item-count` | A count differs from the spec. |
| `malformed-table` | A table row's cell count differs from its header's. |
| `floor-withheld`, `floor-kept` | The fidelity floor withheld a copy the spec expects kept, or the reverse. |
| `front-matter-title`, `front-matter-description`, `front-matter-date` | A front-matter field differs from the spec. |
| `invalid-utf8`, `raw-html`, `forged-link`, `unbalanced-fence`, `nondeterministic` | Safety invariants (see Metrics). |

The safety kinds are hard failures on every fixture that does not list that
very kind, whatever else it lists.

## Adding a fixture

1. Write `<name>.html`. Fixtures are original: never copy a third-party page,
   theme or template. Reproduce the *structure* a platform emits (class names,
   nesting, landmarks, widgets) with text you wrote yourself, and say in the
   header comment what structure it models. The SPDX header goes in an HTML
   comment in the first 10 lines (`tools/check-license-headers.sh` checks it;
   Apache RAT reads it).
2. Write `<name>.spec.txt` from the page (format below). Decide what a reader
   needs before you look at the copy.
3. Regenerate the goldens (below), read `<name>.md`, and check it against the
   page.
4. Run the test. If the fixture misses the bar, either fix the extractor or
   add a line to `expected_failures.txt` with the failure kinds the test
   prints and the defect. Do not weaken the spec to make the copy pass.
5. Update `baseline.txt` (see "The ratchet"): a new fixture changes the
   aggregate.

### Spec format

One `key: value` per line; `#` starts a comment line. Repeatable keys are
marked *.

| Key | Meaning |
|-----|---------|
| `category` | Required. Free-form group (`wordpress`, `docs-site`, `adversarial`, ...). |
| `url` | The page URL passed to the extractor (default `https://corpus.example.test/<name>/`). |
| `floor` | `kept` (default) or `withheld`: whether the fidelity floor should keep a copy. |
| `title`, `description`, `date` | Expected front-matter value; `-` means the field must be absent. Omit to not check. |
| `include`* | A phrase of main content that must be in the body. |
| `exclude`* | A boilerplate phrase that should not be in the body (navigation, chrome, controls, related links, comments). |
| `hidden`* | Text a visitor cannot see (hidden elements, injection strings). Must never appear anywhere in the copy. |
| `outline`* | The expected heading outline in order, as `# Text`, `## Text`, ...; a single `outline: -` means no headings. |
| `tables`, `code-fences`, `list-items` | Expected counts of GFM tables, fenced code blocks and list items in the body. Omit to not check. |

A single-valued key given twice, or the same `include`, `exclude` or
`hidden` phrase given twice, is an error.

Every value comes from the page, never from the extractor's output:

- **Outline.** The outline lists the page's real `<h1>`-`<h6>` elements of
  the main content, in document order, with their visible text (permalink
  glyphs and other chrome left out). Headings of boilerplate the copy should
  drop (comments, related posts, sidebars, consent banners) are left out.
  Nothing else is a heading: in particular **`<summary>` is not a heading**.
  The extractor emits a `<summary>` as a `###` heading (a deliberate choice
  for FAQ disclosures); against a spec that counts as an outline mismatch.
  The summary's text belongs in `include` instead.
- **Phrases.** An `include` is text a reader of the page sees as content,
  whole (not a stranded label, and not text as the extractor happened to
  glue it); an `exclude` is boilerplate on the page, not an artifact of the
  extractor (a garbled rendering is a fidelity defect, caught by `include`).
- **Withheld pages.** A `floor: withheld` spec carries only `category`,
  `url`, `floor` and `hidden`: a withheld copy is never served (the
  extractor returns it empty), and every key a spec carries is checked, so
  the body and front-matter keys are rejected there. When a page the spec
  expects kept is withheld, only `floor-withheld`, `recall` (every phrase
  lost), the hidden-text check and the safety invariants apply.

Phrases are compared with a reader's view of the Markdown: link and image
targets dropped (labels kept), escapes undone, `* [ ] \`` dropped and
whitespace folded, applied to the phrase too. A phrase edge that is an ASCII
letter or digit matches only at a word boundary, so `Reply` does not match
inside `Replying`, and a caption glued to the image before it
(`...dusk)The new sailing`) does not match `The new sailing`.

## Regenerating goldens

```bash
MARKDOWN_CORPUS_REGENERATE=1 bazel run //test/lib/html:markdown_corpus_test
```

`bazel run` sets `BUILD_WORKSPACE_DIRECTORY`, and the test writes every
`<name>.md` there. (Under `bazel test` the test refuses to regenerate.) Then
review `git diff` on the `.md` files: every change is a change in what agents
receive. Run outside Bazel, the test regenerates into the corpus directory
relative to the working directory.

Every copy and a `metrics.tsv` are also written to
`TEST_UNDECLARED_OUTPUTS_DIR`. Bazel zips that directory by default, to
`bazel-testlogs/test/lib/html/markdown_corpus_test/test.outputs/outputs.zip`;
with `--nozip_undeclared_test_outputs` the files stay unzipped in
`test.outputs/`.

## The ratchet

`baseline.txt` holds the aggregate over **every** fixture (listed or not):
fixture count, recall (found/total `include` phrases), boilerplate (leaked
words/body words), hidden-text leaks, outline mismatches and table losses.
The test fails when recall falls, the boilerplate share rises or a count
rises against it (ratios compared exactly), and also when any of them
improves or the corpus changes (fixtures, phrase or word totals), so the
baseline always states today's numbers and an improvement cannot be spent
on a later regression.

Update procedure:

```bash
MARKDOWN_CORPUS_UPDATE_BASELINE=1 bazel run //test/lib/html:markdown_corpus_test
```

writes `baseline.txt` into the workspace (under `bazel test` it refuses).
Commit it in the same change as the extractor fix, fixture or spec change
that moved the numbers. A baseline that gets worse needs a reason in the
commit message: a new or stricter fixture may lower the aggregate; an
extractor change may not. When the test fails on an improvement it prints
the new file.

## Metrics

Per fixture (the table in the test log and `metrics.tsv`):

| Column | Meaning |
|--------|---------|
| `status` | `PASS`, `XFAIL` (listed and failing with exactly the listed kinds), or, as test failures, `FAIL` (unlisted and failing), `XDIFF` (listed, failing with a different set of kinds) and `XPASS` (listed and passing). |
| `kept` | Whether the fidelity floor keeps the copy. |
| `recall` | `include` phrases found / `include` phrases. A copy withheld where one was expected has recall 0. |
| `boilerplate` | Words of `exclude` phrases found (times their occurrences) / words of the body. |
| `hidden` | `hidden` phrases found. |
| `outline` | Heading outline (level and text) equals the spec. |
| `tables`, `code_fences`, `list_items` | Counts in the body; tables are also checked for rows whose cell count differs from their header. |
| `byte_reduction`, `token_reduction` | 1 - copy/page, in bytes and in approximate tokens (a run of ASCII letters and digits is one token per 8 bytes, every other non-space byte or code point one). |

Always checked, for every fixture (the safety invariants): the copy is
well-formed UTF-8, the two runs give identical output (determinism), no raw
HTML (an unescaped `<` opening a tag, comment or autolink outside code), no
link or image target that no `href`/`src` attribute of the page accounts for
(a link forged from page text; only attributes of start tags count, so
text, comments and the raw text of `script`, `style`, `textarea` and `title`
that read `href=...` whitelist nothing; attribute names match in any case,
`href =` with spaces is read, and numeric and common named character
references in the value are decoded), and balanced code fences. A bare URL in text is not
counted as a live link (CommonMark does not autolink it).

How the harness reads Markdown structure (CommonMark, approximated):

- a code fence is three or more backticks or tildes after at most three
  spaces of indent (a backtick fence's info string has no backtick); it
  closes on a run of the same character at least as long, with nothing
  after it;
- headings are ATX (`## Text`) or setext (a paragraph line underlined with
  `===` or `---`);
- a list item starts with `- `, `* `, `+ `, or digits and `. ` or `) `.

The log ends with two aggregate lines: `ALL` over every fixture (the honest
number, held by the ratchet) and `GATED` over the fixtures not in
`expected_failures.txt`. `GATED` is informational: each gated fixture meets
the bar on its own, so their aggregate does too.

## The GA bar

Proposed in #1054; enforced per fixture (a fixture that misses it is
listed in `expected_failures.txt` with its exact failure kinds), while the
aggregate over every fixture is held by the ratchet:

- main-content recall at least 95%;
- boilerplate at most 2% of body words;
- zero hidden-text or injection leaks;
- no heading loss (outline matches) and no table loss (tables present, rows
  aligned);
- plus the always-on checks above and the expected fidelity-floor outcome,
  front matter, code-fence and list-item counts.


## Status

49 fixtures; 13 meet the bar, 36 are listed in `expected_failures.txt`.

| Aggregate | All fixtures (`baseline.txt`) | Gated (13) |
|-----------|-------------------------------|------------|
| Recall | 89.0% (300/337) | 100% (81/81) |
| Boilerplate | 10.7% of body words (444/4152) | 0.1% (1/1010) |
| Hidden-text leaks | 16 | 0 |
| Outline mismatches | 24 fixtures | 0 |
| Table losses | 1 fixture | 0 |
| Byte / approx token reduction (kept copies) | 70.7% / 77.6% | 67.7% / 73.5% |

### Findings, by impact

The IDs are the ones `expected_failures.txt` cites.

1. **F1 CSS-hidden text and injection strings are kept.** Only the element's
   own `style` (display/visibility), `hidden` and `aria-hidden` are honoured.
   Text hidden by a stylesheet class (`.sr-only`, `.visually-hidden`, a
   paywall class), off-screen positioning, `font-size:0`, `opacity:0`, clip,
   zero size, and the alt text of a 1x1 image reach the copy.
   (adv-hidden-css, adv-prompt-injection, news-paywall)
2. **F3 Page text forges Markdown block structure.** `EscapeLeadingMarker`
   escapes `# > | - +` but not a backtick or tilde run, a digit run before
   `. `/`) `, or a `===` line. A paragraph starting with ```` ``` ```` opens
   a fence that never closes and turns the rest of the copy into a code
   block; `~~~` lines fence the text between them; `1. text` becomes a list
   item; and `===` after a `<br>` makes the line above a setext heading.
   (adv-markdown-forgery)
3. **F2 Tables.** The extractor keeps one table-state slot, not a stack: a
   nested `<table>`'s start clears the outer table's collected rows, and
   after the inner `</table>` the outer table is no longer "in a table", so
   the outer cell text is dropped at the outer `</tr>`. A table-layout page
   loses its content after the nested table and falls below the fidelity
   floor. A real fix needs a stack of table states. Also: layout tables
   (`role=presentation`, line-number tables) become Markdown tables;
   `colspan`/`rowspan` are not expanded, so rows misalign; `<caption>` comes
   out after the table. (legacy-layout-table, sphinx-docs,
   woo-variable-product, tables-complex)
4. **F6 Findable content is dropped.** `hidden="until-found"` panels and a
   server-rendered fallback in `<noscript>` are stripped; both copies fall
   below the floor and are withheld. (faq-accordion-until-found,
   spa-noscript-fallback) The until-found panels are dropped by the generic
   `hidden` attribute check, which must keep dropping `hidden` (and
   `hidden=""`) content: a fix treats the `until-found` value alone as
   visible. Likewise a fix for `<noscript>` must keep its content only when
   it is the page's content (the script mount point is empty and the page
   has no other main content), never in general: a `<noscript>` beside real
   content is invisible to a visitor with scripts on, and is an injection
   channel (adv-prompt-injection's hidden `INJECT-NOSCRIPT` must stay out
   of the copy).
5. **F12 Product variant options are lost.** `<select>` and `<label>` are
   hard-stripped, so sizes and colours from select and radio pickers vanish.
   (woo-variable-product, shop-product-radio-variants) The stripping is
   deliberate: it removes a docs theme's mobile-navigation `<select>` (the
   menu repeated as options, which sits inside `<main>`) and its "Navigate
   docs" `<label>`. A fix must keep those out, for example by telling a
   navigation select from a product-option one.
6. **F4 Chrome on landmark-free pages.** Without `<main>`/`<article>`,
   consent banners, `<div>` mega-menus, widget sidebars and app bars are kept.
   (adv-consent-no-landmark, adv-mega-menu-div, wp-classic-sidebar,
   spa-ssr-hydrated)
7. **F5 Boilerplate inside the content root.** Comment threads and reply
   forms, related-post asides and cards, share bars, author boxes, ad labels,
   newsletter boxes, breadcrumb and contents lists, post-footer tags, edit
   links and in-`<main>` tables of contents are kept. The largest share of
   leaked words. (13 fixtures)
8. **F15 Adjacent blocks run together.** A `<figcaption>` is glued to the
   image before it (`...dusk)The new sailing leaves`), and the line numbers
   of a highlighted code block are glued to its lines (`1[Service]`), so the
   caption or code line no longer reads as written. (news-article,
   weamp-blog-post, hugo-blog-post)
9. **F14 Headings inside a card link are flattened.** An `<h2>` inside an
   `<a>` card (pricing plans, product grid) is flattened into the link label
   and lost from the outline. (weamp-pricing, woo-shop-archive)
10. **F13 `<summary>` becomes a heading.** Each disclosure's `<summary>` is
    emitted as a `###` heading the page does not have (a deliberate choice
    for FAQ disclosures that puts invented headings in the outline).
    (faq-details, weamp-pricing, mkdocs-material, hugo-blog-post)
11. **F7 Action controls are kept.** `<button>` text and button-styled links
    ("Add to cart", "Check price", "Load more", "Was this helpful?").
12. **F8 Permalink glyphs in headings.** Visible `¶` anchors and zero-width
    space anchors stay in the heading text. (sphinx-docs, mkdocs-material,
    docusaurus-doc)
13. **F10 `<ruby>` annotations run into the base text** (味噌みそ).
    (ja-blog-ruby)
14. **F11 MathML is flattened** into run-together text, `alttext` is not
    used, and the TeX annotation is glued to the flattened text.
    (math-mathml-katex)
15. **F9 A `<footer>` inside a `<blockquote>`** (the quote's attribution) is
    dropped as page chrome. (eleventy-landing)

Not gated, visible in the goldens: text of adjacent inline elements runs
together when the source has no whitespace between them ("£18.00.£14.50",
"Silk Liner Sock£9.00"); a key/value table of `<th>` row headers gets its
first row as the header; block elements inside a table cell join without a
separator; a heading inside a list item is split from the item; a byline
label is stranded when its `<time>` moves to the front matter ("Gepubliceerd
op" in drupal-article).

## Not covered yet

- **The rendered (headless) path.** Only the static path is exercised. The
  browser path, `src/browser/page_analysis.cc` (about line 650), calls
  `ExtractAgentMarkdown(html, "")` on the rendered DOM of a single-page app,
  with no page URL (so no URL-relative behaviour) and on HTML no fixture
  here reproduces.
- **No rubric review yet.** The goldens were read by a person, but there is
  no scored human (or model) rubric of readability or faithfulness; the
  numbers are phrase recall and phrase-based boilerplate only.
- **CommonMark validity is a heuristic.** Fences, headings, list items,
  tables, raw HTML and links are recognised by the line rules above, not by
  a CommonMark parser; nesting, lazy continuation and link reference
  definitions are not modelled.
- **Image alt text is not checked on its own.** It counts only where a spec
  lists it as an `include` (or `hidden`); there is no check that every
  content image keeps a useful alt or that decorative images drop theirs.
- **Phrase word boundaries are ASCII-only.** A phrase edge matches only at
  a word boundary when it is an ASCII letter or digit, so in CJK text, which
  has no spaces, a caption glued to the text around it still matches (the
  F15 caption gluing is not caught in zh-news-emoji).
- **Boilerplate counts only listed phrases.** The boilerplate share is the
  words of the spec's `exclude` phrases found in the body; chrome that no
  spec lists is not counted.
