# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""The optimized copy after an expired stylesheet is fetched again (#1262).

The front stage records the origin's bytes in the slot the optimizer later
writes its optimized copy over.  When a cached stylesheet expires and the
origin answers the refetch with a full 200 (it sends no validator, or it
ignores the one it sent), that slot holds the origin's bytes again.  The
compressed copies stay optimized, so only a client that does not accept a
compressed response notices: it must get the optimized copy back once the
optimizer has rebuilt it, within its retry window, not the unoptimized
origin copy for as long as the entry lives.

Every test uses its own path (/refetch/<uuid>.css, see compliance_origin.py),
so no test inherits another's cache entry.
"""

import time
import uuid

import pytest

# requests sends `Accept-Encoding: gzip, deflate` by default; None drops it.
NO_ACCEPT_ENCODING = {"Accept-Encoding": None}

# The origin's max-age for these routes.  Long enough that the first
# optimization lands before the entry expires.
MAX_AGE = 6

# The optimizer retries a URL whose optimized copy has gone at most once per
# 10 s window; the margin covers the rebuild itself on a loaded host.
REBUILD_BOUND = 10 + 8


def _path(query: str) -> str:
    return f"/refetch/{uuid.uuid4().hex}.css?ma={MAX_AGE}{query}"


def _is_optimized_hit(response, origin_size: int) -> bool:
    return (
        response.headers.get("X-PageSpeed") == "HIT"
        and len(response.content) < origin_size
    )


def _expect_optimized_after_refetch(client, origin_client, path: str):
    origin_size = len(origin_client.get(path).content)

    client.get(path, headers=NO_ACCEPT_ENCODING)
    warm = client.poll_for_hit(
        path,
        headers=NO_ACCEPT_ENCODING,
        timeout=20,
        expect_smaller_than=origin_size,
    )
    assert _is_optimized_hit(warm, origin_size), (
        "no optimized copy before expiry: "
        f"X-PageSpeed={warm.headers.get('X-PageSpeed')} "
        f"size={len(warm.content)} origin={origin_size}"
    )

    # Past max-age with a margin: ages are whole seconds.
    time.sleep(MAX_AGE + 1.5)
    refetched = client.get(path, headers=NO_ACCEPT_ENCODING)
    assert refetched.status_code == 200
    assert refetched.headers.get("X-PageSpeed") != "REVALIDATED", (
        "the origin must answer the refetch with a full 200"
    )

    deadline = time.time() + REBUILD_BOUND
    seen = []
    while time.time() < deadline:
        r = client.get(path, headers=NO_ACCEPT_ENCODING)
        if _is_optimized_hit(r, origin_size):
            assert r.content == warm.content
            return
        seen.append(f"{r.headers.get('X-PageSpeed')}/{len(r.content)}")
        time.sleep(0.25)
    pytest.fail(
        f"no optimized copy within {REBUILD_BOUND} s of the refetch "
        f"(origin {origin_size} bytes, optimized {len(warm.content)}); "
        f"last responses: {seen[-6:]}"
    )


class TestOptimizedCopyAfterRefetch:
    def test_no_validator(self, client, origin_client):
        """No ETag and no Last-Modified: every expiry is a full refetch."""
        _expect_optimized_after_refetch(client, origin_client, _path(""))

    def test_etag_answered_with_200(self, client, origin_client):
        """An ETag the origin does not honour: the conditional refetch is
        answered with a full 200, not a 304."""
        _expect_optimized_after_refetch(client, origin_client, _path("&etag=1"))
