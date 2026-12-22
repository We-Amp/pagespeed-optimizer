# E2E Test Suite

Docker Compose-based end-to-end tests validating the full nginx → worker pipeline.

## Key Files
- `run_e2e.sh` -- launches Docker stack and runs pytest
- `docker-compose.yml` -- 5 containers: origin, compressed-origin, mutable-origin, worker, nginx (worker and nginx share the cache volume)
- `conftest.py` -- pytest fixtures (wait for services, HTTP helpers)
- `test_user_stories.py` -- user story tests (HTML rewriting, image optimization, CSS inlining)
- `test_configuration.py` -- configuration tests
- `test_browser.py` -- browser analysis tests (requires Chromium)
- `run_browser_tests.sh` -- browser test launcher
- `origin_server.py` -- Python origin server; not used by `docker-compose.yml`, whose origin runs `python3 -m http.server`
- `nginx-e2e.conf` -- nginx config for E2E environment
- `testdata/` -- test HTML, CSS, images

## Running
```bash
./tools/e2e/run_e2e.sh                                   # Full suite
cd tools/e2e && pytest test_user_stories.py -v -k "css"   # Specific test
```

## Architecture

Docker Compose publishes origin (:8082), worker (:9881) and nginx (:8083) on the host.
The worker and nginx share a named volume for the Cyclone cache. Tests hit nginx and verify
optimized responses (format conversion, CSS inlining, HTML rewriting).

## Gotchas
- `docker compose down -v` required for fresh cache (named volume persists).
- Browser tests need Chromium in the container.
