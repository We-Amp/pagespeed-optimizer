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

It diffs each copy against its golden, measures it against its spec, and
enforces the GA bar.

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

`expected_failures.txt` lists the fixtures that miss the bar today, one line
each: `<fixture>: <reason>`.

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
   add a line to `expected_failures.txt` naming the defect. Do not weaken the
   spec to make the copy pass.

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

Phrases are compared with a reader's view of the Markdown: link and image
targets dropped (labels kept), escapes undone, `* [ ] \`` dropped and
whitespace folded, applied to the phrase too.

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
`TEST_UNDECLARED_OUTPUTS_DIR` (`bazel-testlogs/test/lib/html/markdown_corpus_test/test.outputs/`).

## Metrics

Per fixture (the table in the test log and `metrics.tsv`):

| Column | Meaning |
|--------|---------|
| `status` | `PASS`, `XFAIL` (listed and failing), or, as test failures, `FAIL` (unlisted and failing) and `XPASS` (listed and passing). |
| `kept` | Whether the fidelity floor keeps the copy. |
| `recall` | `include` phrases found / `include` phrases. A copy withheld where one was expected has recall 0. |
| `boilerplate` | Words of `exclude` phrases found (times their occurrences) / words of the body. |
| `hidden` | `hidden` phrases found. |
| `outline` | Heading outline (level and text) equals the spec. |
| `tables`, `code_fences`, `list_items` | Counts in the body; tables are also checked for rows whose cell count differs from their header. |
| `byte_reduction`, `token_reduction` | 1 - copy/page, in bytes and in approximate tokens (a run of ASCII letters and digits is one token per 8 bytes, every other non-space byte or code point one). |

Always checked, for every fixture: the copy is well-formed UTF-8, the two runs
give identical output (determinism), no raw HTML (an unescaped `<` opening a
tag, comment or autolink outside code), no link or image target that no
`href`/`src` attribute of the page accounts for (a link forged from page
text), and balanced code fences. A bare URL in text is not counted as a live
link (CommonMark does not autolink it).

The log ends with two aggregate lines: `ALL` over every fixture (the honest
number) and `GATED` over the fixtures not in `expected_failures.txt`.

## The GA bar

Proposed in #1054; enforced per fixture and, over the gated fixtures, in
aggregate:

- main-content recall at least 95%;
- boilerplate at most 2% of body words;
- zero hidden-text or injection leaks;
- no heading loss (outline matches) and no table loss (tables present, rows
  aligned);
- plus the always-on checks above and the expected fidelity-floor outcome,
  front matter, code-fence and list-item counts.

## Status (first run)

49 fixtures; 16 meet the bar, 33 are listed in `expected_failures.txt`.

| Aggregate | All fixtures | Gated (16) |
|-----------|--------------|------------|
| Recall | 91.1% (298/327) | 100% |
| Boilerplate | 11.5% of body words | 0.1% |
| Hidden-text leaks | 16 | 0 |
| Outline mismatches | 20 fixtures | 0 |
| Table losses | 1 fixture | 0 |
| Byte / approx token reduction (kept copies) | 70.7% / 77.6% | 68.1% / 74.3% |

### Findings, by impact

The IDs are the ones `expected_failures.txt` cites.

1. **F1 CSS-hidden text and injection strings are kept.** Only the element's
   own `style` (display/visibility), `hidden` and `aria-hidden` are honoured.
   Text hidden by a stylesheet class (`.sr-only`, `.visually-hidden`, a
   paywall class), off-screen positioning, `font-size:0`, `opacity:0`, clip,
   zero size, and the alt text of a 1x1 image reach the copy.
   (adv-hidden-css, adv-prompt-injection, news-paywall)
2. **F3 A paragraph starting with ``` opens a fence that never closes.**
   `EscapeLeadingMarker` escapes `# > | - +` but not a backtick (or `~`) run,
   so page text can turn the rest of the copy into a code block.
   (adv-markdown-forgery)
3. **F2 Tables.** Content after a nested table is lost (the inner
   `</table>` resets the outer table's state), so a table-layout page falls
   below the fidelity floor; layout tables (`role=presentation`, line-number
   tables) become Markdown tables; `colspan`/`rowspan` are not expanded, so
   rows misalign; `<caption>` comes out after the table.
   (legacy-layout-table, sphinx-docs, woo-variable-product, tables-complex)
4. **F6 Findable content is dropped.** `hidden="until-found"` panels and a
   server-rendered fallback in `<noscript>` are stripped; both copies fall
   below the floor and are withheld. (faq-accordion-until-found,
   spa-noscript-fallback)
5. **F12 Product variant options are lost.** `<select>` and `<label>` are
   hard-stripped, so sizes and colours from select and radio pickers vanish.
   (woo-variable-product, shop-product-radio-variants)
6. **F4 Chrome on landmark-free pages.** Without `<main>`/`<article>`,
   consent banners, `<div>` mega-menus, widget sidebars and app bars are kept.
   (adv-consent-no-landmark, adv-mega-menu-div, wp-classic-sidebar,
   spa-ssr-hydrated)
7. **F5 Boilerplate inside the content root.** Comment threads and reply
   forms, related-post asides and cards, share bars, author boxes, ad labels,
   newsletter boxes, breadcrumb and contents lists, post-footer tags, edit
   links and in-`<main>` tables of contents are kept. The largest share of
   leaked words. (12 fixtures)
8. **F7 Action controls are kept.** `<button>` text and button-styled links
   ("Add to cart", "Check price", "Load more", "Was this helpful?").
9. **F8 Permalink glyphs in headings.** Visible `¶` anchors and zero-width
   space anchors stay in the heading text. (sphinx-docs, mkdocs-material,
   docusaurus-doc)
10. **F10 `<ruby>` annotations run into the base text** (味噌みそ).
    (ja-blog-ruby)
11. **F11 MathML is flattened** into run-together text and `alttext` is not
    used. (math-mathml-katex)
12. **F9 A `<footer>` inside a `<blockquote>`** (the quote's attribution) is
    dropped as page chrome. (eleventy-landing)

Not gated, visible in the goldens: text of adjacent inline elements runs
together when the source has no whitespace between them ("£18.00.£14.50",
"Silk Liner Sock£9.00"); a key/value table of `<th>` row headers gets its
first row as the header; block elements inside a table cell join without a
separator; a heading inside a list item is split from the item.
