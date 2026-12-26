---
title: 'Web Bot Auth: verify AI crawlers at your origin'
description: 'mod_pagespeed ships a Web Bot Auth verifier for nginx and Apache: it checks RFC 9421 signatures and labels each request. Observe-only, off by default.'
date: 2026-06-22
author: 'Otto van der Schaaf'
tags: ['ai-agents', 'security', 'nginx']
draft: false
lastUpdated: 2026-12-26
tool: crawler-cost
---

> **Status: experimental.** The Web Bot Auth verifier ships in the mod_pagespeed nginx module and, since 2.0.34, in the Docker reverse proxy; the Apache module has it from 2.14.0. It is off by default and observe-only in all three. The reverse proxy is configured as described in [Verify AI crawlers with Web Bot Auth](/docs/web-bot-auth/); the module's nginx directives are below. On Apache the directive names start with `ModPagespeed`, as in `ModPagespeedWebBotAuth on`.

## The user-agent string is not evidence

You want to know which AI crawlers hit your origin, so you read the `User-Agent` header. It says `Googlebot` or `ClaudeBot`. You log it and build a dashboard on top of it. That dashboard is fiction.

Any client can send any user-agent string. A scraper that wants your content sets `User-Agent: Googlebot/2.1` and your logs record a visit from Google. The string costs nothing to forge. Nothing about the header is signed or verified. It is a claim you have been treating as proof.

The traditional fix is reverse-DNS verification: look up the IP, confirm it resolves back into the crawler operator's domain, accept the request only if it does. That works only for the crawlers that publish stable IP ranges and run cooperative DNS, and it ties identity to network topology rather than to the agent.

There is a better primitive, and the mod_pagespeed module now speaks it.

## What Web Bot Auth checks

