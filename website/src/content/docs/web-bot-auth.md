---
title: 'Verify AI crawlers with Web Bot Auth'
description: 'Check RFC 9421 signatures from AI crawlers at your origin and label each request with a verified bot identity — observe-only, off by default.'
order: 61
group: 'Agents'
lastUpdated: 2026-12-26
faq:
  - q: 'Does it ever block a request?'
    a: 'No. The verifier is observe-only: it labels signature-bearing requests with an x-verified-bot response header and counts verdicts in /v1/metrics. It never changes how a request is served — no blocking, no cache variation, no redirect.'
  - q: 'Is it on by default?'
    a: 'No. The verifier ships in every 2.0.34+ build but stays off until you enable it with PAGESPEED_WEB_BOT_AUTH=true and configure at least one key directory. When off, requests are handled exactly as before.'
  - q: 'Does verifying signatures slow requests down?'
    a: 'No measurable cost. Requests without signature headers short-circuit before any work. Signature-bearing requests get at most one Ed25519 verification against keys already warmed in memory — verification never fetches anything over the network on the request path.'
  - q: 'Which bots can it verify?'
    a: 'Any client that signs requests with RFC 9421 HTTP Message Signatures under the Web Bot Auth convention (tag="web-bot-auth", Ed25519) and publishes its public keys in an HTTPS JWKS key directory you configure. That covers Web Bot Auth adopters among AI crawlers and any signer you run yourself.'
  - q: 'Does the module verify Web Bot Auth signatures too?'
    a: 'Yes. The module ships the same verifier core for nginx and, from 2.14.0, Apache, configured with pagespeed directives. It exposes the verdict as the $x_verified_bot variable on nginx and the X_VERIFIED_BOT environment variable on Apache. The optimizer worker configures it via environment variables and emits the verdict as a response header.'
  - q: 'What does the WebBotAuthBotDetection directive do?'
    a: "A Web Bot Auth signature can inform whether a request is treated as an automated client, behind the opt-in WebBotAuthBotDetection directive (server configuration, default off). With it on, a request carrying a cryptographically valid Web Bot Auth signature (RFC 9421) is treated as an automated client whatever identifier it presents — so an agent that identifies honestly is classified correctly even when it sends a browser's user-agent string, which no identifier list can detect. Only a signature that verifies counts; an absent or failed signature changes nothing. Requires WebBotAuth, the existing directive that turns signature verification on. Off by default, so Web Bot Auth stays observe-only for every existing deployment: with the new directive off, a verification result still only labels the request, except that with DaemonHtmlCache serve-cached-html a valid signature also counts the request as an agent for DaemonHtmlCacheServeScope agents — it populates the $x_verified_bot nginx variable (X_VERIFIED_BOT on Apache), which you can log or pass to your own configuration, and the opt-in verified-request statistics."
  - q: 'What does "invalid" include?'
    a: 'Everything that carried signature material but fail-closed: tampered or expired Web Bot Auth signatures, signatures referencing keys you have not configured, and unparseable signature headers from other ecosystems (for example bare draft-cavage Signature headers used by some webhook and fediverse deliveries). Parseable RFC 9421 material that is simply not Web Bot Auth is counted separately as "other" and treated as unsigned.'
---

