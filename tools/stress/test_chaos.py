# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Chaos tests: kill/restart, corruption, and socket loss.

Tests system resilience when components fail, restart, or encounter
corrupted state. Verifies graceful degradation and recovery.
"""

import time

import metrics_helpers
import requests
from conftest import compose_check, compose_run, docker_exec


def cache_file():
    """The cache file in use: the worker puts its format number and a hash in
    the configured name (cache.vol becomes cache-<number>-<hash>.vol)."""
    listing = docker_exec("worker", ["sh", "-c", "ls -d /shared/cache-*.vol"])
    files = listing.stdout.split()
    assert len(files) == 1, f"expected one cache file, got {files}: {listing.stderr}"
    return files[0]


def restart_both():
    """Restart the worker while nginx is stopped, and wait until it is healthy.

    The worker does not make a damaged cache file new while another process has
    it open.  These are the steps that its log line gives for that.
    """
    compose_check("stop", "nginx")
    compose_check("restart", "worker")
    compose_check("start", "nginx")
    metrics_helpers.wait_for_health("OK")


def assert_optimizes_again(client, origin_url, marker):
    """A stylesheet nobody asked for before is served optimized: nginx reaches
    the worker, and the worker does its work."""
    path = "/css/style-1k.css"
    original = requests.get(origin_url + path, timeout=10)
    assert original.status_code == 200
    client.poll_for_hit(
        f"{path}?{marker}",
        timeout=60.0,
        expect_smaller_than=len(original.content),
    )


class TestWorkerRecovery:
    """Worker kill and restart tests."""

    def test_worker_kill9_recovery(self, stress_services, client):
        """SIGKILL worker, verify nginx still serves, restart worker."""
        base_url = stress_services.nginx_url

        # Ensure nginx is working first
        r = requests.get(base_url + "/images/img-100k.jpg?kill9", timeout=10)
        assert r.status_code == 200

        # Kill the worker
        compose_run("kill", "-s", "KILL", "worker")
        time.sleep(1)

        # Nginx should still serve (via origin proxy, as MISS)
        r = requests.get(base_url + "/images/img-100k.jpg?kill9_after", timeout=10)
        assert r.status_code < 500, f"Nginx returned {r.status_code} after worker kill"

        # Restart worker and poll until healthy
        compose_run("start", "worker")
        deadline = time.time() + 30
        while time.time() < deadline:
            try:
                health = metrics_helpers.get_health_via_docker()
                if "OK" in str(health):
                    break
            except Exception:
                pass
            time.sleep(1)

        # Worker should recover and process new requests
        r = requests.get(base_url + "/images/img-100k.jpg?kill9_recovery", timeout=10)
        assert r.status_code == 200

        health = metrics_helpers.get_health_via_docker()
        assert "OK" in health, f"Worker unhealthy after recovery: {health}"
        assert_optimizes_again(client, stress_services.origin_url, "kill9_recovery")

    def test_worker_restart_preserves_cache(self, stress_services, warm_cache):
        """Warm 5 URLs, restart worker, verify cache survives."""
        base_url = stress_services.nginx_url
        paths = warm_cache

        # Verify at least some are HITs
        initial_hits = 0
        for path in paths:
            try:
                r = requests.get(base_url + path, timeout=5)
                if r.headers.get("X-PageSpeed") == "HIT":
                    initial_hits += 1
            except Exception:
                pass

        # Restart worker (graceful) and poll until healthy
        compose_run("restart", "worker")
        deadline = time.time() + 30
        while time.time() < deadline:
            try:
                health = metrics_helpers.get_health_via_docker()
                if "OK" in str(health):
                    break
            except Exception:
                pass
            time.sleep(1)

        # Re-check: cache file should persist across worker restart
        post_hits = 0
        for path in paths:
            try:
                r = requests.get(base_url + path, timeout=5)
                if r.headers.get("X-PageSpeed") == "HIT":
                    post_hits += 1
            except Exception:
                pass

        # Cache file is shared via volume, so HITs should persist
        assert post_hits >= initial_hits - 1, (
            f"Cache lost: had {initial_hits} HITs before, {post_hits} after restart"
        )


class TestCacheCorruption:
    """Cache file corruption recovery tests."""

    def test_missing_cache_file(self, stress_services, client):
        """Delete the cache file, restart both, verify recovery."""
        base_url = stress_services.nginx_url

        # Delete cache file
        deleted = docker_exec("worker", ["rm", cache_file()])
        assert deleted.returncode == 0, deleted.stderr

        # Restart both services and poll until healthy
        restart_both()

        # Should be able to serve new requests
        r = requests.get(base_url + "/images/img-100k.jpg?missing_cache", timeout=10)
        assert r.status_code < 500, f"Failed after cache deletion: {r.status_code}"

        # With a new cache file, which stores and serves pages
        cache_file()
        client.assert_hit(client.poll_for_hit("/css/style-1k.css?missing_cache"))

    def test_truncated_cache_file(self, stress_services, client):
        """Truncate the cache file to 0 bytes, restart, verify recovery."""
        base_url = stress_services.nginx_url

        # Truncate cache
        truncated = docker_exec("worker", ["truncate", "-s", "0", cache_file()])
        assert truncated.returncode == 0, truncated.stderr

        # Restart both and poll until healthy
        restart_both()

        # System should either re-initialize or fail gracefully
        try:
            r = requests.get(
                base_url + "/images/img-100k.jpg?truncated_cache", timeout=10
            )
            # Either works (re-initialized) or returns a proxy response
            assert r.status_code < 500, f"5xx after truncated cache: {r.status_code}"
        except requests.ConnectionError:
            # Nginx might need more time to recover
            time.sleep(5)
            r = requests.get(
                base_url + "/images/img-100k.jpg?truncated_cache2", timeout=10
            )
            assert r.status_code < 500

        # The cache stores and serves pages again
        cache_file()
        client.assert_hit(client.poll_for_hit("/css/style-1k.css?truncated_cache"))

    def test_damaged_cache_file_held_open(self, stress_services, client):
        """The worker leaves a damaged file alone while nginx has it open, and
        the steps in its log line bring the cache back."""
        client.assert_hit(client.poll_for_hit("/css/style-1k.css?held_open"))

        # Overwrite the header only: nginx then keeps the file open.
        damaged = docker_exec(
            "worker",
            ["dd", "if=/dev/zero", f"of={cache_file()}"]
            + ["bs=64", "count=1", "conv=notrunc"],
        )
        assert damaged.returncode == 0, damaged.stderr

        since = time.time()
        compose_check("restart", "worker")
        metrics_helpers.wait_for_health("DEGRADED")
        log = compose_run("logs", "--no-color", "--since", str(int(since)), "worker")
        assert (
            "stop the web server, restart the optimizer, then start the web server"
            in log.stdout + log.stderr
        ), f"The worker's log does not say what to do: {log.stdout[-2000:]}"

        # Pages are still served meanwhile.
        r = requests.get(
            stress_services.nginx_url + "/css/style-1k.css?held_open2", timeout=10
        )
        assert r.status_code == 200

        restart_both()
        client.assert_hit(client.poll_for_hit("/css/style-1k.css?held_open3"))


class TestSocketRecovery:
    """Unix socket failure tests."""

    def test_worker_socket_missing(self, stress_services, client):
        """Remove worker socket, make requests -- nginx should proxy to origin."""
        base_url = stress_services.nginx_url

        # Remove the worker socket
        docker_exec("worker", "rm -f /shared/pagespeed.sock")
        time.sleep(1)

        # Nginx should still serve via origin proxy
        r = requests.get(base_url + "/images/img-100k.jpg?no_socket", timeout=10)
        assert r.status_code < 500, (
            f"Nginx returned {r.status_code} without worker socket"
        )

        # Restart worker to restore socket, poll until healthy
        compose_run("restart", "worker")
        deadline = time.time() + 30
        while time.time() < deadline:
            try:
                health = metrics_helpers.get_health_via_docker()
                if "OK" in str(health):
                    break
            except Exception:
                pass
            time.sleep(1)

        # Verify recovery
        r = requests.get(base_url + "/images/img-100k.jpg?socket_restored", timeout=10)
        assert r.status_code == 200
        assert_optimizes_again(client, stress_services.origin_url, "socket_restored")


class TestNginxResilience:
    """Nginx resilience tests."""

    def test_nginx_reload_under_load(self, stress_services):
        """nginx -s reload during sustained load."""
        base_url = stress_services.nginx_url
        import threading
        from concurrent.futures import ThreadPoolExecutor, as_completed

        errors_before = 0
        errors_during = 0
        errors_after = 0
        total = 0
        stop = threading.Event()

        def send_requests(phase_name):
            nonlocal total
            count = 0
            errs = 0
            while not stop.is_set() and count < 100:
                try:
                    r = requests.get(
                        base_url + f"/images/img-100k.jpg?reload={count}",
                        timeout=5,
                    )
                    if r.status_code >= 500:
                        errs += 1
                except Exception:
                    errs += 1
                count += 1
                total += 1
                time.sleep(0.01)
            return errs

        # Phase 1: Baseline load
        with ThreadPoolExecutor(max_workers=10) as pool:
            futures = [pool.submit(send_requests, "before") for _ in range(5)]
            time.sleep(1)

            # Phase 2: Trigger reload
            docker_exec("nginx", "nginx -s reload")

            # Phase 3: Continue during reload
            time.sleep(2)
            stop.set()

            for f in as_completed(futures):
                errors_during += f.result()

        time.sleep(2)

        # After reload, normal operation should resume
        for i in range(10):
            try:
                r = requests.get(
                    base_url + f"/images/img-100k.jpg?post_reload={i}", timeout=5
                )
                if r.status_code >= 500:
                    errors_after += 1
            except Exception:
                errors_after += 1

        # Error rate during reload should be low (< 2% with the fix)
        assert errors_during < total * 0.02, (
            f"Too many errors during reload: {errors_during}/{total} "
            f"({errors_during / max(total, 1) * 100:.1f}%)"
        )
        assert errors_after == 0, f"{errors_after} errors after reload completed"

    def test_nginx_reload_preserves_cache_hits(self, stress_services, warm_cache):
        """Warm cache, reload, verify HITs still work immediately after reload.

        Regression test for bug #8: inherited cache handles should allow
        the new worker process to serve HITs without a cold-start gap.
        """
        base_url = stress_services.nginx_url
        paths = warm_cache

        # Verify we have some HITs before reload
        hits_before = 0
        for path in paths:
            try:
                r = requests.get(base_url + path, timeout=5)
                if r.headers.get("X-PageSpeed") == "HIT":
                    hits_before += 1
            except Exception:
                pass

        # Trigger reload
        docker_exec("nginx", "nginx -s reload")
        time.sleep(1)

        # Check HITs immediately after reload
        hits_after = 0
        for path in paths:
            try:
                r = requests.get(base_url + path, timeout=5)
                if r.headers.get("X-PageSpeed") == "HIT":
                    hits_after += 1
            except Exception:
                pass

        # With the fix, inherited cache handles mean no cold-start gap
        assert hits_after >= hits_before - 1, (
            f"Cache HITs dropped after reload: {hits_before} -> {hits_after}"
        )
