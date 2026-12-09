#!/usr/bin/env node
// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Build-time generator for the /examples/ optimization gallery.
//
// For every entry in website/src/data/examples.ts it fetches the demo page from
// the live Apache + mod_pagespeed 1.1 backend twice — once with optimization off
// (the "before") and once with only that filter enabled (the "after") — captures
// a source diff, and measures the byte/request impact. The result is written to
// website/src/data/examples-data.json, which the Astro pages read at build time.
//
// Resource-rewriting filters are ASYNC on a cold cache: the first request for a
// novel filter set returns pass-through HTML and the rewritten variant only
// appears once the worker has processed it. We therefore poll the "after" URL
// until the body both differs from the "before" body and is stable across two
// consecutive fetches, backing off between polls so a slow rewrite gets a longer
// window for the same number of requests. This run also serves as a cache
// warm-up for those URLs.
//
// Every request is made as a current desktop browser (user agent and Accept
// header), because that is what a visitor's frame shows: several filters
// (image inlining, lazyload_images, defer_javascript, the beacon filters) act
// only for a browser. When the body does not settle that way, the after page is
// polled once more without a browser user agent. settle-status.mjs then records
// why an example has or lacks a diff as its `status` (settled | header | beacon
// | not-applied | unsettled); see README.md.
//
// Each before and after page is also opened in headless Chromium to record how
// tall and how wide it lays out in a gallery frame (heightBefore, heightAfter,
// widthBefore, widthAfter). The run fails, and leaves examples-data.json
// alone, when an example that applied in the committed data no longer does
// (see "Regressions" in README.md).
//
// Usage (Node >= 22, run after the demo backend is deployed; the page sizes
// need the website's dev dependencies: `cd website && npm ci && npx
// playwright install chromium`):
//   node tools/examples-gallery/generate.mjs
//   node tools/examples-gallery/generate.mjs --only combine_css,rewrite_images
//   node tools/examples-gallery/generate.mjs --allow-regression   # accept a regression
//   node tools/examples-gallery/generate.mjs --no-render          # skip the page sizes
//   DEMO_ORIGIN=https://demo-httpd-1.1.modpagespeed.com node tools/examples-gallery/generate.mjs

import { fileURLToPath } from "node:url";
import { dirname, resolve } from "node:path";
import { writeFileSync } from "node:fs";
import { createRequire } from "node:module";
import {
  extractCssRefs,
  extractResources,
  resolveRefs,
} from "./extract-resources.mjs";
import { resourceFetchUrl } from "./resource-fetch-url.mjs";
import {
  classifySettle,
  findRegressions,
  legacyStatus,
  materialSignature,
} from "./settle-status.mjs";

const __dirname = dirname(fileURLToPath(import.meta.url));
const WEBSITE = resolve(__dirname, "../../website");

const { EXAMPLES, DEMO_ORIGIN, beforeUrl, afterUrl } = await import(
  resolve(WEBSITE, "src/data/examples.ts")
);

const OUT = resolve(WEBSITE, "src/data/examples-data.json");

// ---- tunables --------------------------------------------------------------
const POLL_ATTEMPTS = 12; // max polls waiting for async rewrite to settle
const FALLBACK_POLL_ATTEMPTS = 6; // max polls of the retry without a browser UA
const POLL_INTERVAL = 1000; // ms before the second poll ...
const POLL_BACKOFF = 1.5; // ... growing by this factor ...
const POLL_INTERVAL_MAX = 8000; // ... up to this (12 polls span about 60 s)
// A current desktop browser, for filters that act only for one.
const BROWSER_UA =
  "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 " +
  "(KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36";
