---
title: 'What AI crawlers cost your server, from your access log'
description: 'A free page that reads your nginx, Apache or IIS access log in your browser: requests, bytes and estimated cost per AI crawler, and visits sent back.'
date: 2026-11-30
author: 'Otto van der Schaaf'
tags: ['ai-agents', 'nginx', 'apache', 'iis']
draft: false
tool: crawler-cost
---

Your access log records every request an AI crawler makes to your site. It does not show what those requests cost you, or whether the crawlers send any visitors back.

The [AI crawler cost meter](/ai-crawler-cost/) works that out from the log. Drop an access log on the page and it reports:

- for each crawler, its requests and response bytes, their share of all requests and bytes in the log, and an estimated cost at the rate you enter (per GB, and per million requests if you pay for those);
- for each operator (the company that runs the crawlers), the visits AI assistants sent back to your pages, and how many crawler page requests there were per visit sent back.

It reads nginx and Apache `combined`, Apache `common` and IIS W3C extended logs, plain or gzip. You can drop rotated files together.

## The log stays on your machine

The page parses the file in your browser. Nothing from the log is uploaded, and the page stores nothing from it. You can check this yourself: load the page, switch your network off, then drop the file. The analysis still runs.

The site's analytics records page views, clicks on links and share buttons, and one event when an analysis finishes. None of these carries anything from your log.

## What the numbers mean

- **Crawlers are identified by the user agent they claim.** A scraper can claim to be GPTBot, and a crawler can send a browser user agent. Each per-crawler number is an estimate in both directions.
- **A visit sent back is one landing request.** The page never reads client addresses, so it cannot group requests into sessions.
- **Cost is your rate times your traffic.** Bytes are multiplied by the per-GB rate and requests by the per-million rate. A self-hosted server usually pays for bytes and not per request, so the per-request rate starts at zero.

## Recipes

If the numbers are large enough to act on, there are three recipes. The nginx and Apache ones need only the stock server. The Anubis one needs the mod_pagespeed nginx module in front of Anubis.

1. [Rate-limit traffic that claims to be a crawler but is not](/ai-crawler-cost/rate-limit-impostor-crawlers/). nginx compares the claimed user agent with the address ranges the crawler operators publish, and refuses (429) only the requests above the limit that do not match.
2. [Check crawler claims in Apache httpd](/ai-crawler-cost/apache-verified-crawlers/). A request that claims to be a listed crawler gets through only from that operator's published ranges. You run it in log-only mode first, and switch it to refuse with 403 when the log looks right. Stock Apache has no request-rate limit, so every mismatch is refused.
3. [Let signed AI agents past Anubis](/ai-crawler-cost/anubis-signed-agents/). If you run this proof-of-work gate, you can keep it for unknown traffic and let through agents whose request signatures nginx has verified.

To serve crawlers a smaller copy instead of blocking them, see [serving Markdown to agents](/blog/serve-markdown-to-ai-agents/). To check which crawler is really making a request, see [verifying AI crawlers with Web Bot Auth](/blog/verify-ai-crawlers-web-bot-auth/).

## Tell me what you find

I want to know whether AI crawlers are a real cost for self-hosted sites, or mostly noise. If the meter shows something worth talking about, the page's "Copy summary" button gives you a plain-text summary without client addresses or paths from your log. Paste it into the [contact form](/contact/?topic=agents&wedge=crawler-cost) with a line about your setup. I read every message.

[Open the AI crawler cost meter](/ai-crawler-cost/)
