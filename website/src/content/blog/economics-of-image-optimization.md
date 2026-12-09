---
title: 'Image CDN pricing vs self-hosted image optimization'
description: 'Image CDNs bill per GB, per transform, per stored image or by plan. Self-hosted mod_pagespeed costs a server, nothing per request. Worked example inside.'
date: 2026-02-07
lastUpdated: 2026-12-03
author: 'Otto van der Schaaf'
coverImage: '/images/economics-of-image-optimization-card.png'
coverImageAlt: 'Chart of monthly cost against image requests per month: the image CDN cost rises with traffic while the self-hosted cost stays flat, and the two lines cross at a break-even point.'
coverImageThumb: '/images/economics-of-image-optimization-card-384.webp'
tags: ['image optimization cost', 'image CDN', 'image CDN pricing', 'self-hosted image cdn', 'gdpr', 'economics']
draft: false
faq:
  - q: 'Is self-hosted image optimization cheaper than an image CDN?'
    a: 'It depends mostly on how many unique image variants the CDN transforms each month. In the worked example in this post, on a server whose plan includes its traffic, a 10,000-image catalog costs less on an image CDN below about 1 to 4 million image requests a month and less self-hosted above that, because self-hosted mod_pagespeed costs the same at any volume while the CDN bill grows with traffic. With 50,000 images, self-hosting costs less at any volume. If your host bills egress per GB at CDN-like rates, delivery costs about the same either way, and the comparison comes down to transformations against the server.'
  - q: 'Why can image CDN bills jump on renewal?'
    a: 'On credit-based plans, credits are consumed by transformations and delivery. As your catalog and traffic grow, credit consumption grows with them and renewal quotes rise. Some plans restructure tiers or apply quota cutoffs rather than overage billing, so you can hit a hard cap instead of a predictable overage. A self-hosted model has no usage-based input, so the bill does not move with traffic.'
  - q: 'Is mod_pagespeed a DIY tool like a standalone image server?'
    a: 'No. A standalone, self-hosted image server is another service to deploy and run, wired into your stack with URL rewriting and API calls, which is the ops burden critics cite. mod_pagespeed runs inside the web server you already have, or as an nginx reverse proxy in front of it, plus an async worker: Docker Compose in about five minutes, no URL rewriting, no API keys. It optimizes images on their original URLs automatically.'
  - q: 'Does self-hosting images help with GDPR and data sovereignty?'
    a: 'Routing image requests through a third-party CDN is a data transfer to a processor, which typically means a data processing agreement (DPA) and ongoing compliance review. mod_pagespeed decodes, transcodes, and serves images entirely on your own infrastructure, so user content never leaves your network — which is what GDPR and data-residency requirements are usually about.'
  - q: 'Are there bandwidth or per-transformation fees with self-hosted optimization?'
    a: 'No. There are no per-transformation, per-image, or vendor bandwidth fees. The software is licensed under Apache-2.0 and free to run; you pay for your own VM and the bandwidth your host already charges. Past the break-even point, additional image requests cost essentially nothing beyond that baseline host bandwidth.'
  - q: 'What happens to my images if the optimization service goes down?'
    a: 'With a rewriting CDN, an outage can slow or break image loading across the pages that depend on it. mod_pagespeed degrades gracefully: if the worker is down, nginx serves the original image from cache and the worker catches up on recovery, so images never fail to load.'
  - q: 'Does self-hosted image optimization work with the CDN I already use?'
    a: 'Yes. mod_pagespeed optimizes images at your origin, so the CDN in front caches and serves the optimized variants. An image keeps its URL and the format is chosen from the Accept header, so the CDN has to key its image cache on a normalized Accept value (AVIF, WebP or original), plus the device class and Save-Data where the optimizer worker sizes images per device. If your CDN cannot do that, bypass its cache for images. The CDN integration guide gives the settings.'
  - q: "Does an image CDN see my visitors' data?"
    a: "Yes. Every image request goes to the CDN, so it processes the visitor's IP address, user agent and referrer, and it holds copies of your images. Under the GDPR it is usually a data processor for your site. Self-hosted optimization keeps that data on infrastructure you choose. A CDN in front of your origin still sees the requests, so keeping them in the EU means a CDN that processes them in the EU, or none."
  - q: 'Is there a free image CDN?'
    a: 'Several image CDNs have a free tier, capped by transformations, GB delivered or stored images; past the cap you pay per unit or move to a paid plan. mod_pagespeed is free software under Apache-2.0 with no usage cap, but it is not a CDN. It runs on your own server, so you pay for that server, and a CDN in front of it adds edge delivery.'