const MAX_DIFF_LINES = 120; // cap source-diff length stored per example
const MAX_BODY_CHARS = 8000; // cap raw HTML stored per side
const MAX_RESOURCE_BYTES = 8 * 1024 * 1024; // skip absurdly large subresources
const MAX_RESOURCES = 200; // per page, including those found in CSS
const ACCEPT = "text/html,image/avif,image/webp,*/*";
// Page sizes: each page is laid out at the width of one gallery frame on a
// desktop screen (two frames side by side in the 1152px content column), in a
// 1px-tall viewport so the document height is the content's height. A page wider
// than the frame is laid out again at its own width, as the gallery then draws
// it scaled down, and its height is measured at that width.
const FRAME_WIDTH = 530;
const RENDER_SETTLE_MS = 500; // after the load event (deferred scripts run on load)
const RENDER_TIMEOUT_MS = 30000;
// The module's beacon endpoints (Apache and nginx defaults).
const BEACON_URL = /\/(?:mod|ngx)_pagespeed_beacon\b/;

const ORIGIN = process.env.DEMO_ORIGIN || DEMO_ORIGIN;
const onlyArg = process.argv.indexOf("--only");
const ONLY =
  onlyArg !== -1 ? new Set(process.argv[onlyArg + 1].split(",")) : null;
const ALLOW_REGRESSION = process.argv.includes("--allow-regression");
const NO_RENDER = process.argv.includes("--no-render");

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function fetchText(url, userAgent = BROWSER_UA) {
  const headers = { "Accept-Encoding": "identity", "Accept": ACCEPT };
  if (userAgent) headers["User-Agent"] = userAgent;
  const res = await fetch(url, { headers, redirect: "follow" });
  const body = await res.text();
  return { status: res.status, headers: res.headers, body };
}

// Fetch one subresource as the browser would. Returns its size in bytes and,
// for a stylesheet, its text (to follow its url() and @import references), or
// null when it could not be fetched.
async function fetchResource(url) {
  try {
    const res = await fetch(url, {
      headers: {
        "Accept-Encoding": "identity",
        "Accept": ACCEPT,
        "User-Agent": BROWSER_UA,
      },
    });
    if (!res.ok) return null;
    const len = res.headers.get("content-length");
    if (len && Number(len) > MAX_RESOURCE_BYTES) return { bytes: Number(len), css: null };
    const buf = await res.arrayBuffer();
    const isCss = /\btext\/css\b/i.test(res.headers.get("content-type") || "");
    return {
      bytes: buf.byteLength,
      css: isCss ? new TextDecoder().decode(buf) : null,
    };
  } catch {
    return null;
  }
}

async function measure(html, pageUrl) {
  // The page's own references, then (breadth-first) those of every stylesheet
  // it loads, imported stylesheets included.
  const resources = extractResources(html, pageUrl, { css: true });
  const seen = new Set(resources);
  let resourceBytes = 0;
  let counted = 0;
  for (let i = 0; i < resources.length && i < MAX_RESOURCES; i++) {
    const u = resources[i];
    // Unchanged URLs are fetched with optimization off on both sides; see
    // resource-fetch-url.mjs.
    const r = await fetchResource(resourceFetchUrl(u, ORIGIN));
    if (r == null) continue;
    resourceBytes += r.bytes;
    counted++;
    if (r.css == null) continue;
    for (const ref of resolveRefs(extractCssRefs(r.css), u)) {
      if (!seen.has(ref)) {
        seen.add(ref);
        resources.push(ref);
      }
    }
  }
  const resourceCount = Math.min(resources.length, MAX_RESOURCES);
  return {
    htmlBytes: Buffer.byteLength(html, "utf8"),
    requestCount: 1 + resourceCount, // the document + its subresources
    resourceCount,
    resourceBytes,
    resourcesMeasured: counted,
  };
}

// ---- page sizes (headless Chromium) ----------------------------------------
let browserPromise = null;
async function browserContext() {
  if (NO_RENDER) return null;
  browserPromise ??= (async () => {
    try {
      const require = createRequire(resolve(WEBSITE, "package.json"));
      const { chromium } = require("@playwright/test");
      const browser = await chromium.launch();
      const context = await browser.newContext({
        userAgent: BROWSER_UA,
        viewport: { width: FRAME_WIDTH, height: 1 },
      });
      // Never report back to the demo host. The beacon filters
      // (prioritize_critical_images, prioritize_critical_css,
      // resize_rendered_image_dimensions, inline_preview_images, ...) learn
      // what is above the fold from real browsers; a report from this
      // 1px-tall, frame-wide viewport would teach them a layout no visitor
      // has.
      await context.route(BEACON_URL, (route) => route.abort());
      return { browser, context };
    } catch (err) {
      // Without the website's dev dependencies there is no browser; the run
      // goes on and keeps the sizes already recorded.
      console.log(`(page sizes skipped: ${err.message.split("\n")[0]})`);
      return null;
    }
  })();
  return browserPromise;
}