Any client can claim to be any crawler — a `User-Agent` string is unverified
text. [Web Bot Auth](https://datatracker.ietf.org/wg/webbotauth/about/) fixes
that with cryptography: a bot signs its requests with an Ed25519 key
([RFC 9421](https://www.rfc-editor.org/rfc/rfc9421.html) HTTP Message
Signatures) and publishes the public half in a JWKS key directory at a
well-known HTTPS URL. mod_pagespeed can verify those signatures at your
origin and tell you, per request, **which bot actually sent it**.

:::caution[Experimental]
The Web Bot Auth verifier is an **experimental** feature. It ships in 2.0.34+,
off by default and **observe-only**: it labels and counts, and never changes
how a request is served. Its configuration surface and behavior may change
between releases, and there is no general-availability commitment for this
feature yet.
:::

## What you get

For every request that carries Web Bot Auth signature material, the response
gains an `x-verified-bot` header:

| Request                                             | `x-verified-bot`               |
| --------------------------------------------------- | ------------------------------ |
| Valid signature, key id in your verified-bots map   | `<bot-name>, ed25519-verified` |
| Valid signature, key id not in the map              | `signed-agent`                 |
| Tampered/expired signature, or an unknown key       | `unknown`                      |
| No signature material (browsers, ordinary crawlers) | _no header_                    |

Requests without signature headers are untouched — the label never inflates
ordinary traffic. Aggregate counts are exported at `/v1/metrics`:

```text
pagespeed_webbotauth_signed_requests_total{result="verified"}
pagespeed_webbotauth_signed_requests_total{result="invalid"}
pagespeed_webbotauth_signed_requests_total{result="other"}
```

`verified` covers both mapped and unmapped valid signatures; `invalid` is
signature material that fail-closed; `other` is parseable RFC 9421 material
that is not Web Bot Auth (for example a CDN signing scheme), which is treated
as unsigned.

## Enabling it

Three environment variables on the worker container, set in Docker Compose or
with `docker run -e`. Changing them requires a worker restart. With Helm, set
the flags in `worker.extraArgs` from 2.13.0 (in 2.12.0 and earlier that value did
not reach the worker
([issue 1200](https://github.com/We-Amp/pagespeed-optimizer/issues/1200)), so
the variables had to be added to the worker Deployment).

```yaml
services:
  worker:
    image: ghcr.io/we-amp/pagespeed-worker:2.14.0
    environment:
      - PAGESPEED_WEB_BOT_AUTH=true
      # Comma-separated HTTPS JWKS key-directory URLs (no spaces).
      - PAGESPEED_WEB_BOT_AUTH_KEY_DIRECTORIES=https://example-bot.com/.well-known/http-message-signatures-directory
      # Optional: name verified bots ("keyid=name,..."), keyed by each key's JWK thumbprint.
      - PAGESPEED_WEB_BOT_AUTH_VERIFIED_BOTS=kPrK_qmxVWaYVA9wwBF6Iuo3vVzz7TxHCTwXBygrS4k=examplebot
```

The matching worker command-line flags are `--web-bot-auth`,
`--web-bot-auth-key-directory <url>` (repeatable) and
`--web-bot-auth-verified-bots "keyid=name,..."`.

- **Key directories** must be HTTPS; the worker rejects plain-HTTP URLs at
  startup. The worker fetches and refreshes each directory periodically in the
  background, so key rotations by the bot operator are picked up without a
  restart — and verification itself never waits on the network.
- **The verified-bots map** is your allowlist of identities worth naming. A
  key id you have mapped renders as `<name>, ed25519-verified`; a valid
  signature from an unmapped key still verifies, but renders as the generic
  `signed-agent`.
- **Key ids** are matched two ways. A signature's `keyid` names a directory
  key when it equals the key's `kid`, or when it equals the key's
  [RFC 7638](https://www.rfc-editor.org/rfc/rfc7638.html) JWK SHA-256
  thumbprint, which is the key id the Web Bot Auth drafts specify. Several
  published directories carry no `kid` at all; their keys verify by
  thumbprint. The thumbprint is computed from the decoded key bytes, a
  thumbprint takes precedence over a `kid`, and a `keyid` in thumbprint form
  only ever matches the key it is the thumbprint of. A `keyid` that matches
  neither stays `unknown`. The verified-bots map accepts either form,
  so a key without a `kid` is mapped by its thumbprint. Thumbprint matching
  is in 2.12.0 and later; earlier releases match `kid` only. The
  module's `WebBotAuthVerifiedBots` and key-directory directives work the
  same way.

## Naming verified bots

**Key each verified-bots entry by the `keyid` the signer sends, and prefer
signers' JWK thumbprints.** An entry applies to signatures whose `keyid`
equals it. The Web Bot Auth drafts specify the thumbprint as the `keyid`, a
thumbprint names exactly one key, and a thumbprint entry needs no qualifier
when you configure more than one key source. For a signer that sends a `kid`
label as its `keyid` instead, map that `kid` (qualified with its source when
you have more than one, see below). To list the thumbprints of the Ed25519
keys in a directory:

```sh
curl -fsS https://example-bot.com/.well-known/http-message-signatures-directory |
  jq -r '.keys[] | select(.kty == "OKP" and .crv == "Ed25519") | .x' |
  while read -r x; do
    printf '{"crv":"Ed25519","kty":"OKP","x":"%s"}' "${x%%=*}" |
      openssl dgst -sha256 -binary | openssl base64 -A | tr '+/' '-_' | tr -d '='
    echo
  done
```

Each output line is a key id you can map, for example
`PAGESPEED_WEB_BOT_AUTH_VERIFIED_BOTS=<thumbprint>=examplebot`.

**More than one key source.** In 2.12.0 and later, when more than one key
source is configured, an entry that names a key by its `kid` alone is not
applied: a valid signature from that key is labelled `signed-agent`, and a
warning is logged when the configuration is loaded. Use the thumbprint, or
qualify the entry with the source the key comes from:

- **Worker**, with more than one `PAGESPEED_WEB_BOT_AUTH_KEY_DIRECTORIES`
  URL: `keyid@host=name`, where `host` is the host of the key directory URL
  that publishes the key. Two directory URLs on the same host cannot be told
  apart by host, so for those use the thumbprint.
- **mod_pagespeed module**, with both `WebBotAuthKeyDirectoryFile` and
  `WebBotAuthKeyDirectoryUrl`, or with more than one URL: `keyid@file=name`
  for a key from the local file, or `keyid@host=name` for a key from a fetched
  directory, where `host` is the host of its URL. `WebBotAuthDirectoryHost` is
  optional: it renames a single directory, and with more than one URL no
  directory is fetched while it is set.

With a single key source, `keyid=name` entries work as before. The
pagespeed-optimizer nginx module follows the worker's configuration; upgrade
it and the worker together: a 2.12.0 module next to an older worker applies
only thumbprint entries, and logs a warning saying so.

## How long a signature is accepted {#signature-freshness}

A signature is accepted while it is fresh: until the `expires` time the signer set (plus up to five minutes of clock difference), if it has one, otherwise for up to one hour after its `created` time; a `created` time up to five minutes in the future is also accepted. The module does not keep track of individual signed requests, so a signature is accepted again for as long as it is fresh. A signature must cover the host (`@authority`); unless it also covers the method and path, it is accepted for any request to that host. A verified label tells you which agent signed the request; it does not authorize the request. Use it to recognise agents, not as access control.

## Reading the results

Spot-check the header from your logs or by inspecting responses to a signed
crawler you operate. For trend lines, scrape `/v1/metrics` (see the
[HTTP API](/docs/http-api/) for authentication) — the three counters make it
easy to answer "how much of my AI-crawler traffic is actually verifiable?"

Unsigned bot traffic — the majority today — simply shows no header and no
counter increment. The interesting signal is the split between `verified`
(cryptographically attributable crawls) and `invalid` (something sent
signature material that did not check out).

## Opt-in verified-crawl counter

:::caution[Experimental]
The opt-in counter is an **experimental** apparatus built alongside the
verifier. It is **off by default** and has **no general-availability
commitment**. Its shape and behavior may change between releases.
:::

Separately from the first-party `/v1/metrics` counters above, you can _opt in_
to publishing a small, machine-readable summary of your verified AI-crawl
volume at a well-known endpoint. It is off unless you enable it, and it never
changes how requests are served.

Enabling any non-`off` mode **publishes a discoverable marker** at:

```text
/.well-known/webbotauth-counter
```

Two configuration knobs — one non-secret mode, one secret token:

```yaml
services:
  worker:
    environment:
      # off (default) | private | public
      - PAGESPEED_WEB_BOT_AUTH_PUBLIC_COUNTER=public
  # The bearer token gating the exact document is read by the front-end from
  # its own environment (kept out of any shared, world-readable config):
  frontend:
    environment:
      - PAGESPEED_WEB_BOT_AUTH_COUNTER_TOKEN=<a long random secret>
```

The mode is set by the worker flag `--web-bot-auth-public-counter
<off|private|public>`. In the 2.12.0 and earlier Docker images the
`PAGESPEED_WEB_BOT_AUTH_PUBLIC_COUNTER` variable has no effect and the mode
stays `off`; this is fixed in 2.13.0
([issue 1198](https://github.com/We-Amp/pagespeed-optimizer/issues/1198)).

nginx starts its worker processes with an empty environment, so the token
variable only reaches the module if your `nginx.conf` names it in the main
context:

```nginx
env PAGESPEED_WEB_BOT_AUTH_COUNTER_TOKEN;
```

If you use your own `nginx.conf`, add that line. The `nginx.conf.template`
shipped in the Docker images has it from 2.13.0
([issue 1199](https://github.com/We-Amp/pagespeed-optimizer/issues/1199)); in
2.12.0 and earlier images the token is never loaded without it.

Behavior by mode:

| Mode            | No / invalid token                 | Valid bearer token |
| --------------- | ---------------------------------- | ------------------ |
| `off` (default) | request passed to your origin      | origin's answer    |
| `private`       | request passed to your origin      | **exact** document |
| `public`        | **coarse** document (bucketed)     | **exact** document |

- The **exact** document reports the counting-start date, an instance
  identifier (`boot_id`), cumulative verified / invalid / other totals, and a
  per-signer breakdown (signer name where you have mapped the key id, otherwise
  a reproducible key-id hash — see below). It is served `Cache-Control:
no-store`.
- The **coarse** document is deliberately narrower to reduce fingerprinting: it
  replaces every count with a fixed size tier (for example `1k-10k`), omits the
  counting-start date and the instance identifier, and lists **only your
  registered signers** as `name` → tier (unregistered/hash-only signers and the
  exact distinct-signer count are not disclosed). It is public and cacheable
  (`max-age=300`, `Vary: Authorization`).
- Present the token as `Authorization: Bearer <token>`. Only `GET` and `HEAD`
  are served; the document reflects no request data, carries no version or
  build identifiers, and is served with `X-Content-Type-Options: nosniff`.

Verify latency is **not** included in either document — it stays a first-party
signal on `/v1/metrics` only.

### About the identifiers

- **`boot_id`** is an _instance_ identifier, not a per-restart value. It is
  minted once when the counting file is first created and stays the same across
  worker restarts and counter resets, which keep the file (from 2.14 a restart
  keeps the counters too); it
  changes only when the file is recreated. So distinct `boot_id`s across
  responses indicate distinct instances (for example behind a load balancer),
  and a counter **reset** is detectable as a _decrease_ in a cumulative total —
  not as a change in `boot_id`.
- **The key-id hash** (used for a verified signer that is not in your
  verified-bots map) is a plain, unsalted
  [FNV-1a-64](https://en.wikipedia.org/wiki/Fowler%E2%80%93Noll%E2%80%93Vo_hash_function)
  of the raw key-id bytes — 64-bit offset basis `0xcbf29ce484222325`, prime
  `0x100000001b3`, rendered as 16 lowercase hex digits and prefixed `hash:`. The
  single input that would hash to `0` is remapped to a fixed non-zero value (`0`
  is the empty-slot marker). It is intentionally reproducible: anyone can hash a
  known key id and match it against the document, which is what lets a signer
  recognise its own crawls at an origin that has not named its key.

## Related

This page covers the optimizer worker's configuration; the module's nginx
directives are in
[Verify AI crawlers with Web Bot Auth](/blog/verify-ai-crawlers-web-bot-auth/).
On Apache, from 2.14.0, the directive names start with `ModPagespeed`.

From 2.14.0, the module on nginx and Apache also counts requests signed with a key
that none of your key sources holds, in the `web_bot_auth_unknown_signer`
statistic, when `WebBotAuthTelemetry` is on. `WebBotAuthAcceptUnknownSigners`, off
by default, serves such requests as a known agent and labels them `unverified`, or
`key-not-ready` when the request names one of your key directories and that
directory has not published the key yet. Nothing is verified for these requests,
and anyone can send them: do not grant access on either label. See
[the directives](/blog/verify-ai-crawlers-web-bot-auth/#the-directives-with-their-real-defaults).

The verifier described here is observe-only — it labels and counts, and never
blocks. If you need to gate a surface on a signed capability token, see the
experimental [RSL-CAP token validation](/docs/rsl-cap/) layer, which validates
`Authorization: License` tokens and returns `401`/`402`/pass. It uses a separate,
isolated key trust domain from this verifier.

To see which AI crawlers a site's `robots.txt` blocks by name, use the
[robots.txt checker for AI crawlers](/ai-readability/robots-txt/).
