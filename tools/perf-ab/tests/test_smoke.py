# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Smoke test: the full run -> analyze -> gate path against local static
pages, in a real headless Chromium. Loopback only; no third-party network.

The ON arm serves a font preload without ``crossorigin`` (the font is then
fetched twice: the preload's credentials mode does not match the font
request's) and an image preload nothing uses; the OFF arm serves neither.
So the run must record a double fetch and unused-preload warnings for ON
only, and the gate must FAIL on exactly those hard checks.

Skipped when Playwright or its Chromium is not installed
(``python -m playwright install chromium``).
"""

import json
import os
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import pytest

playwright = pytest.importorskip("playwright.sync_api")

from perfab import cli

FONT_PRELOAD = '<link rel="preload" href="/f.woff2" as="font" type="font/woff2">'
UNUSED_PRELOAD = '<link rel="preload" href="/unused.png" as="image">'
PAGE = """<!DOCTYPE html>
<html><head><title>perf-ab smoke</title>
{preloads}
<style>
@font-face {{ font-family: T; src: url(/f.woff2) format("woff2"); }}
h1 {{ font-family: T, sans-serif; }}
</style></head>
<body><h1>perf-ab smoke page</h1><p>{filler}</p></body></html>
"""


def _page(on: bool) -> bytes:
    preloads = FONT_PRELOAD + UNUSED_PRELOAD if on else ""
    return PAGE.format(preloads=preloads, filler="lorem ipsum " * 200).encode()


class _State:
    def __init__(self, on: bool):
        self.on = on
        self.patches: list[dict] = []
        self.purges: list[str] = []


def _handler(state: _State):
    class H(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def _send(self, code, body, ctype, cache="max-age=60"):
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", cache)
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            path = self.path.split("?", 1)[0]
            if path in ("/", "/index.html", "/other.html"):
                self._send(200, _page(state.on), "text/html; charset=utf-8", "no-cache")
            elif path == "/f.woff2":
                # Not cacheable: the mismatched second request must go to the
                # network rather than to the browser cache.
                self._send(200, b"\0" * 2048, "font/woff2", "no-store")
            elif path == "/unused.png":
                self._send(200, b"\x89PNG\r\n\x1a\n", "image/png")
            elif path == "/v1/config":
                self._send(
                    200,
                    json.dumps({"enable_font_preload": state.on}).encode(),
                    "application/json",
                )
            else:
                self._send(404, b"", "text/plain")

        def _body(self):
            n = int(self.headers.get("Content-Length") or 0)
            return json.loads(self.rfile.read(n) or b"{}")

        def do_PATCH(self):
            body = self._body()
            state.patches.append(body)
            state.on = bool(body.get("enable_font_preload"))
            resp = {"applied": body, "rejected": {}, "warnings": []}
            self._send(200, json.dumps(resp).encode(), "application/json")

        def do_POST(self):
            body = self._body()
            state.purges.append(body.get("url"))
            self._send(200, b'{"purged":1}', "application/json")

    return H


@pytest.fixture
def server_factory():
    servers = []

    def start(on: bool):
        state = _State(on)
        srv = ThreadingHTTPServer(("127.0.0.1", 0), _handler(state))
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        servers.append(srv)
        return f"http://127.0.0.1:{srv.server_address[1]}", state

    yield start
    for s in servers:
        s.shutdown()
        s.server_close()


@pytest.fixture
def chromium_available():
    try:
        with playwright.sync_playwright() as p:
            p.chromium.launch(channel="chromium").close()
    except Exception as e:  # browser not installed
        pytest.skip(f"Chromium for Playwright not available: {e}")


SMOKE_PROFILE = {
    "smoke": {
        "viewport": {"width": 800, "height": 600},
        "device_scale_factor": 1,
        "is_mobile": False,
        "has_touch": False,
        "user_agent": "desktop",
        "latency_ms": 200,
        "download_bps": 4 * 1024 * 1024 / 8,
        "upload_bps": 1024 * 1024 / 8,
        "cpu_slowdown": 2,
    }
}
SMOKE_GATE = {
    "name": "smoke",
    "profiles": ["smoke"],
    "rules": [
        {
            "id": "no-double-fetch",
            "type": "no_double_fetch",
            "arms": ["on"],
            "hard": True,
        },
        {
            "id": "no-unused-preload",
            "type": "max_unused_preload_warnings",
            "arms": ["on"],
            "hard": True,
        },
        {"id": "off-clean", "type": "no_double_fetch", "arms": ["off"]},
        {"id": "off-no-unused", "type": "max_unused_preload_warnings", "arms": ["off"]},
    ],
}
HTML_FONT_PRELOAD = 'rel="preload"[^>]*as="font"'


def _write(path, data):
    with open(path, "w", encoding="utf-8") as fh:
        if isinstance(data, str):
            fh.write(data)
        else:
            json.dump(data, fh)
    return str(path)


def _run(tmp_path, arms, pages, runs=2):
    corpus = _write(
        tmp_path / "corpus.txt", "# smoke corpus\n" + "\n".join(pages) + "\n"
    )
    out = tmp_path / "out"
    rc = cli.main(
        [
            "run",
            "--arms",
            _write(tmp_path / "arms.json", arms),
            "--corpus",
            corpus,
            "--out",
            str(out),
            "--runs",
            str(runs),
            "--profiles",
            "smoke",
            "--profiles-file",
            _write(tmp_path / "profiles.json", SMOKE_PROFILE),
            "--settle-ms",
            "3500",
            "--bootstrap",
            "200",
            "--min-pairs",
            "2",
            "--gate",
            _write(tmp_path / "gate.json", SMOKE_GATE),
        ]
    )
    with open(out / "runs.jsonl", encoding="utf-8") as fh:
        records = [json.loads(line) for line in fh]
    with open(out / "report.json", encoding="utf-8") as fh:
        report = json.load(fh)
    assert (
        (out / "report.md")
        .read_text()
        .startswith("# A/B: enable_font_preload ON vs OFF")
    )
    return rc, records, report


def _check_records(records, runs, pages):
    assert len(records) == runs * len(pages) * 2
    # ABAB: within each (run, page) the ON arm is measured first.
    seq = [
        (r["run"], r["page"], r["arm"]) for r in sorted(records, key=lambda r: r["seq"])
    ]
    assert [s[2] for s in seq] == ["on", "off"] * (runs * len(pages))
    for r in records:
        assert r.get("error") is None, r.get("error")
        m = r["metrics"]
        assert m["fcp"] and m["fcp"] > 0
        assert m["lcp"] and m["lcp"] >= m["fcp"]
        assert m["cls"] is not None
        # Throttling took effect: the document carries the 200 ms latency.
        assert r["nav"]["doc_response_ms"] >= 150, r["nav"]
        assert r["throttle_suspect"] is False
        # The profile's 2x CPU slowdown took effect too.
        assert r["cpu_throttle_suspect"] is False
        assert r["nav"]["cpu_slowdown_measured"] >= 1.5, r["nav"]
        net = r["network"]
        if r["arm"] == "on":
            assert any(u.endswith("/f.woff2") for u in net["double_fetched"]), net
            assert any(u.endswith("/f.woff2") for u in net["double_requested"]), net
            assert r["unused_preload_warnings"], r
        else:
            assert net["double_fetched"] == {} and net["double_requested"] == {}, net
            assert net["fetch_counts"].get(r["url"].rsplit("/", 1)[0] + "/f.woff2") == 1
            assert r["unused_preload_warnings"] == []


def _check_gate(rc, report):
    g = report["gate"]
    assert rc == 1 and g["verdict"] == "FAIL"
    failed = {c["rule"] for c in g["checks"] if not c["pass"]}
    assert failed == {"no-double-fetch", "no-unused-preload"}


def test_smoke_two_instances(tmp_path, server_factory, chromium_available):
    on_url, _ = server_factory(True)
    off_url, _ = server_factory(False)
    arms = {
        "option": "enable_font_preload",
        "mode": "instances",
        "warm": {"requests": 1, "delay_ms": 0, "max_attempts": 2},
        "arms": {
            "on": {"base_url": on_url, "html_regex": HTML_FONT_PRELOAD},
            "off": {"base_url": off_url, "html_no_regex": HTML_FONT_PRELOAD},
        },
    }
    pages = ["/index.html", "/other.html"]
    rc, records, report = _run(tmp_path, arms, pages)
    _check_records(records, 2, pages)
    _check_gate(rc, report)
    assert report["analysis"]["profiles"]["smoke"]["pooled"]["lcp"]["pages"] == 2


def test_smoke_reload_mode(tmp_path, server_factory, chromium_available):
    url, state = server_factory(False)
    arms = {
        "option": "enable_font_preload",
        "mode": "reload",
        "base_url": url,
        "api": url,
        "warm": {"requests": 0, "delay_ms": 0, "max_attempts": 2},
        "arms": {
            "on": {
                "config": {"enable_font_preload": True},
                "html_regex": HTML_FONT_PRELOAD,
            },
            "off": {
                "config": {"enable_font_preload": False},
                "html_no_regex": HTML_FONT_PRELOAD,
            },
        },
    }
    rc, records, report = _run(tmp_path, arms, ["/index.html"])
    _check_records(records, 2, ["/index.html"])
    _check_gate(rc, report)
    # ABAB switches the arm before every measurement and purges every time.
    assert [p["enable_font_preload"] for p in state.patches] == [
        True,
        False,
        True,
        False,
    ]
    assert len(state.purges) == 4 and all(
        p.endswith("/index.html") for p in state.purges
    )


def test_reload_mode_rejected_config_is_a_setup_error(
    tmp_path, server_factory, chromium_available
):
    url, state = server_factory(False)
    arms = {
        "mode": "reload",
        "base_url": url,
        "api": url,
        "arms": {
            "on": {
                "config": {"enable_font_preload": True},
                "html_regex": "never-present-xyz",
            },
            "off": {"config": {"enable_font_preload": False}},
        },
        "warm": {"requests": 0, "delay_ms": 0, "max_attempts": 1},
    }
    corpus = _write(tmp_path / "c.txt", "/index.html\n")
    rc = cli.main(
        [
            "run",
            "--arms",
            _write(tmp_path / "a.json", arms),
            "--corpus",
            corpus,
            "--out",
            str(tmp_path / "o"),
            "--runs",
            "1",
            "--profiles",
            "desktop",
        ]
    )
    assert (
        rc == 2
    )  # verification failed: never measure an arm that is not what it claims
    assert not os.path.exists(tmp_path / "o" / "report.json")