// How the page lays out in a gallery frame: { width, height } in CSS pixels,
// or null when it could not be loaded.
async function renderSize(url) {
  const b = await browserContext();
  if (!b) return null;
  const page = await b.context.newPage();
  try {
    await page.goto(url, { waitUntil: "load", timeout: RENDER_TIMEOUT_MS });
    await page.waitForTimeout(RENDER_SETTLE_MS);
    const size = () =>
      page.evaluate(() => {
        const d = document.documentElement;
        const body = document.body;
        return {
          width: Math.max(d.scrollWidth, body ? body.scrollWidth : 0),
          height: Math.max(d.scrollHeight, body ? body.scrollHeight : 0),
        };
      });
    let { width, height } = await size();
    if (width > FRAME_WIDTH) {
      await page.setViewportSize({ width, height: 1 });
      await page.waitForTimeout(100);
      ({ height } = await size());
    }
    return { width: Math.round(width), height: Math.round(height) };
  } catch {
    return null;
  } finally {
    await page.close();
  }
}

// Minimal LCS line diff. Returns [{ t: ' '|'-'|'+', s }]. Inputs capped upstream.
function lineDiff(a, b) {
  const A = a.split("\n");
  const B = b.split("\n");
  const n = A.length;
  const mm = B.length;
  const dp = Array.from({ length: n + 1 }, () => new Int32Array(mm + 1));
  for (let i = n - 1; i >= 0; i--) {
    for (let j = mm - 1; j >= 0; j--) {
      dp[i][j] =
        A[i] === B[j]
          ? dp[i + 1][j + 1] + 1
          : Math.max(dp[i + 1][j], dp[i][j + 1]);
    }
  }
  const out = [];
  let i = 0;
  let j = 0;
  while (i < n && j < mm) {
    if (A[i] === B[j]) {
      out.push({ t: " ", s: A[i] });
      i++;
      j++;
    } else if (dp[i + 1][j] >= dp[i][j + 1]) {
      out.push({ t: "-", s: A[i] });
      i++;
    } else {
      out.push({ t: "+", s: B[j] });
      j++;
    }
  }
  while (i < n) out.push({ t: "-", s: A[i++] });
  while (j < mm) out.push({ t: "+", s: B[j++] });
  return out;
}

// Collapse long unchanged runs so the stored diff stays focused on the change.
function condenseDiff(diff) {
  const CTX = 3;
  const keep = new Array(diff.length).fill(false);
  for (let i = 0; i < diff.length; i++) {
    if (diff[i].t !== " ") {
      for (
        let k = Math.max(0, i - CTX);
        k <= Math.min(diff.length - 1, i + CTX);
        k++
      )
        keep[k] = true;
    }
  }
  const out = [];
  let skipped = 0;
  for (let i = 0; i < diff.length; i++) {
    if (keep[i]) {
      if (skipped > 0) {
        out.push({
          t: "@",
          s: `… ${skipped} unchanged line${skipped === 1 ? "" : "s"} …`,
        });
        skipped = 0;
      }
      out.push(diff[i]);
    } else {
      skipped++;
    }
  }
  return out.slice(0, MAX_DIFF_LINES);
}

