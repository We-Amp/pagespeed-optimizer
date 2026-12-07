---
title: Deploying with containers - Lantern
description: Run the Lantern server in a container with a persistent volume.
---

# Deploying with containers

The official image runs as an unprivileged user and stores its data under `/var/lib/lantern`.

## Volumes[¶](#volumes)

Mount a named volume so the data outlives the container:

```
docker run -d -v lantern-data:/var/lib/lantern lantern/server:4
```

```
podman run -d -v lantern-data:/var/lib/lantern lantern/server:4
```

### Upgrading from version 3

Version 4 changes the data layout; run the migration command once before starting the new image.

## Health checks[¶](#health-checks)

The server answers `GET /healthz` with status 200 once it accepts connections.

Last update: November 3, 2026
