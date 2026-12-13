---
title: Install on nginx | PageSpeed Optimizer docs
description: Install the nginx module and the worker from packages, then verify the response header.
date: 2026-10-02
---

# Install on nginx

This guide installs the dynamic module and the optimizer worker on a Debian or Ubuntu host. It takes about five minutes.

## Add the repository

Import the signing key and add the package source:

```bash
curl -fsSL https://packages.example.test/key.asc | sudo gpg --dearmor -o /usr/share/keyrings/pso.gpg
echo "deb [signed-by=/usr/share/keyrings/pso.gpg] https://packages.example.test/apt stable main" | sudo tee /etc/apt/sources.list.d/pso.list
```

## Install the packages

1. Refresh the package index with `sudo apt update`.
2. Install both packages: `sudo apt install pagespeed-nginx pagespeed-worker`.
3. Reload nginx so it loads the module.

## Verify

Request any page twice and look for the `X-PageSpeed` header:

```nginx
location / {
    pagespeed on;
}
```

**Note:** the first request is always a cache miss; the second should report a hit.