// Canonicalize attribute reflow — FOR DIFF PURPOSES ONLY.
//
// mod_pagespeed re-serializes a tag whose attributes were authored across
// several lines onto a single line. That reformatting is purely cosmetic, but a
// line-based diff reports every wrapped line as a -/+ pair, drowning the real
// change (a rewritten `src`, a dropped attribute) in reflow noise. Before
// diffing we collapse each tag's interior whitespace runs — spaces AND newlines
// — to a single space on BOTH sides, so a tag that was merely reflowed onto one
// line compares equal to its multi-line original. We also fold the rewriter's
// cosmetic self-close spacing (`attr/>` vs `attr />`) and a stray space before a
// tag's closing `>` to one canonical form.
//
// This runs ONLY for the stored `diff` (and therefore the material-change
// signature, which is derived from `diff`). Byte/request MEASUREMENTS and the
// stored `before.html` / `after.html` are computed from the RAW body and are
// untouched — the detail page still shows verbatim source.
//
// This is a display heuristic, not an HTML parser: we track a coarse in-tag
// state and skip over quoted attribute values so a `>` inside a value does not
// prematurely close the tag. Text between tags is left verbatim, preserving the
// line structure where real content changes live. Limitation: unbalanced quotes
// or a `<`/`>` inside an UNQUOTED attribute value fall back to naive behaviour —
// acceptable for a cosmetic diff normalizer.
function canonicalizeForDiff(html) {
  let out = "";
  let i = 0;
  const n = html.length;
  while (i < n) {
    if (html[i] !== "<") {
      out += html[i++];
      continue;
    }
    // Consume a whole tag, collapsing interior whitespace runs to one space.
    let tag = "<";
    i++;
    let quote = null;
    while (i < n) {
      const d = html[i];
      if (quote) {
        tag += d;
        if (d === quote) quote = null;
        i++;
      } else if (d === '"' || d === "'") {
        quote = d;
        tag += d;
        i++;
      } else if (d === ">") {
        tag += ">";
        i++;
        break;
      } else if (/\s/.test(d)) {
        while (i < n && /\s/.test(html[i])) i++; // skip the whole run
        tag += " ";
      } else {
        tag += d;
        i++;
      }
    }
    // Fold cosmetic closing spacing: `attr />` / `attr/>` → `/>`, `attr >` → `>`.
    tag = tag.replace(/\s*\/>$/, "/>").replace(/\s+>$/, ">");
    out += tag;
  }
  return out;
}

async function pollAfter(beforeBody, url, { userAgent = "browser", attempts = POLL_ATTEMPTS } = {}) {
  // "default" sends no User-Agent header of its own (Node's fetch default).
  const ua = userAgent === "browser" ? BROWSER_UA : null;
  const started = Date.now();
  let last = null;
  let lastHeaders = {};
  let lastStatus = 200;
  let lastDiffered = false;
  let everDiffered = false;
  let changedBody = null;
  let interval = POLL_INTERVAL;
  for (let attempt = 1; attempt <= attempts; attempt++) {
    const { status, headers, body } = await fetchText(url, ua);
    const differs = body !== beforeBody;
    const stable = last !== null && body === last;
    everDiffered ||= differs;
    if (differs) changedBody = body;
    last = body;
    lastHeaders = Object.fromEntries(headers);
    lastStatus = status;
    // Settle once the optimized body has differed from the original for two
    // consecutive polls. `stable` (byte-identical) catches resource-rewriting
    // filters once the async cache warms; `lastDiffered` catches HTML-injection
    // filters (lazyload, defer_javascript, instrumentation, GA, dns_prefetch)
    // whose injected markup carries a per-request nonce/beacon, so it never
    // byte-stabilizes but is unambiguously applied after the first differing poll.
    if (differs && (stable || lastDiffered)) {
      return pollResult(true, attempt);
    }
    lastDiffered = differs;
    if (attempt < attempts) {
      await sleep(interval);
      interval = Math.min(interval * POLL_BACKOFF, POLL_INTERVAL_MAX);
    }
  }
  // Did not settle into a stable, different state; return the last we saw.
  return pollResult(false, attempts);

  function pollResult(settled, n) {
    return {
      userAgent,
      settled,
      everDiffered,
      status: lastStatus,
      body: last ?? beforeBody,
      changedBody,
      headers: lastHeaders,
      psHeader: lastHeaders["x-mod-pagespeed"] || lastHeaders["x-page-speed"] || "",
      attempts: n,
      windowMs: Date.now() - started,
    };
  }
}