[RFC 9421](https://www.rfc-editor.org/rfc/rfc9421.html) defines HTTP Message Signatures: a way for a client to sign parts of its request with a private key. The Web Bot Auth scheme builds on it. A bot holds an Ed25519 private key and signs its request with it, then publishes the matching public key in a JWKS key directory at a known URL. The signature carries a key id that points at one of those published keys.

The verification is concrete. The request arrives with a signature. You hold the signer's public key. You check the signature against the request. Either the math holds and the request was signed by whoever owns that key, or it does not and you discard the claim. Identity now lives in cryptography, not in a string the client typed.

This is the same shape as the reverse-DNS check, but it binds to the agent's key instead of its IP. The bot can change IP or network and still prove who it is.

## How the module's verifier classifies a crawler {#how-the-115-verifier-classifies-a-crawler}

The module includes a verifier for the Web Bot Auth scheme. It is observe-only. It checks the signature against keys it already holds (the local file, or what the background fetch cached), without fetching anything on the request path, before your content handler runs, and writes its verdict into an nginx variable, `$x_verified_bot` (on Apache, the environment variable `X_VERIFIED_BOT`), then hands control back to your config. It never blocks.

The verdict covers three cases. A signature that checks out against a known key produces the recognized bot name plus a verified marker. An unsigned request produces a `human`-style marker. A tampered signature, or one that points at a key you do not have, produces an `unknown`-style marker; from 2.14.0, with `WebBotAuthAcceptUnknownSigners` on, a key you do not have gives `unverified` or `key-not-ready` instead, and neither is proof of who sent the request. A valid signature from a key you hold but did not name in `WebBotAuthVerifiedBots` produces `signed-agent`. The smoke test below has the exact strings.

What you do with the verdict is your decision. Log it, route on it, or add it to a response header for debugging. The verifier labels; it never blocks.

The honest framing: the Web Bot Auth verifier is available in the nginx module, the Apache module (from 2.14.0) and the Docker reverse proxy (2.0.34+), off by default, classification-only. The reverse proxy's surface is [documented](/docs/web-bot-auth/). It does not block bad bots. Deciding what a verified agent may reach (allow the request, or return a 401/402) is a separate, experimental layer: [pay-per-crawl at the origin](/blog/pay-per-crawl-at-the-origin/). That is not what this verifier does.

## The directives, with their real defaults

Three directives wire up the local-file path. A fourth adds aggregate telemetry, and three more opt into bot detection, a label for unknown signers and a verified-crawl counter. Every one is off or empty until you set it.

- `WebBotAuth`: default **off**. Set `pagespeed WebBotAuth on;` to enable observe-only classification. Nothing happens without this.
- `WebBotAuthKeyDirectoryFile`: default **empty**. Path to a local JWKS file holding the signer's published public keys.
- `WebBotAuthVerifiedBots`: default **empty**. Comma-separated `keyid=name` pairs that map each key id to a human-readable bot name. This is how a verified signature becomes `examplebot` instead of an opaque key id. Map the `keyid` the signer sends; for signers that send their key's JWK thumbprint, as the Web Bot Auth drafts specify, use the thumbprint (2.12.0 and later). With more than one key source (a key file and a fetched directory, or several directories), an entry keyed by `kid` must name its source: `keyid@file=name`, or `keyid@host=name` with the host of the directory's URL. The [docs page](/docs/web-bot-auth/#naming-verified-bots) shows how to list the thumbprints.
- `WebBotAuthTelemetry`: default **off**. Counts verified and signed-agent requests in a statistic when you want the aggregate rather than per-request labels. From 2.14.0 it also counts requests signed with a key that none of your key sources holds, in `web_bot_auth_unknown_signer`.
- `WebBotAuthBotDetection`: default **off**. Requires `WebBotAuth`. When on, a request with a signature that verifies counts as an automated client for mod_pagespeed's own bot detection even if it sends a browser user-agent: no measurement beacons, no lazyload for that request. It still never blocks.
- `WebBotAuthAcceptUnknownSigners` (from 2.14.0): default **off**. When on, a request signed with a key that you do not hold is served as a known agent, like a request whose user agent names one, and labeled `unverified`. The label is `key-not-ready` when the request's `Signature-Agent` names one of your key directories and that directory has not published the key yet. Nothing is verified for these requests, and anyone can add signature headers: do not grant access on these labels. They get no name from `WebBotAuthVerifiedBots`, do not count as verified, and `WebBotAuthBotDetection` does not apply to them. A signature that fails against a key you hold, or that is malformed or expired, stays `unknown`. A single key without a `kid` in `WebBotAuthKeyDirectoryFile` answers every key id, so with such a key no signer is counted or served as unknown.
- `WebBotAuthPublicCounter`: default **off**. `private` or `public` turns on the opt-in verified-crawl counter at `/.well-known/webbotauth-counter`; the bearer token comes from the `PAGESPEED_WEB_BOT_AUTH_COUNTER_TOKEN` environment variable. See [the counter section](/docs/web-bot-auth/#opt-in-verified-crawl-counter).

Set these, and the network-mode directives below, in a `server` block (or at `http` level); nginx rejects them inside `location`. You supply the keys on disk, you name them, you turn it on.

### Resolving keys over the network

A second mode fetches the JWKS directory over HTTPS instead of reading a file. It is also default-off and gated behind empty values. It needs a cache the module reads synchronously (the default file cache). With a memcached or redis metadata cache, the warm-fetch is skipped with a warning and only `WebBotAuthKeyDirectoryFile` is used. Set `WebBotAuthKeyDirectoryUrl` and `WebBotAuthKeyDirectoryAllowlist` together.

- `WebBotAuthKeyDirectoryUrl`: the HTTPS JWKS URL, or a comma-separated list of up to 16, one per host. The fetch runs on a background thread, off the request path, so classification reads from cached key material rather than blocking on a live fetch.
- `WebBotAuthKeyDirectoryAllowlist`: an SSRF allowlist. Empty means warm-fetch is disabled and the verifier fails closed. You list the https origins (`scheme://host[:port]`) it is allowed to reach, or it reaches nothing.
- `WebBotAuthDirectoryHost`: optional. It renames a single directory, which otherwise goes by its URL's host. Leave it unset with several directories: none of them is fetched while it is set.
- `WebBotAuthKeyDirectoryRefreshSec`: refresh interval; empty defaults to 3600 seconds. From 2.14.0 the maximum is 43050 seconds (about 12 hours); a higher value is lowered to that.

The design intent: pull key material out of band, off the request path, and fetch only from hosts you explicitly allow. The allowlist is the control lever. By design the verifier only reaches hosts you list, and an empty allowlist disables warm-fetch entirely, so the network mode is fail-closed.

## Verify a signed crawler on your own box

You do not have to trust the description. Wire it up and watch the verdict change.

Turn the verifier on, point it at a key directory file, and name the keys (replace `k1` and `examplebot` with your signer's real key id and name):

```nginx
pagespeed WebBotAuth on;
pagespeed WebBotAuthKeyDirectoryFile /etc/nginx/web-bot-auth/jwks.json;
pagespeed WebBotAuthVerifiedBots "k1=examplebot";
```

Then expose the verdict so you can read it from a client:

```nginx
add_header X-Verified-Bot $x_verified_bot always;
```

The repo ships a signing tool. Send a request signed with the key whose public half is in your JWKS file, and the header reads the bot name plus the verified marker. Send a plain unsigned request, and it reads the `human`-style marker. Tamper with the signature, and it reads the `unknown`-style marker. Sign with a key you have not published, and it reads the same, unless `WebBotAuthAcceptUnknownSigners` is on: then it reads `unverified`, which proves nothing about the sender.

Those three cases are not aspirational. The repo ships an nginx smoke test that exercises all three verdicts. For the exact strings and the precise per-case behavior rather than the paraphrase here, read the smoke test. It is the verdict's source of truth, and it runs against a real nginx build.

## Where this sits in the bigger picture

Verification is the first step, not the whole answer. Once you can tell a real agent from an impostor, you can decide what each one is allowed to do, and whether access to your content should carry a price. That is the agentic-web problem in full, and it is the subject of the pillar piece: [the agentic web at the origin](/blog/agentic-web-at-the-origin/).

The Web Bot Auth verifier gives you the identity primitive, available to enable in the nginx and Apache modules and the Docker reverse proxy, off by default, observe-only. Enable it and read the verdict instead of trusting the user-agent string. The free [AI readability checker](/ai-readability/) lists AI crawlers that your robots.txt blocks by name.

Next: enable the verifier with the snippet above, then see how identity becomes access control — allow, or a 401/402 status, and nothing more — in [pay-per-crawl at the origin](/blog/pay-per-crawl-at-the-origin/).
