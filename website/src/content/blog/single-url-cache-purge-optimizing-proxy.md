---
title: 'Cache purge in an optimizing proxy: what one URL touches'
description: 'Purging one URL reaches more than one cache entry. How the native module validates purges at lookup time, and why the optimizer worker deletes instead.'
date: 2026-06-13
lastUpdated: 2026-12-26
tags: ["caching", "cache-invalidation", "architecture", "wordpress", "operations"]
product: "2.0"
draft: false
---
You change one stylesheet on your origin, fire a purge for its URL, and expect the next request to serve the new bytes. In an optimizing proxy, that URL maps to several cache entries, and some of what needs to go lives in the [metadata cache](/how-it-works/metadata-cache/), not under that URL at all.

This matters more now than it used to. The [WeAmp Cache Control for ModPageSpeed](/wordpress/) plugin calls the purge API every time you publish, update, or delete a post, so a purge fires on routine edits, not just the occasional manual one. That plugin is a [control plane, not a cache](/blog/wordpress-server-side-page-cache-plugin/): it decides when to fire, and the proxy decides what the call reaches.

mod_pagespeed ships in two deployments, and they purge in different ways. The native module (nginx from the apt and yum repositories, Apache, IIS) records the purge and checks it at lookup time. The optimizer worker setup (a thin nginx module in front of the pagespeed-optimizer worker, as in the pagespeed-nginx image, the Helm chart and the sidecar) deletes the entry on the spot.

## One source URL, many cache entries

mod_pagespeed does not cache "the optimized version" of a resource. It caches whichever variant fits the request that asked for it.

