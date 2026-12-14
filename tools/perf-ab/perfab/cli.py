# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Command line: ``run`` measures, ``analyze`` computes stats, the gate and
the reports from a runs.jsonl. ``run`` analyzes at the end too.

Exit codes: 0 gate PASS (or no gate given), 1 gate FAIL, 2 usage/setup
error.
"""

from __future__ import annotations

import argparse
import datetime
import json
import os
import sys
import time

from . import arms as arms_mod
from . import gate as gate_mod
from . import report, stats
from .runner import PROFILES


def _now() -> str:
    return datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds")


def _load_profiles(names: str, path: str | None) -> dict[str, dict]:
    table = dict(PROFILES)
    if path:
        with open(path, encoding="utf-8") as fh:
            for name, prof in json.load(fh).items():
                table[name] = {**PROFILES.get(name, PROFILES["desktop"]), **prof}
    out = {}
    for n in [x.strip() for x in names.split(",") if x.strip()]:
        if n not in table:
            raise SystemExit(
                f"unknown profile {n!r}; known: {', '.join(sorted(table))}"
            )
        out[n] = table[n]
    return out


def _arm_order(order: str, run: int) -> tuple[str, str]:
    if order == "abba" and run % 2 == 1:
        return ("off", "on")
    return ("on", "off")


class _Driver:
    """Keeps arm state (reload mode) and does warm-up and verification."""

    def __init__(self, spec: arms_mod.ArmsSpec, browser, timeout_ms: int, log):
        self.spec = spec
        self.browser = browser
        self.timeout_ms = timeout_ms
        self.log = log
        self.active: str | None = None
        self.verified: set[tuple[str, str, str]] = set()
        # Instances mode: one entry per (arm, page, profile), checked before
        # that combination's first measured run. Written to meta.json.
        self.verifications: list[dict] = []

    def prepare(
        self, arm_name: str, page: str, profile_name: str, profile: dict
    ) -> str:
        """Make ``arm_name`` serve ``page`` and return the URL to measure."""
        spec, arm = self.spec, self.spec.arms[arm_name]
        url = arm.map_url(page)
        if spec.mode == "reload":
            if self.active != arm_name:
                arms_mod.apply_config(arm, spec.token)
                self.active = arm_name
            # Always purge in reload mode: the cached page may have been built
            # under the other arm's setting.
            arms_mod.purge(arm, url, spec.token)
            self._warm(arm, url, profile)
        elif (arm_name, page, profile_name) not in self.verified:
            result = self._warm(arm, url, profile)
            self.verified.add((arm_name, page, profile_name))
            self.verifications.append(
                {
                    "arm": arm_name,
                    "page": page,
                    "profile": profile_name,
                    "result": result,
                }
            )
            self.log(f"verify {profile_name} {arm_name} {page}: {result}")
        return url

    def _warm(self, arm, url: str, profile: dict) -> str:
        """Warm the page on the arm and run the arm's HTML check; return a
        one-line result, raise ArmsError when the check never passes."""
        spec = self.spec
        args, tls = arm.launch_args(), arm.ignore_https_errors
        for _ in range(spec.warm_requests):
            self.browser.fetch_html(url, profile, args, tls, self.timeout_ms)
            time.sleep(spec.warm_delay_ms / 1000)
        if not (arm.html_regex or arm.html_no_regex):
            return "NOT VERIFIED (no html_regex/html_no_regex for this arm)"
        why = "not checked"
        for attempt in range(1, max(1, spec.warm_max_attempts) + 1):
            status, body = self.browser.fetch_html(
                url, profile, args, tls, self.timeout_ms
            )
            why = arm.check_html(body) if status < 400 else f"HTTP {status}"
            if why is None:
                return f"verified (html check passed on attempt {attempt})"
            time.sleep(spec.warm_delay_ms / 1000)
        raise arms_mod.ArmsError(f"arm {arm.name} failed verification for {url}: {why}")


def cmd_run(a: argparse.Namespace) -> int:
    spec = arms_mod.load_arms(a.arms)
    pages = arms_mod.load_corpus(a.corpus)
    profiles = _load_profiles(a.profiles, a.profiles_file)
    os.makedirs(a.out, exist_ok=True)
    runs_path = os.path.join(a.out, "runs.jsonl")
    if os.path.exists(runs_path) and not a.append:
        print(
            f"{runs_path} exists; pass --append or pick another --out", file=sys.stderr
        )
        return 2

    from .runner import Browser

    browser = Browser(a.channel, a.chrome, not a.headed)
    meta = {
        "option": spec.option,
        "mode": spec.mode,
        "runs": a.runs,
        "order": a.order,
        "cache": "warm" if a.warm_cache else "cold",
        "settle_ms": a.settle_ms,
        "profiles": profiles,
        "pages": len(pages),
        "started": _now(),
    }
    driver = _Driver(spec, browser, a.timeout_ms, print)
    errors = 0
    total = len(profiles) * a.runs * len(pages) * 2
    seq = 0
    try:
        if spec.mode == "instances":
            for arm in spec.arms.values():
                arms_mod.apply_config(arm, spec.token)
        with open(runs_path, "a", encoding="utf-8") as out:
            for pname, prof in profiles.items():
                for run in range(a.runs):
                    for page in pages:
                        for arm_name in _arm_order(a.order, run):
                            seq += 1
                            rec = {
                                "profile": pname,
                                "page": page,
                                "arm": arm_name,
                                "run": run,
                                "seq": seq,
                                "ts": _now(),
                            }
                            try:
                                url = driver.prepare(arm_name, page, pname, prof)
                                arm = spec.arms[arm_name]
                                rec["url"] = url
                                rec.update(
                                    browser.measure(
                                        url,
                                        prof,
                                        arm.launch_args(),
                                        arm.ignore_https_errors,
                                        a.settle_ms,
                                        a.timeout_ms,
                                        a.warm_cache,
                                    )
                                )
                                if rec.get("status", 0) >= 400:
                                    rec["error"] = f"HTTP {rec['status']}"
                            except arms_mod.ArmsError:
                                raise
                            except (
                                Exception
                            ) as e:  # one bad run must not end the session
                                rec["error"] = f"{type(e).__name__}: {e}"[:500]
                            if rec.get("error"):
                                errors += 1
                                rec["metrics"] = None
                            out.write(json.dumps(rec, sort_keys=True) + "\n")
                            out.flush()
                            m = rec.get("metrics") or {}
                            print(
                                f"[{seq}/{total}] {pname} run {run} {arm_name} {page} "
                                f"lcp={m.get('lcp')} fcp={m.get('fcp')} cls={m.get('cls')}"
                                + (
                                    f" ERROR {rec['error']}" if rec.get("error") else ""
                                ),
                                flush=True,
                            )
    except arms_mod.ArmsError as e:
        print(f"setup error: {e}", file=sys.stderr)
        return 2
    finally:
        meta["browser_version"] = browser.version
        browser.close()
    meta["verification"] = driver.verifications
    meta["finished"] = _now()
    meta["errors"] = errors
    with open(os.path.join(a.out, "meta.json"), "w", encoding="utf-8") as fh:
        json.dump(meta, fh, indent=2, sort_keys=True)
    a.runs_file = runs_path
    return cmd_analyze(a)


def _read_runs(path: str) -> list[dict]:
    with open(path, encoding="utf-8") as fh:
        return [json.loads(line) for line in fh if line.strip()]


def cmd_analyze(a: argparse.Namespace) -> int:
    records = _read_runs(a.runs_file)
    out_dir = a.out or os.path.dirname(os.path.abspath(a.runs_file))
    meta_path = os.path.join(os.path.dirname(os.path.abspath(a.runs_file)), "meta.json")
    meta = {}
    if os.path.exists(meta_path):
        with open(meta_path, encoding="utf-8") as fh:
            meta = json.load(fh)
    meta.setdefault("errors", sum(1 for r in records if r.get("error")))
    meta["throttle_suspect_runs"] = sum(1 for r in records if r.get("throttle_suspect"))
    analysis = stats.analyze(records, a.bootstrap, a.seed, 0.95, a.min_pairs)
    gate_result = None
    if a.gate:
        gate_result = gate_mod.evaluate(gate_mod.load_spec(a.gate), analysis)
    os.makedirs(out_dir, exist_ok=True)
    report.write_json(
        os.path.join(out_dir, "report.json"),
        report.build_json(meta, analysis, gate_result),
    )
    md = report.render_markdown(meta, analysis, gate_result)
    with open(os.path.join(out_dir, "report.md"), "w", encoding="utf-8") as fh:
        fh.write(md + "\n")
    if meta["throttle_suspect_runs"]:
        print(
            f"warning: {meta['throttle_suspect_runs']} run(s) show a TTFB far below the "
            "emulated latency or a CPU slowdown below the requested one; "
            "throttling may not have applied",
            file=sys.stderr,
        )
    if gate_result:
        print(f"GATE {gate_result['verdict']}")
        for r in gate_result["reasons"]:
            print(f"  - {r}")
        return 0 if gate_result["verdict"] == "PASS" else 1
    return 0


def _add_analysis_args(p: argparse.ArgumentParser) -> None:
    p.add_argument("--gate", help="gate spec JSON (e.g. gates/font-preload.json)")
    p.add_argument("--bootstrap", type=int, default=2000, help="bootstrap iterations")
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--min-pairs", type=int, default=3, help="min valid pairs per page")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="perf_ab.py", description=__doc__)
    sub = ap.add_subparsers(dest="cmd", required=True)

    r = sub.add_parser("run", help="measure ON vs OFF, then analyze")
    r.add_argument("--arms", required=True, help="arms JSON")
    r.add_argument("--corpus", required=True, help="file with one page URL per line")
    r.add_argument("--out", required=True, help="output directory")
    r.add_argument(
        "--runs", type=int, default=15, help="runs per arm per page (default 15)"
    )
    r.add_argument("--profiles", default="mobile,desktop")
    r.add_argument("--profiles-file", help="JSON overriding/adding profiles")
    r.add_argument("--order", choices=("abab", "abba"), default="abab")
    r.add_argument("--warm-cache", action="store_true", help="measure a repeat view")
    r.add_argument(
        "--settle-ms", type=int, default=4500, help="wait after load (default 4500)"
    )
    r.add_argument("--timeout-ms", type=int, default=60000)
    r.add_argument(
        "--channel", default="chromium", help="Playwright channel (chromium, chrome)"
    )
    r.add_argument("--chrome", help="Chrome executable (overrides --channel)")
    r.add_argument("--headed", action="store_true")
    r.add_argument(
        "--append", action="store_true", help="append to an existing runs.jsonl"
    )
    _add_analysis_args(r)
    r.set_defaults(func=cmd_run)

    z = sub.add_parser("analyze", help="stats, gate and reports from runs.jsonl")
    z.add_argument("runs_file", help="runs.jsonl")
    z.add_argument("--out", help="report directory (default: next to runs.jsonl)")
    _add_analysis_args(z)
    z.set_defaults(func=cmd_analyze)

    a = ap.parse_args(argv)
    try:
        return a.func(a)
    except (arms_mod.ArmsError, gate_mod.GateSpecError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
