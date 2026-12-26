# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Proactive multi-variant generation stress tests.

Tests the worker's ability to handle concurrent proactive variant generation
(multiple formats x viewports x densities x save-data from a single decode),
including large images and sustained throughput.

Note: Notifications are sent by nginx on cache MISS, not manually.
The query string is part of the cache key: it keeps these tests apart from the
others, which ask for the same files.
"""

import time

import metrics_helpers
import pytest
import requests
from conftest import PROACTIVE_DEADLINE_SECONDS


def _poll_stats_safe():
    """Query STATS, returning None on timeout/failure instead of raising."""
    try:
        raw = metrics_helpers.get_stats_via_docker(timeout=10)
        return metrics_helpers.parse_stats(raw)
    except Exception:
        return None


@pytest.mark.usefixtures("idle_worker")
class TestProactiveVariantGeneration:
    """Multi-variant generation stress tests."""

    @staticmethod
    def _assert_gets_optimized(stress_services, client, path):
        original = requests.get(stress_services.origin_url + path, timeout=30)
        assert original.status_code == 200
        client.poll_for_hit(
            path,
            timeout=PROACTIVE_DEADLINE_SECONDS,
            headers={"Accept": "image/webp,*/*"},
            expect_smaller_than=len(original.content),
        )

    def test_concurrent_proactive_generation(self, stress_services, client):
        """Fetch multiple different images, verify that each gets optimized."""
        paths = [
            "/images/img-100k.jpg?proactive",
            "/images/img-500k.jpg?proactive",
            "/images/img-1m.jpg?proactive",
            "/images/static.gif?proactive",
        ]

        # nginx notifies the worker on every answer that is not the exact
        # variant. The repeats also reach the pagespeed_hot_threshold of 3.
        for path in paths:
            client.assert_miss(client.get(path, timeout=15))
            for _ in range(3):
                assert client.get(path, timeout=15).status_code == 200

        for path in paths:
            self._assert_gets_optimized(stress_services, client, path)

    def test_large_image_proactive(self, stress_services, client):
        """Fetch 5MB image, verify that it gets optimized."""
        path = "/images/img-5m.jpg?proactive"
        client.assert_miss(client.get(path, timeout=30))
        for _ in range(3):
            assert client.get(path, timeout=30).status_code == 200

        self._assert_gets_optimized(stress_services, client, path)

    def test_image_variant_throughput(self, stress_services):
        """Verify the image work since idle_worker restarted the worker.

        Checks the totals since then: that the worker has processed a healthy
        number of images and generated variants across multiple formats.
        """
        # Wait for any in-progress work to finish, then check totals
        deadline = time.time() + PROACTIVE_DEADLINE_SECONDS
        stats = None
        while time.time() < deadline:
            stats = _poll_stats_safe()
            if stats is not None:
                images = stats.get("by_type", {}).get("images", {})
                images_n = images.get("n", 0) if isinstance(images, dict) else 0
                written = stats.get("variants", {}).get("written", 0)
                if images_n >= 3 and written >= 10:
                    break
            time.sleep(2)

        assert stats is not None, "Could not query STATS"
        images = stats.get("by_type", {}).get("images", {})
        images_n = images.get("n", 0) if isinstance(images, dict) else 0
        total_written = stats.get("variants", {}).get("written", 0)
        by_format = stats.get("by_format", {})

        assert images_n >= 3, f"Expected >= 3 images processed total, got {images_n}"
        assert total_written >= 10, (
            f"Expected >= 10 total variants written, got {total_written}"
        )
        # Should have at least two format types
        formats_used = [f for f, c in by_format.items() if c > 0]
        assert len(formats_used) >= 2, f"Expected >= 2 formats used, got {formats_used}"