---

An image CDN bills by usage: per GB delivered, per transformation, per stored image, or a plan tier that caps those. A self-hosted optimizer such as mod_pagespeed bills nothing per request. You pay for the server CPU that encodes each image variant once and the disk that caches it. Which one costs less depends mostly on how many unique image variants the CDN transforms each month. In the worked example below, on a server whose plan includes its traffic, a 10,000-image catalog breaks even at about 1 to 4 million image requests a month, and with 50,000 images self-hosting costs less at any volume. If your host bills egress per GB at CDN-like rates, delivery costs about the same either way, and the comparison comes down to transformations against the server. Self-hosting also keeps your images and your visitors' request data on infrastructure you choose.

## Image CDN vs self-hosted: what each one costs

### How image CDNs bill

Image CDNs combine some of these meters. Which ones your plan uses decides how the bill grows:

- **Per GB delivered.** Every optimized byte that reaches a browser is counted. This line grows in step with traffic.
- **Per transformation.** Each resize, format conversion or quality change is billed. Some plans bill only the first transformation of each variant and cache the result; others count far more.
- **Per stored image.** You pay for originals and derived variants kept on the vendor's storage. This grows with your catalog, not your traffic.
- **Plan tiers and credits.** A monthly fee buys a bundle of the units above. Go past it and you pay overage, hit a cap, or move up a tier.

### What self-hosting costs

- **Server CPU.** mod_pagespeed encodes each variant once, in the background, and caches it. The first request for an image gets the original; later requests get the cached variant. Steady-state cost is a cache read, not an encode.
- **Disk for the cache.** The desktop variants of a 10,000-image catalog take about 1.4 GB (measured below), and each further viewport size adds a smaller set. That is more than the 1 GB default of the worker's [`--cache-size`](/docs/worker-configuration/#--cache-size), so set the cache larger for a catalog this size.
- **Software.** mod_pagespeed is licensed under Apache-2.0 and free to run in production.
- **Bandwidth.** You pay your host for the bytes you serve, as you do today. The optimized variants are smaller than the originals, so this line usually goes down.

### A worked example {#a-worked-example}

Assumptions, all round illustrative numbers rather than any vendor's rate card:

