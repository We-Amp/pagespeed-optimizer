---
title: PageSpeed Optimizer — faster pages without touching your app
description: A cache-side optimizer for nginx, Apache and IIS that rewrites images, CSS and HTML after the response leaves your origin.
canonical: https://corpus.example.test/
---

# Faster pages, no code changes

PageSpeed Optimizer sits beside your web server and rewrites what it serves: images become WebP or AVIF, render-blocking CSS is inlined, and HTML is trimmed before it reaches the browser.

[Install in five minutes](/docs/install/)

## What it does

### Image transcoding

- Each image is encoded once per format and viewport, then served from cache on every later hit.

### Critical CSS

- The styles the first screen needs are inlined; the rest load without blocking paint.

### Agent-ready copies

- Crawlers that ask for Markdown get a clean text copy of the page instead of the full document.

## Common questions

**Does it change my origin?**

No. The optimizer works on the responses your origin already sends.

**What happens when the worker is down?**

The web server keeps serving the original response; nothing breaks.