function trim(s) {
  return s.length > MAX_BODY_CHARS ? s.slice(0, MAX_BODY_CHARS) + "\n…" : s;
}

function pct(before, after) {
  if (!before) return 0;
  return Math.round(((before - after) / before) * 100);
}

async function run() {
  const targets = EXAMPLES.filter((e) => !ONLY || ONLY.has(e.slug));
  console.log(
    `Generating gallery data for ${targets.length} example(s) against ${ORIGIN}\n`,
  );

  const out = {
    generated_at: new Date().toISOString(),
    origin: ORIGIN,
    examples: {},
  };

  for (const ex of targets) {
    const bUrl = beforeUrl(ex).replace(DEMO_ORIGIN, ORIGIN);
    const aUrl = afterUrl(ex).replace(DEMO_ORIGIN, ORIGIN);
    process.stdout.write(`• ${ex.slug} … `);
    try {
      const before = await fetchText(bUrl);
      if (before.status !== 200) {
        console.log(`SKIP (before HTTP ${before.status})`);
        out.examples[ex.slug] = { error: `before HTTP ${before.status}` };
        continue;
      }
      const beforeSide = { body: before.body, headers: Object.fromEntries(before.headers) };
      const polls = [await pollAfter(before.body, aUrl)];
      let verdict = classifySettle(beforeSide, polls);
      if (verdict.status === "not-applied" || verdict.status === "unsettled") {
        polls.push(
          await pollAfter(before.body, aUrl, {
            userAgent: "default",
            attempts: FALLBACK_POLL_ATTEMPTS,
          }),
        );
        verdict = classifySettle(beforeSide, polls);
      }
      const after = { ...polls[verdict.poll], body: verdict.body };

      const beforeMetrics = await measure(before.body, bUrl);
      const afterMetrics = await measure(after.body, aUrl);

      // Diff over reflow-canonicalized bodies so cosmetic attribute reflow does
      // not surface as -/+ pairs. Measurements + stored html stay raw (above).
      const diff = condenseDiff(
        lineDiff(
          canonicalizeForDiff(trim(before.body)),
          canonicalizeForDiff(trim(after.body)),
        ),
      );

      // Page sizes, after the capture so the after page is warm.
      const sizeBefore = await renderSize(bUrl);
      const sizeAfter = await renderSize(aUrl);

      out.examples[ex.slug] = {
        status: verdict.status,
        settled: verdict.settled,
        statusEvidence: verdict.evidence,
        attempts: after.attempts,
        psHeader: after.psHeader,
        before: { html: trim(before.body), ...beforeMetrics },
        after: { html: trim(after.body), ...afterMetrics },
        // Figures only for a settled capture: for any other status the after
        // page is not the filter's effect (an instrumented first visit, or
        // the original), so its numbers would mislead.
        savings: !verdict.settled ? null : {
          htmlBytesPct: pct(beforeMetrics.htmlBytes, afterMetrics.htmlBytes),
          requests: beforeMetrics.requestCount - afterMetrics.requestCount,
          resourceBytesPct: pct(
            beforeMetrics.resourceBytes,
            afterMetrics.resourceBytes,
          ),
          totalBytesPct: pct(
            beforeMetrics.htmlBytes + beforeMetrics.resourceBytes,
            afterMetrics.htmlBytes + afterMetrics.resourceBytes,
          ),
        },
        diff,
      };
      // Flat, so a reader needs no knowledge of the before/after shape.
      // Absent when the page could not be rendered.
      if (sizeBefore) {
        out.examples[ex.slug].heightBefore = sizeBefore.height;
        out.examples[ex.slug].widthBefore = sizeBefore.width;
      }
      if (sizeAfter) {
        out.examples[ex.slug].heightAfter = sizeAfter.height;
        out.examples[ex.slug].widthAfter = sizeAfter.width;
      }
      const s = out.examples[ex.slug].savings;
      console.log(
        `${verdict.status} (${verdict.evidence.requests}x, ${verdict.evidence.userAgent} UA)` +
          (sizeAfter ? `  ${sizeAfter.width}x${sizeAfter.height}` : "") +
          (s
            ? `  reqs ${s.requests >= 0 ? "-" : "+"}${Math.abs(s.requests)}  bytes -${s.totalBytesPct}%`
            : ""),
      );
    } catch (err) {
      console.log(`ERROR ${err.message}`);
      out.examples[ex.slug] = { error: err.message };
    }
  }

  const rendered = browserPromise && (await browserPromise);
  if (rendered) await rendered.browser.close();

  // Read the prior file (for the --only merge below, the regression check and
  // the no-churn check).
  let prev = null;
  try {
    prev = JSON.parse(
      await (await import("node:fs/promises")).readFile(OUT, "utf8"),
    );
  } catch {
    /* no prior file */
  }

  // An example that applied in the committed data and no longer does fails
  // the run, before anything is written. Only the examples captured in this
  // run are compared; one dropped from the catalog is not a regression.
  if (prev) {
    const regressions = findRegressions(prev.examples, out.examples);
    if (regressions.length) {
      console.log(`\n${regressions.length} example(s) no longer apply:`);
      for (const r of regressions) console.log(`  ${r.slug}: ${r.was} -> ${r.now}`);
      if (!ALLOW_REGRESSION) {
        console.log(
          "examples-data.json left as-is. Re-run once the demo is warm, or pass --allow-regression to record it.",
        );
        process.exitCode = 1;
        return;
      }
    }
  }

  // A page that was not rendered this run keeps the size recorded before.
  for (const [slug, e] of Object.entries(out.examples)) {
    const p = prev?.examples?.[slug];
    if (!p || e.error) continue;
    for (const k of ["heightBefore", "widthBefore", "heightAfter", "widthAfter"]) {
      if (e[k] == null && p[k] != null) e[k] = p[k];
    }
  }

  // Merge with existing file when running with --only so partial runs don't wipe data.
  if (ONLY && prev) {
    out.examples = { ...prev.examples, ...out.examples };
  }
  // Entries from before `status` existed get one derived from their stored
  // capture, so every entry carries it.
  for (const entry of Object.values(out.examples)) {
    if (entry.error || entry.status) continue;
    entry.status = legacyStatus(entry);
    entry.settled = entry.status === "settled";
    if (!entry.settled) entry.savings = null;
  }

  // Measuring a live, async, cache-stateful backend is jittery: poll `attempts`
  // and the summed subresource byte counts vary run-to-run even when nothing
  // meaningful changed. The stable, displayed signals are the source `diff`,
  // `settled`, and the `requests` delta (all deterministic from the HTML). If
  // none of those changed, leave the file byte-identical so the scheduled refresh
  // (refresh-examples-gallery.yml) only opens a PR on a real change — not on
  // measurement noise. (cf. the dep-scan daily cron, fixed to stop timestamp churn.)
  // See materialSignature in settle-status.mjs.
  const materialSig = materialSignature;
  // A file that does not record page sizes yet is updated once to add them.
  const sizesAdded = Object.entries(out.examples).some(
    ([slug, e]) => e.heightAfter != null && prev?.examples?.[slug]?.heightAfter == null,
  );
  if (
    prev &&
    prev.origin === out.origin &&
    !sizesAdded &&
    materialSig(prev.examples) === materialSig(out.examples)
  ) {
    console.log(
      "No material change (diff / settled / requests) — leaving examples-data.json as-is.",
    );
    return;
  }

  writeFileSync(OUT, JSON.stringify(out, null, 2) + "\n");
  const counts = {};
  for (const e of Object.values(out.examples)) {
    const k = e.error ? "error" : e.status;
    counts[k] = (counts[k] || 0) + 1;
  }
  console.log(`\nWrote ${OUT}`);
  console.log(
    "  " + Object.entries(counts).map(([k, n]) => `${k}: ${n}`).join("  "),
  );
  if (counts.unsettled || counts.error) {
    console.log(
      "  (unsettled/errored entries still render from whatever was captured)",
    );
  }
}

await run();
