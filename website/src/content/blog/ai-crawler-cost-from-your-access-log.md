---
title: 'What AI crawlers cost your server, from your access log'
description: 'Bandwidth, requests and estimated cost per AI crawler, and the visits AI assistants send back, from your nginx, Apache or IIS log, read in your browser.'
date: 2026-11-30
author: 'Otto van der Schaaf'
tags: ['ai-crawlers', 'ai-agents', 'nginx', 'security']
draft: false
tool: crawler-cost
---

Your access log already records every request AI crawlers make. Drop it on the [AI crawler cost meter](/ai-crawler-cost/) and you see what each crawler fetched, what that cost at your bandwidth rate, and how many visits AI assistants sent back. The log is read in your browser and never uploaded.

It reports:

- per crawler: requests, response bytes, their share of the log, and an estimated cost at your rate per GB (and per million requests, if you pay for those);
- per operator: crawler page requests for each visit its AI assistants sent back to your site.

It reads nginx and Apache `combined`, Apache `common` and IIS W3C extended logs, plain or gzip. You can drop rotated files together.

## The log stays on your machine

The page parses the file in your browser. Nothing from the log is uploaded, and the page stores nothing from it. You can check this yourself: load the page, switch your network off, then drop the file. The analysis still runs.

The site's analytics records page views, clicks on links and share buttons, and one event when an analysis finishes. None of these carries anything from your log.

## What the numbers mean

- **Crawlers are identified by the user agent they claim.** A scraper can claim to be GPTBot, and a crawler can send a browser user agent. Each per-crawler number is an estimate in both directions.
- **Visits sent back are a floor.** A visit is one landing request whose referrer or query names an AI assistant. Many AI apps and referrer policies withhold the referrer, and answers inside Google or Bing search arrive as ordinary search traffic, so the real number is higher. The page never reads client addresses, so it cannot group requests into sessions.
- **Cost is your rate times your traffic.** Bytes are multiplied by the per-GB rate and requests by the per-million rate. A self-hosted server usually pays for bytes and not per request, so the per-request rate starts at zero.

## Recipes for nginx, Apache and Anubis

If the numbers are large enough to act on, there are three recipes. The nginx and Apache ones need only the stock server. The Anubis one needs nginx in front of Anubis, with the mod_pagespeed module and its experimental [Web Bot Auth verifier](/blog/verify-ai-crawlers-web-bot-auth/) turned on.

1. [Rate-limit traffic that claims to be a crawler but is not](/ai-crawler-cost/rate-limit-impostor-crawlers/). nginx compares the claimed user agent with the address ranges the crawler operators publish, and refuses (429) only the requests above the limit that do not match.
2. [Check crawler claims in Apache httpd](/ai-crawler-cost/apache-verified-crawlers/). A request that claims to be a listed crawler gets through only from that operator's published ranges (or, for Google and Bing, a verified reverse DNS name). You run it in log-only mode first, and switch it to refuse with 403 when the log looks right. Stock Apache has no request-rate limit, so every mismatch is refused.
3. [Let signed AI agents past Anubis](/ai-crawler-cost/anubis-signed-agents/). If you run this proof-of-work gate, you can keep it for unknown traffic and let through agents whose Web Bot Auth signatures the verifier in nginx has checked.

## Tell me what you find

I want to know whether AI crawlers are a real cost for self-hosted sites or mostly noise, and a log that shows almost nothing answers that as well as one that shows a lot. Press "Copy summary" on the meter: you get a few lines of plain text with the date range, the totals and the top five crawlers, and no client addresses or paths. Paste it into the [contact form](/contact/?topic=agents&wedge=crawler-cost) with one line about your setup: server, hosting, rough traffic. I read every message.

If you would rather serve crawlers a smaller copy than refuse them, see [serving Markdown to agents](/blog/serve-markdown-to-ai-agents/).

To see which AI crawlers your robots.txt blocks from your home page, use the [robots.txt checker for AI crawlers](/ai-readability/robots-txt/).

[Open the AI crawler cost meter](/ai-crawler-cost/)
