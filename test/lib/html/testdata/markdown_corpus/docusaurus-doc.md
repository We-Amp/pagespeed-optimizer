---
title: Configuring retries | Courier SDK
description: Set retry limits, backoff and which errors count as retryable.
date: 2026-08-30T12:00:00.000Z
---

# Configuring retries

The client retries idempotent requests by default. You can change how many times and how long it waits.

## Limits[​](#limits)

Set `maxRetries` to 0 to turn retries off.

warning

Non-idempotent requests are never retried, whatever the limit.

## Backoff[​](#backoff)

- JavaScript
- Python

```
const client = new Courier({ maxRetries: 3, backoff: "exponential" });
```

Copy

[Edit this page](https://git.example.test/edit/main/docs/retries.md)

Last updated on ****

- [Limits](#limits)
- [Backoff](#backoff)