- **Catalog:** 10,000 source images, each served in 3 formats at 2 sizes, so 60,000 unique variants.
- **Transformations:** $3 per 10,000, billed only for unique variants, because the CDN encodes each variant once and caches it. We count every variant once a month, to cover new images and cached variants that expire: 60,000 × $3 ÷ 10,000 = **$18 a month**, whatever the traffic.
- **Delivery:** 100 KB per image on average, a round figure that leaves room for large hero and product images (the desktop variants measured below are 36–54 KB; a 50 KB average is in the table under "What moves it"), at $0.10 per GB (inside the [$0.05–0.20 range below](#cdn-pricing-models)): 100,000 requests are 10 GB, so **$1 per 100,000 requests**.
- **Not counted:** per-stored-image fees and plan base fees, which both add to the CDN side, and your own host's bandwidth. Many VM plans include a traffic allowance. If yours bills egress per GB at a rate close to the CDN's, the delivery line cancels out and the comparison comes down to the $18 of transformations against the VM.
- **Self-hosted:** one 4-vCPU VM at $30–60 a month, a 2–4 GB cache (about 1.4 GB for the desktop variants alone), and no per-request or per-transformation fee.

The image CDN then costs $18 + $1 per 100,000 requests a month:

| Monthly image requests | GB delivered | Delivery at $0.10/GB | Transformations | Image CDN total | Self-hosted |
| ---------------------- | ------------ | -------------------- | --------------- | --------------- | ----------- |
| 100,000                | 10           | $1                   | $18             | $19             | $30–60      |
| 1,000,000              | 100          | $10                  | $18             | $28             | $30–60      |
| 4,200,000              | 420          | $42                  | $18             | $60             | $30–60      |
| 10,000,000             | 1,000        | $100                 | $18             | $118            | $30–60      |

**Break-even.** The CDN bill equals the VM cost when $18 + $1 × (requests ÷ 100,000) = VM cost, so requests = (VM cost − $18) × 100,000. For a $30 VM that is 1.2 million image requests a month; for a $60 VM, 4.2 million.

**What moves it.** The number of unique variants moves the break-even most, because the transformation line is billed whatever the traffic:

| Change to the base case                         | Transformations | Break-even with a $30–60 VM                    |
| ----------------------------------------------- | --------------- | ---------------------------------------------- |
| None (10,000 images, $0.10/GB)                  | $18             | 1.2–4.2 million requests a month               |
| Delivery at $0.20/GB ($2 per 100,000 requests)  | $18             | 0.6–2.1 million                                |
| Delivery at $0.05/GB ($0.50 per 100,000)        | $18             | 2.4–8.4 million                                |
| Optimized images average 50 KB ($0.50 per 100,000) | $18          | 2.4–8.4 million                                |
| 2,000 images (12,000 variants)                  | $3.60           | 2.6–5.6 million                                |
| Variants kept by the CDN, only new images transformed | ~$0      | 3–6 million                                    |
| 30,000 images (180,000 variants)                | $54             | Self-hosting costs less at any volume on a $30 VM; 0.6 million on a $60 VM |
| 50,000 images (300,000 variants)                | $90             | Self-hosting costs less at any volume          |

Put your own catalog size, traffic and plan rates into the same formula before you decide. A plan that bills a transformation on every request, or charges per stored image, reaches the VM cost sooner.

### When an image CDN is the better choice

- **You have no server to run it on.** On shared hosting or a managed platform that does not let you add a reverse proxy or a server module, a hosted service is the practical option.
- **You need global edge delivery and do not have a CDN yet.** An image CDN gives you both in one bill. mod_pagespeed optimizes at the origin and does not run edge locations.
- **Your catalog and traffic are small.** In the worked example, a 10,000-image catalog under about 1 million image requests a month costs less on an image CDN than on a VM.
- **Your host bills egress per GB.** Then you pay for delivery either way, and for a catalog whose monthly transformations cost less than the server (under about 17,000 to 33,000 images in the worked example, for a $30 to $60 server), an image CDN costs less at any traffic.

Self-hosting is the stronger choice when your catalog and traffic are past the break-even, or when your images and request data have to stay on infrastructure you choose, such as EU-only hosting (see [below](#where-your-data-goes)).

You can also combine the two: mod_pagespeed at the origin does the optimization, and an ordinary CDN in front caches the optimized variants. That CDN has to key its image cache on a normalized `Accept` value (AVIF, WebP or original), plus the device class and `Save-Data` where the optimizer worker sizes images per device, because the image keeps its URL and the format is chosen per request. The [CDN integration guide](/docs/cdn-integration/#image-format-negotiation) gives the settings. If your CDN cannot key on those, bypass its cache for images.

### Where your images and visitor data go {#where-your-data-goes}

An image CDN receives every image request your visitors make. For each one it processes the visitor's IP address, the user agent and the referrer, which names your site and, depending on your referrer policy, the page they were reading. It also holds copies of your original images and of the variants it makes. Under the GDPR the provider is usually a data processor for your site, which calls for a data processing agreement. Many image CDNs are based outside the EU or process data there, which adds the rules on international data transfers.

Self-hosted optimization keeps the originals, the variants and the request logs on infrastructure you choose, and that can be EU-only hosting. mod_pagespeed optimizes on your own server; nothing is uploaded to a third party to optimize an image.

This holds only for the part you run. If a CDN already sits in front of your origin, that CDN still sees every request, optimized or not. Keeping request data in the EU means a CDN that processes and logs requests in the EU, or no CDN. Self-hosting changes where the data goes; it does not make a site compliant by itself, and what your obligations are is a question for your own legal advice.

> **Data collected:** February 2026 · **Tested with:** ModPageSpeed 2.0 · **Pricing models re-verified:** November 2026 (image CDNs); September 2026 (mod_pagespeed)

## Image CDN cost comparison by pricing model

If you are choosing between image CDNs rather than self-hosting, the pricing model matters more than the headline rate. Most plans fall into one of the categories below, and many combine two. The last column places each one in the [worked example](#a-worked-example) above.

| Pricing model | What you pay for | What grows the bill | In the worked example |
| ------------- | ---------------- | ------------------- | --------------------- |
| **Per-transformation or per-request CDN** | Each resize, format conversion or quality change. Some plans bill only the first transformation of each variant; others bill every request. Some add a fee per stored image. | The number of unique variants (images × formats × sizes) and how often they expire. On per-request plans, every request. | The $18 transformation line, with each of the 60,000 variants billed once a month. A plan that bills every request reaches the VM cost at lower traffic. |
| **Bandwidth- or credit-priced CDN** | GB delivered, or a monthly bundle of credits that delivery, transformations and storage draw down. | Traffic first, then catalog growth. Past the bundle you pay overage, hit a cap or move up a tier. | The delivery line: $1 per 100,000 requests (100 KB average at $0.10 per GB). The worked example combines this with the transformation line above. |
| **Origin-side optimizer you run yourself** | A server and disk for the cache. mod_pagespeed itself is free to run under Apache-2.0. | Not traffic. A bigger server only if encode load or catalog churn outgrows it, and your host's egress if it bills per GB. | $30–60 a month for the VM at any volume. |

**How to read this.** The first two models start low, which is why a site with a small catalog and modest traffic often pays less on an image CDN than on its own server. In the worked example, a 10,000-image catalog costs less on a CDN up to about 1 to 4 million image requests a month. What decides it is _which input grows with your traffic_. Per-request and bandwidth plans grow with traffic, and credit plans do too once the bundle is used up; per-transformation plans grow with your catalog and with how often variants are re-encoded. The self-hosted model has no per-request fee: at any volume an extra request costs only the bandwidth your host charges, until encode load or catalog churn calls for a bigger server. For side-by-side comparisons with specific services, see [alternatives and comparisons](/alternatives/).

> **Pricing caveat.** These categories describe how image CDN plans are structured, not any plan's current rates. Plans change, tiers get restructured, and enterprise contracts are negotiated. Check the current rate card of any service you consider and put its rates into the formula in the [worked example](#a-worked-example).

If global edge latency is your priority and your traffic is modest, an image CDN is a reasonable choice, and the [break-even analysis](#break-even-analysis) below shows where that stops. If your traffic is past the break-even, your data must stay on infrastructure you choose, or you want a bill that does not move with traffic, self-hosting is the better fit. The two also combine: see [When self-hosted makes sense](#when-self-hosted-makes-sense).

## Image CDN or self-hosted: which is cheaper at your traffic {#cheapest-pricing-model}

The table applies the [worked example](#a-worked-example) to three traffic levels and the two catalog sizes used in this post. The image CDN bills each unique variant once a month at $3 per 10,000 and delivery at $0.10 per GB (100 KB per image). The self-hosted side is a 4-vCPU VM at $30–60 a month whose plan includes its traffic. Each cell names the cheaper option and the CDN line that decides it.

| Monthly image requests | 10,000 images (60,000 variants) | 50,000 images (300,000 variants) |
| ---------------------- | ------------------------------- | -------------------------------- |
| 100,000                | **Image CDN:** $19 ($18 transformations + $1 delivery) against $30–60 | **Self-hosted:** $30–60 against $91 on the CDN, $90 of it transformations |
| 1,000,000              | **Image CDN, narrowly:** $28 ($18 + $10) against $30–60 | **Self-hosted:** $30–60 against $100 ($90 + $10) |
| 10,000,000             | **Self-hosted:** $30–60 against $118 ($18 + $100), most of it per-GB delivery | **Self-hosted:** $30–60 against $190 ($90 + $100) |

Two meters decide the table. The per-transformation line follows the catalog: at 50,000 images it is $90 a month before any delivery, more than the server at any traffic. The per-GB line follows traffic: at 10 million requests it is $100 a month whatever the catalog.

The model leaves four cases open:

- **Per-stored-image fees and plan base fees.** The worked example leaves both out. Both add to the CDN side, so a plan that charges them reaches the server cost at lower traffic. How much lower depends on the fee per stored image, times originals and derived variants, and on the base fee.
- **Flat plans and credit bundles.** Up to the bundle, the bill is the plan fee, so compare that fee with the server. Past it, the answer depends on the overage rate, the next tier's price or a hard cap.
- **Transformations billed on every request.** At the same $3 per 10,000, such a plan charges $30 per 100,000 requests before delivery, as much as a $30 VM already at 100,000 requests a month.
- **Host egress billed per GB at CDN-like rates.** Then delivery costs about the same either way and only the transformation line is left: $18 against the server for 10,000 images, so the image CDN costs less at every traffic level in the table, and $90 for 50,000 images, so self-hosting costs less.

**Small business, low volume.** With 10,000 images or fewer and under about 1 million image requests a month, an image CDN that bills each variant once costs less than a server in this model: $19–28 a month against $30–60. At 1 million requests the margin over a $30 VM is $2, so check the plan's stored-image and base fees, which the model leaves out. On shared hosting that does not let you add a reverse proxy or a server module, a hosted service is the practical option at any volume.

**High-traffic media sites.** Large catalogs with millions of image requests grow both meters at once. At 10 million requests a month the model gives $118 for 10,000 images and $190 for 50,000, against $30–60 for the server, and each further request adds delivery to the CDN bill and nothing usage-based to the self-hosted one. A second server for redundancy ($60–120) still costs less for 50,000 images and is about even for 10,000 images at the top of that range. If you need edge delivery and put a CDN in front of the origin at a similar per-GB rate, you pay for delivery with either option, and the decision comes down to transformations against the server: self-hosting still costs less for 50,000 images, the image CDN for 10,000.

## What image optimization actually costs

Images account for roughly 50% of page weight on the median website, according to the HTTP Archive's annual survey, and that share has held steady for a decade even as codecs improved — designers tend to fill whatever bandwidth a connection gives them. That makes image optimization the single intervention with the largest effect on bandwidth bills, load times, and Core Web Vitals. The open question is not whether to optimize but who you pay to do it: an image CDN that bills per transformation and per gigabyte, or your own infrastructure at a flat cost.

The market for image optimization has split into two camps. On one side are image CDNs and hosted services that charge per transformation, per GB delivered or per stored image. On the other side are [self-hosted tools](/self-hosted-image-optimization/) that trade operational complexity for predictable, usage-independent costs and data sovereignty.

A fair comparison accounts for four cost categories: **compute** (CPU time to transcode images), **bandwidth** (data transfer to clients), **storage** (cached variants on disk), and **operational overhead** (setup time, maintenance, monitoring, and incident response). The [worked example](#a-worked-example) above prices compute, bandwidth and storage; the sections below explain each line and the costs a monthly bill does not show.

## CDN pricing models {#cdn-pricing-models}

CDN-based image optimization services use several pricing structures. Most charge for something that grows with traffic, the catalog, or both.

**Per-transformation pricing** is widely used. Services charge $1-5 per 10,000 transformations (resize, format conversion, quality adjustment). A product catalog with 10,000 images, each served in 3 format variants (original, WebP, AVIF) at 2 sizes (mobile, desktop), generates 60,000 unique transformations. At $3 per 10,000, that is $18 for the initial transformation pass. The real cost comes from ongoing transformations as new products are added and cached variants expire.

**Bandwidth-based pricing** charges for the optimized data transferred. Rates range from $0.05-0.20 per GB depending on the provider and region. A site serving 100 GB of optimized images per month pays $5-20 in bandwidth fees -- on top of the transformation charges. A self-hosted model has no vendor bandwidth fees at all: you pay only what your host charges, and you can still [serve smaller images on slow connections](/blog/save-data-bandwidth/) with Save-Data variants at no per-byte surcharge.

**Hybrid models** include a quota of free transformations or storage, then charge overages. These are attractive at low volumes but converge to per-unit pricing as traffic grows.

The [worked example](#a-worked-example) above puts these rates into one model: transformations billed once per unique variant, and delivery at $0.10 per GB. Sites with frequent content updates, A/B testing or personalized images transform more variants, and plans that bill a transformation on every request cost more at the same traffic.

## Self-hosted cost model

The mod_pagespeed optimizer worker transcodes images asynchronously in a separate process, writing optimized variants to the shared Cyclone cache. Each image is decoded once and encoded into multiple formats in a single pass (WebP, AVIF, and optimized original) when the `proactive_image_variants` option is enabled. Subsequent requests are served directly from the memory-mapped cache -- zero-copy, no re-encoding.

**Compute cost.** Image transcoding is CPU-intensive but bounded. JPEG to WebP conversion at quality 75 takes approximately 10-50 ms per image on a modern server core, depending on image dimensions. AVIF encoding at speed 6 and quality 60 (the shipped `avif_quality` default) takes roughly 50-200 ms for a mobile-sized image of about 480 pixels wide, and longer for a full-size photograph. The proactive multi-format pipeline decodes the source image once and runs the encoders, so the total per-image compute is roughly 100-300 ms. A single core can process 200-600 unique images per minute. Since each image is only processed once per format variant (deduplication via cache existence checks), a 4-core VM handles steady-state traffic of thousands of unique images per hour -- see [measured optimization results](/blog/benchmarking-real-numbers/) for real-world numbers.

**Storage cost.** Each image produces up to 3 cached variants (WebP, AVIF, optimized original -- see [AVIF vs WebP](/blog/avif-vs-webp-2026/) for when each format wins), and where you serve more than one size, the mobile and desktop renditions come from [viewport-aware image sizing](/blog/viewport-aware-image-optimization/) rather than separate billed transformations. Measured at the shipped encoder defaults, a 161 KB JPEG photograph produced desktop variants of 54 KB as optimized JPEG, 36 KB as WebP and 46 KB as AVIF: about 136 KB of variants per source image, or 0.84x the original size. For a catalog of 10,000 such images, the desktop variant set is approximately 1.4 GB; each additional viewport size adds its own, smaller set. The Cyclone cache pairs a disk tier (`cache_size_bytes`, default 1 GB, production deployments typically use 1-10 GB) with a small in-memory tier for hot variants. The disk tier is written as a ring, so when it is full the oldest entries are overwritten first.

**Software cost.** mod_pagespeed is licensed under Apache-2.0 and free to run in development and in production — every server behind the site, all optimizations, the module, the worker, and all updates. In the model below the software line is zero and it does not move with image traffic.

**Infrastructure cost.** A 4-vCPU / 8 GB cloud VM costs $30-60/month depending on provider. This same VM can run both nginx and the worker, or they can be separated onto dedicated instances for higher traffic.

**Total self-hosted cost is flat:** your VM ($30–60/month), and it does not rise with image traffic.

## Break-even analysis

In the worked example, the image CDN costs $18 a month for transformations plus $1 per 100,000 image requests for delivery. The self-hosted VM costs $30–60 a month at any volume:

<figure>
  <img
    src="/images/economics-breakeven-unique-variants.svg"
    alt="Line chart of monthly cost against monthly image requests from 0 to 10 million. A cyan image CDN line starts at $18 and rises to $118 at 10 million requests. A green band shows the self-hosted VM at $30 to $60 a month. The CDN line crosses the band between 1.2 and 4.2 million requests."
    width="720"
    height="420"
    loading="lazy"
  />
  <figcaption><em>Image CDN cost (cyan) for a 10,000-image catalog: $18 of transformations plus $0.10 per GB delivered. Self-hosted cost (green band) is the VM, $30–60 a month. The lines cross between 1.2 and 4.2 million image requests a month.</em></figcaption>
</figure>

Below the crossing, the image CDN costs less. Above it, every extra request adds delivery to the CDN bill and nothing usage-based to the self-hosted one. At 10 million requests a month the CDN bill is about $118, two to four times the VM. For a catalog of this size the gap stays modest; the transformation line grows with the number of unique variants, so larger catalogs reach the crossing at lower traffic. A second server for redundancy doubles the VM line to $60–120 a month and moves the break-even to about 4.2–10.2 million requests.

:::tip
To see which side of the line you fall on, put your own catalog size, monthly image requests and plan rates into the formula in the [worked example](#a-worked-example). If you are past the break-even, the [self-hosted image optimization overview](/self-hosted-image-optimization/) explains what runs on your server, and the [getting-started guide](/docs/getting-started/) covers setup. Below it, a CDN is likely the cheaper call, and this post says so.
:::

## Hidden costs of third-party services

The sticker price of CDN image optimization understates the true cost of ownership. Several categories of hidden cost accrue over time.

**Data processing agreements.** If your site serves users in the EU, every image request routed through a third-party service constitutes a data transfer to that processor. You need a Data Processing Agreement (DPA) with the service, documented legitimate interest or consent, and periodic reviews of their data handling practices. The legal and compliance overhead is real -- typically 10-20 hours of legal review for initial setup and 5-10 hours annually for review.

**Vendor lock-in.** Image CDNs use their own URL schemes and transformation APIs. One puts the parameters in the path, as in `cdn.example.com/resize/300x200/photo.jpg`; another puts them in the query string, as in `images.example.com/photo.jpg?width=300&mode=crop`. Migrating between providers means rewriting every image URL in your templates, CMS, and API responses. Self-hosted optimization uses the original URLs -- no rewriting needed, no lock-in. With mod_pagespeed the variant is chosen by a capability mask on the original request, not a proprietary URL transform, so there is nothing in your markup to rewrite on the way in and nothing to unwind on the way out.

**Latency overhead.** Routing images through a third-party service adds a DNS lookup, TCP connection, and TLS handshake to every uncached request. Even with edge caching, the first request to each edge node incurs a round-trip to the transformation origin. mod_pagespeed serves optimized variants directly from the origin's local Cyclone cache with zero network hops for cached content.

**Service availability risk.** Your site's image performance becomes dependent on the third party's uptime. If their transformation pipeline has an outage, your images may load slowly (falling back to originals) or not at all (if your URLs are rewritten to point at their infrastructure). Self-hosted optimization degrades gracefully by design: if the worker is down, nginx serves the original from cache, and the worker catches up when it recovers.

## When self-hosted makes sense

[Self-hosted image optimization](/blog/self-hosted-image-optimization/) is the right choice for:

**Organizations with data sovereignty and GDPR requirements.** Government, healthcare, financial services, and EU-based companies that cannot or prefer not to route user content through third-party infrastructure. mod_pagespeed optimizes on your own servers -- images are decoded and transcoded without leaving your network (a CDN in front still sees the requests; see [where your data goes](#where-your-data-goes)).

**Large catalogs and high traffic.** E-commerce catalogs, media sites and marketplaces with many unique images and millions of image requests a month, where per-variant and per-GB fees add up while the server cost stays flat.

**Teams with existing nginx infrastructure.** If you already run nginx as your reverse proxy or load balancer, mod_pagespeed fits the same model: it deploys as its own nginx reverse proxy in front of your origin, bundling an async worker and nginx that share a single cache file — minimal architectural change for a team that already speaks nginx.

**Companies that value operational independence.** No API keys to manage, no vendor relationship to maintain, no surprise billing, and no dependency on external service availability for a core part of your site's performance.

### Self-hosted does not mean DIY ops

The standard objection to self-hosting images is that it only pays off at large scale, once you have a platform team to run a standalone image server. That objection fits a standalone, self-hosted image server, which is one more service to deploy, scale and monitor. It does not fit mod_pagespeed.

A standalone image server runs as its own service next to your web server. You deploy and update it, route image traffic through it, rewrite image URLs to its path or query-string format, and, depending on the server, set up format negotiation around it. That is the ops burden critics cite, and it is real for that kind of setup.

mod_pagespeed is a Docker / nginx reverse proxy — the prebuilt `ngx_pagespeed_module.so` ships inside the image — plus an async worker process. You put it in front of the origin you already run. There is no separate transform service to route URLs through, no URL rewriting, and no API keys. Images are optimized on their original URLs: on a cache miss the module writes and serves the original itself, keyed by the request URL, and the worker fills in WebP, AVIF, and an optimized original against that same key. The right variant is chosen per request from the browser's `Accept` header, viewport, pixel density, and `Save-Data` -- content negotiation you would otherwise build by hand around a transform proxy.

Setup is [Docker Compose in about five minutes](/blog/run-with-docker-compose/). Public Docker images on `ghcr.io`, a published Helm chart, and a NuGet package cover the packaging a DIY stack leaves to you. If you are weighing tools, [measure it against the alternatives](/blog/mod-pagespeed-alternatives/) rather than assuming the ops profile of a standalone image server applies.

CDN-based solutions remain the better option for small sites with low traffic (in the worked example, a 10,000-image catalog under about 1 million image requests a month), teams without server administration expertise, and globally distributed audiences where edge-based transformation provides latency benefits that origin-based processing cannot match. Some teams use both: mod_pagespeed at the origin for optimization and a CDN in front for global distribution.

## Frequently asked questions

**Is self-hosted image optimization cheaper than an image CDN?**

It depends mostly on how many unique image variants the CDN transforms each month. In the worked example in this post, on a server whose plan includes its traffic, a 10,000-image catalog costs less on an image CDN below about 1 to 4 million image requests a month and less self-hosted above that, because self-hosted mod_pagespeed costs the same at any volume while the CDN bill grows with traffic. With 50,000 images, self-hosting costs less at any volume. If your host bills egress per GB at CDN-like rates, delivery costs about the same either way, and the comparison comes down to transformations against the server.

**Why can image CDN bills jump on renewal?**

On credit-based plans, credits are consumed by transformations and delivery. As your catalog and traffic grow, credit consumption grows with them and renewal quotes rise. Some plans restructure tiers or apply quota cutoffs rather than overage billing, so you can hit a hard cap instead of a predictable overage. A self-hosted model has no usage-based input, so the bill does not move with traffic.

**Is mod_pagespeed a DIY tool like a standalone image server?**

No. A standalone, self-hosted image server is another service to deploy and run, wired into your stack with URL rewriting and API calls, which is the ops burden critics cite. mod_pagespeed runs inside the web server you already have, or as an nginx reverse proxy in front of it, plus an async worker: Docker Compose in about five minutes, no URL rewriting, no API keys. It optimizes images on their original URLs automatically.

**Does self-hosting images help with GDPR and data sovereignty?**

Routing image requests through a third-party CDN is a data transfer to a processor, which typically means a data processing agreement (DPA) and ongoing compliance review. mod_pagespeed decodes, transcodes, and serves images entirely on your own infrastructure, so user content never leaves your network -- which is what GDPR and data-residency requirements are usually about.

**Are there bandwidth or per-transformation fees with self-hosted optimization?**

No. There are no per-transformation, per-image, or vendor bandwidth fees. The software is licensed under Apache-2.0 and free to run; you pay for your own VM and the bandwidth your host already charges. Past the break-even point, additional image requests cost essentially nothing beyond that baseline host bandwidth.

**What happens to my images if the optimization service goes down?**

With a rewriting CDN, an outage can slow or break image loading across the pages that depend on it. mod_pagespeed degrades gracefully: if the worker is down, nginx serves the original image from cache and the worker catches up on recovery, so images never fail to load.

**Does self-hosted image optimization work with the CDN I already use?**

Yes. mod_pagespeed optimizes images at your origin, so the CDN in front caches and serves the optimized variants. An image keeps its URL and the format is chosen from the Accept header, so the CDN has to key its image cache on a normalized Accept value (AVIF, WebP or original), plus the device class and Save-Data where the optimizer worker sizes images per device. If your CDN cannot do that, bypass its cache for images. The CDN integration guide gives the settings.

**Is there a free image CDN?**

Several image CDNs have a free tier, capped by transformations, GB delivered or stored images; past the cap you pay per unit or move to a paid plan. mod_pagespeed is free software under Apache-2.0 with no usage cap, but it is not a CDN. It runs on your own server, so you pay for that server, and a CDN in front of it adds edge delivery.

**Does an image CDN see my visitors' data?**

Yes. Every image request goes to the CDN, so it processes the visitor's IP address, user agent and referrer, and it holds copies of your images. Under the GDPR it is usually a data processor for your site. Self-hosted optimization keeps that data on infrastructure you choose. A CDN in front of your origin still sees the requests, so keeping them in the EU means a CDN that processes them in the EU, or none.