Take `/images/hero.jpg`. A phone on a slow connection with Save-Data on gets a small AVIF. A desktop on a retina display gets a larger one. A browser that only speaks WebP gets WebP. In the optimizer worker setup, the thin nginx module encodes these differences in a 32-bit capability mask (image format, viewport class, pixel density, Save-Data, transfer encoding), and each variant is stored for its mask. One source image can expand into dozens of stored outputs: the [worker configuration reference](/docs/worker-configuration/#proactive-variant-generation) puts the ceiling at 37 variants for a single image with all proactive generation enabled.

So a purge that only removed the original bytes would leave every variant behind, and the proxy would keep serving the old AVIF to phones while the desktop saw the new file. That is the first part of the fan-out.

The second part is subtler. A CSS file is cached as optimized CSS, and its URL also appears *inside other cached artifacts*. If `extend_cache` rewrote a reference to it into a content-hashed URL, that rewrite decision lives in the metadata cache, the small records that remember "for this input, here is the optimized output and its hash." In the worker setup, a cached page that inlined or combined the file carries its fingerprint too. Change the file and those downstream decisions are stale, even though none of them is stored under the file's own URL.

A purge has to reach everything that depends on these bytes, wherever it is stored, not only the entry under this key.

## The native module: record the purge, check at lookup

The obvious implementation is to walk the caches and delete every key that touches the URL. The Apache PageSpeed designers looked at that approach in 2012–2013, in the mod_pagespeed 1.x line, and rejected it. Each variant was stored under its own key, so to delete a resource you would have had to reconstruct every metadata key that *might* reference it, across every variant and every page that pulled it in. There was no clean way to enumerate them. The original notes called the deleting class "very tricky" and supporting wildcard patterns under it "hard, if not impossible."

So they built lookup-time validation instead, and the native module still works that way. Per-URL purge needs `EnableCachePurge on`, which is off by default. A purge deletes nothing in the moment. It adds a record to a purge set: the URL and the time of the purge. A purge of `*` sets a global invalidation timestamp instead. The purge set lives in a file on the cache path, `cache.purge` by default, written under a lock and polled by every process that uses that cache path, so every server process on the node picks it up within a few seconds.

On the next lookup, before a cached entry is trusted, it is checked against those records. An HTTP cache entry written before its URL's purge time, or before the global timestamp, is treated as a miss and fetched again. Metadata records get the same check one level down: each one lists the input URLs it was built from, with their dates, and a record is thrown out when any of those inputs was purged after its date. That is how a purge of a stylesheet reaches the rewrite decisions built from it, without anyone looking for them.

That inverts the hard problem. Instead of finding every dependent entry up front, you let each entry prove its own freshness when it is next read. Stale variants and stale references fall away as they are touched. The cost moves to read time, where a timestamp comparison is cheap, and off the purge path, where the enumeration was intractable.

## The bounded purge set, and why it would rather over-flush

Lookup-time validation needs somewhere to keep the purge records, and that store cannot grow forever. A site that purges thousands of URLs a day would otherwise build up an unbounded list that every lookup has to consult.

The native module caps the purge set at 25,000 bytes. When a new record does not fit, it evicts the oldest record, but it does not just drop it: it raises the global invalidation timestamp to that record's purge time, so everything cached before then is treated as stale. Dropping the record outright would mean serving stale content for a URL someone asked to purge. A spilled purge set costs some re-optimization work; under-invalidating would cost correctness.

One refinement: the purge set is shared by every site on the cache path, so a spill flushes all of them. A purge sent through a per-site admin page is therefore not allowed to evict. When the set is full, that purge is refused with an error and nothing is written, and the caller can repeat the purge from the global admin page, which is allowed to evict. A purge through the HTTP `PURGE` method or the global admin page may evict and spill as described above.

## The optimizer worker setup: a purge deletes immediately

The worker stores variants differently, and that removes the enumeration problem. All the variants of a resource (every format, viewport, density, Save-Data and encoding combination) plus the internal sentinel records for the URL live as alternates under a *single* cache key, not one key per mask. [Cache key derivation and alternate fallback](/blog/cache-key-derivation-and-alternate-fallback/) walks through how that key is built and how the variants hang off it; [sentinel cache keys](/blog/sentinel-cache-keys-and-103-early-hints/) covers the reserved records that ride along under the same key.

With every variant under one key, there is nothing to enumerate. A purge is a synchronous `remove_sync(key)` against that key, which drops every variant and every sentinel for the URL in one operation per scheme and site. There is no purge record and no timestamp comparison at read time: the entry is gone when the purge returns, the next request is served from origin, and the variants are rebuilt in the background. The thin nginx module reads the same memory-mapped cache volume, so it stops serving the purged entry at once.

One more piece handles concurrency. The worker can be building a fresh variant in the background when a purge lands, and a plain delete could let that in-flight write bring pre-purge content back. So the worker bumps a per-URL *purge generation* and removes the key under one lock. A background write that started before the bump is fenced out when it tries to commit: it sees the newer generation and is dropped rather than writing stale bytes back. A full purge resets the whole cache volume the same way, under the same lock, and writes a new volume generation that the thin module polls, so it reopens the fresh volume instead of reading the old one.

## Strict versus reference: HTML and resources differ

The original design drew a line here between two kinds of purge.

When you purge an **HTML page**, the only thing to invalidate is what is stored under that page's own URL. In the worker setup that is the cached page and its variants. The native module does not cache HTML pages, so a page purge there only drops the per-page records kept under that URL. The page references resources, but those resources are not wrong just because the HTML changed. This is the strict case: invalidate this entry, and nothing else. It is narrow on purpose, because nuking unrelated metadata on every HTML edit would throw away optimization work for no reason.

When you purge a **resource** (a stylesheet, a script, an image), the entry itself is not the whole story. Every cached decision that *references* that resource is now suspect: the metadata that recorded its rewrite, and, where pages are cached (the worker setup), any page that embedded it. In the native module, the input-URL check on metadata records covers the first, and there is no second: HTML is rewritten on each response. The worker's purge is strict in both cases: it removes what is stored under the purged URL and nothing stored under another URL. A cached page that inlined CSS from a purged stylesheet stays until that page is purged, revalidated or expires.

The original authors framed it as a choice between invalidating "that entry only" and invalidating "all potential references to the resource." In the native module, one purge call covers both cases without you telling it which is which. In the worker setup, purge the page as well as the resource when the page embeds it.

## What this means in practice

- **Purge is per server, or per pod.** A purge only acts on the cache of the node that received it. The native module records it in that node's purge set; the worker deletes the key from that instance's cache volume. Either way, in a multi-server deployment you have to send the purge to every node. mod_pagespeed does not propagate purges across servers, as the [cache modes docs](/docs/cache-modes/#multi-server-deployments) state. In the Helm chart each pod has its own cache volume, so with more than one replica the purge has to reach every pod, not just the Service. Front a fleet with a small fan-out script or a config-management hook.
- **A full flush exists in both.** The native module takes `purge=*` from its global admin page, or a touched [`cache.flush` file](/docs/cache-modes/#flush-the-entire-cache) (up to 2.13.0 only with `EnableCachePurge` off); the worker takes a full purge through its cache API, which resets the volume. The targeted purge handles the common case, and the full flush is the floor to fall back to.
- **You often do not need to purge at all.** Assets under content-hashed URLs invalidate themselves: change the bytes, the hash changes, and the old URL is never requested again. [Why optimized URLs carry a content hash](/blog/content-hash-urls/) covers that path. Purge is for the cases where the URL stays put and the content moves underneath it.
- **For routine deploys, [conditional revalidation](/blog/conditional-revalidation-304-vs-active-purge/) is usually cheaper than purge.** It keeps optimized variants when only the HTML changed, instead of forcing a rebuild. The [Cache-Control guide](/docs/cache-control/) walks through when to reach for which.

One thing the original authors floated but never built into the open-source product: a publish/subscribe channel to push invalidations across a cluster automatically. That was a hosted-platform idea. In the shipping product, propagation is your job, which is the tradeoff for a self-hosted proxy with no central coordinator.

The [features overview](/features/) has the full picture.

---

*The cache-invalidation design in this post descends from the original mod_pagespeed work in the Apache PageSpeed project — Srihari Sukumaran's "Cache invalidation of URL patterns" (2012), Ilya Grigorik's "Cache Purge API" (2013), and Joshua Marantz's "Flushing individual cache entries" (2013), released under the Apache License 2.0. We-Amp was an initial committer on that project alongside the original Google engineers. mod_pagespeed is an open-source project originally developed at Google; the current mod_pagespeed is developed by We-Amp B.V. and is not affiliated with or endorsed by Google.*
