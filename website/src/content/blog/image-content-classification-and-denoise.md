---
title: 'Classify, then encode: content-aware image encoding'
description: 'Content-aware image optimization classifies each image before encoding, so photos, screenshots and logos get the right codec.'
date: 2026-06-13
lastUpdated: 2026-12-10
author: 'Otto van der Schaaf'
tags: ['image-optimization', 'deep-dive', 'performance']
draft: false
product: '2.0'
---

## A screenshot is not a photo, and the encoder doesn't know that

Take a user-generated content site: product photos shot in a studio, dashboard screenshots someone pasted into a support thread, a flat-color logo, and a phone snap taken in a dim room. Run the whole set through one quality setting and one format policy, and three of those four images get the wrong treatment. The screenshot, which is mostly sharp text and solid fills, gets lossy-compressed until the type fuzzes. The logo, which has fewer than a hundred colors, gets re-encoded as a lossy photo and ends up bigger than a clean PNG-8 would be. The dim-room snap is full of sensor noise, which is high-frequency random signal, and the codec dutifully spends bits trying to preserve every grain of it.

The decoder hands you a pixel buffer. By default the encoder treats every buffer the same way. The buffer itself tells you what kind of image it is and how to encode it, if you look before you encode. That look is what content-aware image optimization does: the classify-and-prepare stage that runs after decode, before any codec touches the pixels.

This is a different stage from the two we've written about elsewhere. [Learned quality prediction](/blog/learned-quality-prediction/) is about *which quality number* to pick once you've decided to encode. [AVIF vs WebP](/blog/avif-vs-webp-2026/) is about *which format wins* on a given image. Content classification sits upstream of both: it decides what *kind* of image you're holding.

## How content-aware image optimization classifies the buffer

After the worker decodes an image to pixels, it runs a cheap analysis pass over the buffer that's already in memory and assigns the image to a content class. In the optimizer worker this is the `AnalyzeContent()` step, which returns a content class and per-format quality factors, slotted into the single-decode pipeline after decode and before encoding. It's on by default (`--no-content-analysis` turns it off). No new dependencies, no model file, pure C++ on the pixel buffer.

The signals are the boring, reliable ones from classical image processing:

- **Unique color count.** Sample the buffer and count distinct colors. At or under 64 unique colors the image is classified as an illustration outright; under 256, it's a weak illustration candidate that gets confirmed by a low photo metric. Either way you're almost certainly looking at a logo, an icon, or flat art, not a photograph, so it gets a quality bump (the illustration preset raises the per-format quality factor to 1.10) rather than being treated like a lossy photo.
- **Edge density via a Sobel filter, plus a histogram-based photo metric.** A screenshot or text-heavy image has high edge density (lots of sharp transitions) but a low photo metric (its histogram doesn't spread like a natural photo's). That combination is the fingerprint of UI and text. Text is exactly where lossy artifacts are most visible, so the screenshot class gets *higher* quality (factor 1.15), not lower.
- **Noise via block-variance MAD.** The analyzer estimates noise as the median absolute deviation of per-block (8x8) luminance variances. A high photo metric paired with high noise flags the image as noisy; that class gets a *lower* quality factor (0.85).

The output is a routing decision: a content class and a per-format quality factor for the formats the pipeline is about to emit. With [learned quality prediction](/blog/learned-quality-prediction/) on (the default), the class is an input to the model; the per-format factors apply when prediction is off or returns no valid value. The classes are `kPhoto`, `kScreenshot`, `kIllustration`, `kNoisy`, and `kUnknown` for anything that doesn't match. Misclassification is a soft failure by design. Pick the wrong class and you still produce a valid, viewable image; it's just sized as if it were a different kind of image. That property is what makes a heuristic classifier safe to run by default. A lightweight ML classifier (MobileNetV3-Small or SqueezeNet, sub-2ms on CPU, trained on photo/illustration/screenshot/text/animation categories) is a possible later refinement for edge cases the heuristics miss, but the heuristic path captures most of the value with zero dependencies. The heuristic path is what ships today; the ML classifier is not built.

## Noisy sources keep their grain

Earlier releases smoothed large noisy photos with a bilateral filter before encoding. Since 2.8.0 they do not: variants keep the original's detail and are checked against the original with an [SSIMULACRA2 target](/blog/ssimulacra2-image-quality-verification/) (default 70, on by default), and when no smaller variant meets the quality bar the original is served. The `--denoise-*` flags are accepted and ignored, so existing command lines keep working.

## Where this sits in the pipeline, and what's shipped versus designed

The optimizer worker already does the hard architectural work this builds on: a single decode pass that resizes for viewport and encodes to all requested formats, per-format quality with Save-Data overrides, and proactive variant generation. Content analysis and SSIMULACRA2 verification slot into that flow and both ship today, on by default. After `DecodeToPixels()`, `AnalyzeContent()` runs on the original pixels (so the class is consistent across viewport sizes); then each format is encoded and verified against the SSIMULACRA2 target, with a bounded re-encode loop if the score falls outside the tolerance band. Each piece has a worker flag: `--no-content-analysis`, `--no-quality-verify`, `--target-ssimulacra2`.

One designed feature is *not* built: the optional ML content classifier; the shipped classifier is the heuristic path. Treat it as a planned-but-deferred option, not a released feature.

The reason this work lives inside a transparent proxy rather than an external service is the same reason the optimizer worker exists at all: the analysis runs on a pixel buffer the worker already has in memory, with no extra network hop, no API call per image, and no separate place for your images to live. Classification is part of deciding format and quality, and it happens in the same pass that was already going to decode and re-encode the image. For how that decode-once-encode-many flow works end to end, see [how asynchronous rewriting works](/how-it-works/async-rewriting/).

## Related

- [Set how good it should look: a model predicts the encoding parameters](/blog/learned-quality-prediction/)
- [AVIF vs WebP in 2026: which format actually wins](/blog/avif-vs-webp-2026/)
- [Verifying image quality with SSIMULACRA2](/blog/ssimulacra2-image-quality-verification/)
- [Self-hosted image optimization](/blog/self-hosted-image-optimization/)
- [The economics of image optimization](/blog/economics-of-image-optimization/)
- [Viewport-aware image optimization](/blog/viewport-aware-image-optimization/)
- [How asynchronous rewriting works](/how-it-works/async-rewriting/)

If your traffic is a mix of photos, screenshots, and illustrations, a single quality setting is leaving bytes on the table in one direction and quality on the table in the other. Content-aware image optimization fixes that by looking at the buffer before the codec does. mod_pagespeed is maintained and independently developed; you can run the whole image pipeline on your own servers, with your images staying in your infrastructure. Grab a build from the [downloads](/download/) page and read the [worker configuration reference](/docs/worker-configuration/#content-analysis-and-denoising) for the content-analysis and SSIMULACRA2 settings, both on by default. It is licensed under Apache-2.0 and free to run in development and in production, so you can measure the win on your own content.

---

*mod_pagespeed is an open-source project originally developed at Google; the current mod_pagespeed is developed by We-Amp B.V. and is not affiliated with or endorsed by Google.*
