# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Browser measurement: one navigation per run in a fresh Chrome.

Each run launches a new browser (a new temporary profile, so an empty HTTP
cache), attaches a CDP session to the page, applies network and CPU
throttling through CDP (Network.emulateNetworkConditions,
Emulation.setCPUThrottlingRate), navigates, waits ``settle_ms`` after the
load event (long enough for Chrome's "preloaded but not used" warning,
which fires about 3 s after load) and reads LCP, FCP and CLS collected by
PerformanceObserver instances injected before any page script runs.

Both kinds of throttling are checked on every run: the document response
must carry the emulated latency, and on a profile with a CPU slowdown the
same busy work is timed throttled and then unthrottled on the loaded page.
A run where either did not take effect is marked ``throttle_suspect``.

Warm-cache mode loads the page once, unthrottled, in the same browser
context and measures a second navigation in a new tab.

The CDP Network log of the measured navigation is reduced to a per-URL
count of network fetches (requests not served from the memory or disk
cache); any URL fetched more than once is reported as a double fetch.
Console messages about unused or mismatched preloads are collected from
the CDP Log domain.
"""

from __future__ import annotations

import re
import time
from dataclasses import dataclass, field

# Profiles modelled on the Lighthouse mobile ("Slow 4G" + 4x CPU) and
# desktop presets. Throughput in bytes per second for CDP.
PROFILES: dict[str, dict] = {
    "mobile": {
        "viewport": {"width": 412, "height": 823},
        "device_scale_factor": 1.75,
        "is_mobile": True,
        "has_touch": True,
        "user_agent": "mobile",
        "latency_ms": 562.5,
        "download_bps": 1.4 * 1024 * 1024 / 8,
        "upload_bps": 0.7 * 1024 * 1024 / 8,
        "cpu_slowdown": 4,
    },
    "desktop": {
        "viewport": {"width": 1350, "height": 940},
        "device_scale_factor": 1,
        "is_mobile": False,
        "has_touch": False,
        "user_agent": "desktop",
        "latency_ms": 40,
        "download_bps": 10 * 1024 * 1024 / 8,
        "upload_bps": 10 * 1024 * 1024 / 8,
        "cpu_slowdown": 1,
    },
}

CHROME_ARGS = [
    "--disable-background-networking",
    "--disable-component-update",
    "--disable-default-apps",
    "--disable-domain-reliability",
    "--disable-sync",
    "--metrics-recording-only",
    "--no-first-run",
]

METRICS_INIT_SCRIPT = r"""
(() => {
  if (window !== window.top || window.__perfab) return;
  const s = { lcp: null, fcp: null, cls: 0, lcpEntries: 0, shifts: 0 };
  window.__perfab = s;
  const observe = (type, cb) => {
    try {
      new PerformanceObserver((list) => list.getEntries().forEach(cb))
        .observe({ type, buffered: true });
    } catch (e) { /* unsupported entry type */ }
  };
  observe('largest-contentful-paint', (e) => { s.lcp = e.startTime; s.lcpEntries++; });
  observe('paint', (e) => { if (e.name === 'first-contentful-paint') s.fcp = e.startTime; });
  // CLS: the largest session window (gap < 1 s, window < 5 s), excluding
  // shifts after user input -- the web-vitals definition.
  let session = 0, first = 0, last = 0, open = false;
  observe('layout-shift', (e) => {
    if (e.hadRecentInput) return;
    s.shifts++;
    if (open && e.startTime - last < 1000 && e.startTime - first < 5000) {
      session += e.value;
    } else {
      session = e.value; first = e.startTime; open = true;
    }
    last = e.startTime;
    if (session > s.cls) s.cls = session;
  });
})();
"""

READ_METRICS = """() => {
  const s = window.__perfab || {};
  const n = performance.getEntriesByType('navigation')[0];
  return {
    lcp: s.lcp, fcp: s.fcp, cls: s.cls, lcpEntries: s.lcpEntries, shifts: s.shifts,
    ttfb: n ? n.responseStart - n.requestStart : null,
  };
}"""

# Counts fixed-size units of busy work done in ``ms`` milliseconds of wall
# time, on the page's main thread.  CPU throttling slows the main thread, so
# the count drops by about the throttling rate.
CPU_CALIBRATION = """(ms) => {
  const end = performance.now() + ms;
  let n = 0, x = 0;
  while (performance.now() < end) {
    for (let i = 0; i < 2000; i++) x += Math.sqrt(i);
    n++;
  }
  return x > 0 ? n : 0;
}"""

CPU_CALIBRATION_MS = 200


def cpu_throttle_suspect(requested: float, measured: float | None) -> bool:
    """True when a requested CPU slowdown did not take effect: the measured
    slowdown is below the midpoint between none (1x) and the requested rate,
    or could not be measured. An unthrottled profile is never suspect."""
    if requested <= 1:
        return False
    if measured is None:
        return True
    return measured < 1 + (requested - 1) / 2


UNUSED_PRELOAD_PATTERNS = (
    re.compile(r"preloaded using link preload but not used", re.I),
    re.compile(r"preload .*is found, but is not used", re.I),
    re.compile(r"preload.*not used", re.I),
)
_SKIP_SCHEMES = ("data:", "blob:", "about:", "chrome", "devtools:")


@dataclass
class NetworkLog:
    """Collects CDP Network events for one navigation."""

    hops: dict[str, list[str]] = field(default_factory=dict)
    cached: set[str] = field(default_factory=set)
    doc_request_id: str | None = None
    doc_sent: float | None = None
    doc_response_ms: float | None = None

    def on_request(self, ev: dict) -> None:
        url = (ev.get("request") or {}).get("url", "")
        if not url or url.startswith(_SKIP_SCHEMES):
            return
        self.hops.setdefault(ev["requestId"], []).append(url)
        if ev.get("type") == "Document" and self.doc_request_id in (
            None,
            ev["requestId"],
        ):
            self.doc_request_id = ev["requestId"]
            self.doc_sent = ev.get("timestamp")

    def on_served_from_cache(self, ev: dict) -> None:
        self.cached.add(ev["requestId"])

    def on_response(self, ev: dict) -> None:
        if ev["requestId"] == self.doc_request_id and self.doc_sent is not None:
            # CDP timestamps, seconds: request sent -> response headers seen
            # by the page, including the emulated latency.
            self.doc_response_ms = round((ev["timestamp"] - self.doc_sent) * 1000, 1)
        r = ev.get("response") or {}
        if (
            r.get("fromDiskCache")
            or r.get("fromPrefetchCache")
            or r.get("fromServiceWorker")
        ):
            self.cached.add(ev["requestId"])

    def summary(self) -> dict:
        """``request_counts`` counts every request per URL, cache hits
        included; ``fetch_counts`` only those that went to the network.
        ``double_requested`` / ``double_fetched`` list the URLs above 1."""
        requests: dict[str, int] = {}
        fetches: dict[str, int] = {}
        for rid, urls in self.hops.items():
            for u in urls:
                requests[u] = requests.get(u, 0) + 1
            # A cache hit replaces the network fetch of the request's last hop.
            for u in urls[:-1] if rid in self.cached else urls:
                fetches[u] = fetches.get(u, 0) + 1
        return {
            "requests": sum(requests.values()),
            "network_fetches": sum(fetches.values()),
            "request_counts": requests,
            "fetch_counts": fetches,
            "double_requested": {u: c for u, c in requests.items() if c > 1},
            "double_fetched": {u: c for u, c in fetches.items() if c > 1},
        }


def classify_console(messages: list[str]) -> tuple[list[str], list[str]]:
    """Split console texts into (unused-preload warnings, other preload
    messages)."""
    unused, other = [], []
    for m in messages:
        if any(p.search(m) for p in UNUSED_PRELOAD_PATTERNS):
            if m not in unused:
                unused.append(m)
        elif "preload" in m.lower() and m not in other:
            other.append(m)
    return unused, other


def user_agent(kind: str, browser_version: str) -> str:
    major = browser_version.split(".", 1)[0] or "0"
    if kind == "mobile":
        return (
            "Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 (KHTML, like Gecko) "
            f"Chrome/{major}.0.0.0 Mobile Safari/537.36"
        )
    return (
        "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) "
        f"Chrome/{major}.0.0.0 Safari/537.36"
    )


class Browser:
    """Thin wrapper around Playwright: one fresh browser per run."""

    def __init__(self, channel: str | None, executable: str | None, headless: bool):
        from playwright.sync_api import (
            sync_playwright,  # lazy: stats/gate need no browser
        )

        self._pw = sync_playwright().start()
        self.channel = channel
        self.executable = executable
        self.headless = headless
        self.version = ""

    def close(self) -> None:
        self._pw.stop()

    def _launch(self, extra_args: list[str]):
        kwargs = {"headless": self.headless, "args": CHROME_ARGS + extra_args}
        if self.executable:
            kwargs["executable_path"] = self.executable
        elif self.channel:
            kwargs["channel"] = self.channel
        b = self._pw.chromium.launch(**kwargs)
        self.version = b.version
        return b

    def _context(self, browser, profile: dict, ignore_https_errors: bool):
        ua = profile.get("user_agent", "desktop")
        if ua in ("mobile", "desktop"):
            ua = user_agent(ua, browser.version)
        return browser.new_context(
            viewport=profile["viewport"],
            device_scale_factor=profile["device_scale_factor"],
            is_mobile=profile["is_mobile"],
            has_touch=profile["has_touch"],
            user_agent=ua,
            ignore_https_errors=ignore_https_errors,
        )

    def fetch_html(
        self,
        url: str,
        profile: dict,
        launch_args: list[str],
        ignore_https_errors: bool,
        timeout_ms: int,
    ) -> tuple[int, str]:
        """Navigate once, unthrottled; return (status, raw response body).
        Used to warm the server-side cache and to verify the arm."""
        b = self._launch(launch_args)
        try:
            ctx = self._context(b, profile, ignore_https_errors)
            page = ctx.new_page()
            resp = page.goto(url, wait_until="load", timeout=timeout_ms)
            if resp is None:
                return 0, ""
            return resp.status, resp.text()
        finally:
            b.close()

    def measure(
        self,
        url: str,
        profile: dict,
        launch_args: list[str],
        ignore_https_errors: bool,
        settle_ms: int,
        timeout_ms: int,
        warm_cache: bool,
    ) -> dict:
        b = self._launch(launch_args)
        try:
            ctx = self._context(b, profile, ignore_https_errors)
            ctx.add_init_script(METRICS_INIT_SCRIPT)
            if warm_cache:
                prime = ctx.new_page()
                prime.goto(url, wait_until="load", timeout=timeout_ms)
                prime.wait_for_timeout(1000)
                prime.close()
            page = ctx.new_page()
            cdp = ctx.new_cdp_session(page)
            net = NetworkLog()
            console: list[str] = []
            cdp.on("Network.requestWillBeSent", net.on_request)
            cdp.on("Network.requestServedFromCache", net.on_served_from_cache)
            cdp.on("Network.responseReceived", net.on_response)
            cdp.on(
                "Log.entryAdded", lambda ev: console.append(ev["entry"].get("text", ""))
            )
            page.on("console", lambda msg: console.append(msg.text))
            cdp.send("Network.enable")
            cdp.send("Log.enable")
            cdp.send(
                "Network.emulateNetworkConditions",
                {
                    "offline": False,
                    "latency": profile["latency_ms"],
                    "downloadThroughput": profile["download_bps"],
                    "uploadThroughput": profile["upload_bps"],
                },
            )
            cdp.send(
                "Emulation.setCPUThrottlingRate", {"rate": profile["cpu_slowdown"]}
            )
            t0 = time.monotonic()
            resp = page.goto(url, wait_until="load", timeout=timeout_ms)
            load_ms = (time.monotonic() - t0) * 1000
            page.wait_for_timeout(settle_ms)
            m = page.evaluate(READ_METRICS)
            # CPU throttling check, after the metrics are read: the same
            # busy work throttled and then unthrottled on the loaded page.
            cpu_rate = profile["cpu_slowdown"]
            cpu_measured = None
            if cpu_rate > 1:
                throttled = page.evaluate(CPU_CALIBRATION, CPU_CALIBRATION_MS)
                cdp.send("Emulation.setCPUThrottlingRate", {"rate": 1})
                unthrottled = page.evaluate(CPU_CALIBRATION, CPU_CALIBRATION_MS)
                if throttled > 0 and unthrottled > 0:
                    cpu_measured = round(unthrottled / throttled, 2)
            cpu_suspect = cpu_throttle_suspect(cpu_rate, cpu_measured)
            unused, other = classify_console(console)
            doc_ms = net.doc_response_ms
            latency = profile["latency_ms"]
            return {
                "status": resp.status if resp else 0,
                "metrics": {
                    "lcp": m.get("lcp"),
                    "fcp": m.get("fcp"),
                    "cls": m.get("cls"),
                },
                "nav": {
                    "ttfb_ms": m.get("ttfb"),
                    "doc_response_ms": doc_ms,
                    "load_wall_ms": round(load_ms, 1),
                    "lcp_entries": m.get("lcpEntries"),
                    "layout_shifts": m.get("shifts"),
                    "cpu_slowdown_measured": cpu_measured,
                },
                # The document request carries the emulated latency, so its
                # CDP-timed response (request sent -> headers) far below it
                # means throttling did not apply. Navigation Timing cannot
                # show this: Chrome adds the delay outside those marks.
                # A CPU slowdown that did not take effect counts the same.
                "throttle_suspect": bool(
                    latency and doc_ms is not None and doc_ms < 0.5 * latency
                )
                or cpu_suspect,
                "cpu_throttle_suspect": cpu_suspect,
                "network": net.summary(),
                "unused_preload_warnings": unused,
                "preload_messages": other,
            }
        finally:
            b.close()
