# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Paired statistics for the A/B harness.

Every page is measured as N paired runs: run i of the ON arm is paired with
run i of the OFF arm (they are measured back to back, see runner.py), so
the unit of comparison is the paired difference d_i = on_i - off_i.

Lower is better for every metric (LCP, FCP, CLS), so a negative difference
is an improvement.

Two units:
  * ``abs`` -- the median paired difference, in the metric's own unit
    (milliseconds for LCP/FCP, unitless for CLS).
  * ``pct`` -- the median paired difference relative to the OFF median,
    in percent. Undefined (None) when the OFF median is 0, which is common
    for CLS.

Per page, the 95% CI comes from a bootstrap over the run pairs. Corpus-wide
the statistic is the mean over pages of the per-page statistic (each page
weighs the same), and its CI comes from a two-level (hierarchical) paired
bootstrap: resample pages with replacement, then resample run pairs within
each drawn page.

Stdlib only; deterministic for a given seed.
"""

from __future__ import annotations

import math
import random
import statistics
from collections.abc import Iterable, Sequence

METRICS = ("lcp", "fcp", "cls")
UNITS = ("abs", "pct")

Pair = tuple[float, float]  # (on, off)


def percentile(sorted_values: Sequence[float], q: float) -> float:
    """Linear-interpolated percentile, q in [0, 1], of pre-sorted values."""
    if not sorted_values:
        raise ValueError("percentile of empty sequence")
    if len(sorted_values) == 1:
        return float(sorted_values[0])
    pos = q * (len(sorted_values) - 1)
    lo = math.floor(pos)
    hi = math.ceil(pos)
    frac = pos - lo
    return float(sorted_values[lo] + (sorted_values[hi] - sorted_values[lo]) * frac)


def pair_statistic(pairs: Sequence[Pair], unit: str) -> float | None:
    """Median paired difference (abs) or that median relative to the OFF
    median, in percent (pct). Returns None when undefined."""
    if not pairs:
        return None
    med_diff = statistics.median(on - off for on, off in pairs)
    if unit == "abs":
        return float(med_diff)
    if unit == "pct":
        med_off = statistics.median(off for _, off in pairs)
        if med_off <= 0:
            return None
        return float(med_diff) / float(med_off) * 100.0
    raise ValueError(f"unknown unit {unit!r}")


def _resample(rng: random.Random, items: Sequence) -> list:
    n = len(items)
    return [items[rng.randrange(n)] for _ in range(n)]


def _ci(values: list[float], level: float) -> tuple[float, float] | None:
    if not values:
        return None
    values.sort()
    alpha = (1.0 - level) / 2.0
    return (percentile(values, alpha), percentile(values, 1.0 - alpha))


def page_bootstrap(
    pairs: Sequence[Pair],
    unit: str,
    iterations: int,
    rng: random.Random,
    level: float = 0.95,
) -> tuple[float, float] | None:
    """Percentile bootstrap CI of pair_statistic over the run pairs."""
    if len(pairs) < 2:
        return None
    stats = []
    for _ in range(iterations):
        s = pair_statistic(_resample(rng, pairs), unit)
        if s is not None:
            stats.append(s)
    # A CI that silently drops most resamples would be meaningless.
    if len(stats) < iterations * 0.9:
        return None
    return _ci(stats, level)


def pooled_statistic(pages: dict[str, Sequence[Pair]], unit: str) -> float | None:
    """Mean over pages of the per-page statistic (pages where it is
    undefined are left out)."""
    vals = [pair_statistic(p, unit) for p in pages.values()]
    vals = [v for v in vals if v is not None]
    if not vals:
        return None
    return sum(vals) / len(vals)


def pooled_bootstrap(
    pages: dict[str, Sequence[Pair]],
    unit: str,
    iterations: int,
    rng: random.Random,
    level: float = 0.95,
) -> tuple[float, float] | None:
    """Two-level paired bootstrap: resample pages, then run pairs within
    each drawn page; percentile CI of pooled_statistic."""
    page_pairs = [p for p in pages.values() if p]
    if not page_pairs:
        return None
    stats = []
    for _ in range(iterations):
        drawn = _resample(rng, page_pairs)
        vals = []
        for p in drawn:
            v = pair_statistic(_resample(rng, p), unit)
            if v is not None:
                vals.append(v)
        if vals:
            stats.append(sum(vals) / len(vals))
    if len(stats) < iterations * 0.9:
        return None
    return _ci(stats, level)


# ---------------------------------------------------------------------------
# Records -> analysis
# ---------------------------------------------------------------------------


def build_pairs(records: Iterable[dict]) -> dict[str, dict[str, dict[str, list[Pair]]]]:
    """Group run records into {profile: {page: {metric: [(on, off), ...]}}}.

    Run i of ON pairs with run i of OFF for the same profile and page. A pair
    is kept for a metric only when both runs produced a value for it."""
    by_key: dict[tuple[str, str, int], dict[str, dict]] = {}
    for r in records:
        if r.get("arm") not in ("on", "off"):
            continue
        key = (r["profile"], r["page"], int(r["run"]))
        by_key.setdefault(key, {})[r["arm"]] = r
    out: dict[str, dict[str, dict[str, list[Pair]]]] = {}
    for (profile, page, _run), arms in sorted(by_key.items()):
        if "on" not in arms or "off" not in arms:
            continue
        on_m = arms["on"].get("metrics") or {}
        off_m = arms["off"].get("metrics") or {}
        page_d = out.setdefault(profile, {}).setdefault(page, {m: [] for m in METRICS})
        for m in METRICS:
            a, b = on_m.get(m), off_m.get(m)
            if a is None or b is None:
                continue
            page_d[m].append((float(a), float(b)))
    return out


def network_summary(records: Iterable[dict]) -> dict:
    """Per profile, arm and page: runs with a double fetch (network) or a
    double request (cache hits included), the URLs concerned with their
    highest count in one run, and the unused-preload warnings seen."""
    out: dict = {}
    for r in records:
        prof = out.setdefault(r["profile"], {})
        arm = prof.setdefault(
            r["arm"],
            {
                "runs": 0,
                "runs_with_double_fetch": 0,
                "runs_with_double_request": 0,
                "unused_preload_warnings": 0,
                "pages": {},
            },
        )
        page = arm["pages"].setdefault(
            r["page"],
            {
                "runs": 0,
                "runs_with_double_fetch": 0,
                "runs_with_double_request": 0,
                "double_fetched": {},
                "double_requested": {},
                "unused_preload_warnings": [],
            },
        )
        arm["runs"] += 1
        page["runs"] += 1
        net = r.get("network") or {}
        for key, runs_key in (
            ("double_fetched", "runs_with_double_fetch"),
            ("double_requested", "runs_with_double_request"),
        ):
            dbl = net.get(key) or {}
            if dbl:
                arm[runs_key] += 1
                page[runs_key] += 1
                for url, count in dbl.items():
                    page[key][url] = max(page[key].get(url, 0), count)
        warns = r.get("unused_preload_warnings") or []
        arm["unused_preload_warnings"] += len(warns)
        for w in warns:
            if w not in page["unused_preload_warnings"]:
                page["unused_preload_warnings"].append(w)
    return out


def data_quality(records: Iterable[dict]) -> dict:
    """Per profile: the pages seen, the runs that errored and the runs whose
    throttling looked ineffective (``throttle_suspect``)."""
    out: dict = {}
    for r in records:
        d = out.setdefault(
            r["profile"], {"pages_seen": [], "errors": [], "throttle_suspect": []}
        )
        if r["page"] not in d["pages_seen"]:
            d["pages_seen"].append(r["page"])
        where = {"page": r["page"], "arm": r.get("arm"), "run": r.get("run")}
        if r.get("error"):
            d["errors"].append({**where, "error": r["error"]})
        elif r.get("throttle_suspect"):
            d["throttle_suspect"].append(where)
    return out


def analyze(
    records: list[dict],
    iterations: int = 2000,
    seed: int = 1,
    level: float = 0.95,
    min_pairs: int = 3,
) -> dict:
    """Full analysis: per-page and pooled stats per profile, the network
    summary and the data-quality summary. The returned dict is what the gate
    evaluator reads.

    Every page seen in a profile's records gets a ``pair_counts`` entry (the
    smallest number of valid pairs over the three metrics, 0 when it has
    none); a page under ``min_pairs`` for a metric is listed in
    ``excluded_pages`` and left out of that metric's statistics."""
    rng = random.Random(seed)
    pairs = build_pairs(records)
    quality = data_quality(records)
    profiles: dict = {}
    for profile in sorted(set(pairs) | set(quality)):
        pages = pairs.get(profile, {})
        seen = (quality.get(profile) or {}).get("pages_seen", [])
        prof: dict = {
            "pages": {},
            "pooled": {},
            "excluded_pages": {},
            "pair_counts": {},
        }
        for pg in sorted(set(seen) | set(pages)):
            d = pages.get(pg) or {m: [] for m in METRICS}
            prof["pair_counts"][pg] = min(len(d[m]) for m in METRICS)
            for m in METRICS:
                if len(d[m]) < min_pairs:
                    prof["excluded_pages"].setdefault(pg, {})[m] = len(d[m])
        for m in METRICS:
            usable = {pg: d[m] for pg, d in pages.items() if len(d[m]) >= min_pairs}
            pooled = {"pages": len(usable)}
            for unit in UNITS:
                pooled[unit] = {
                    "estimate": pooled_statistic(usable, unit),
                    "ci": pooled_bootstrap(usable, unit, iterations, rng, level),
                }
            prof["pooled"][m] = pooled
            for pg, pp in sorted(usable.items()):
                entry = prof["pages"].setdefault(pg, {})
                e = {
                    "pairs": len(pp),
                    "median_on": statistics.median(on for on, _ in pp),
                    "median_off": statistics.median(off for _, off in pp),
                }
                for unit in UNITS:
                    e[unit] = {
                        "estimate": pair_statistic(pp, unit),
                        "ci": page_bootstrap(pp, unit, iterations, rng, level),
                    }
                entry[m] = e
        profiles[profile] = prof
    return {
        "bootstrap": {"iterations": iterations, "seed": seed, "level": level},
        "min_pairs": min_pairs,
        "profiles": profiles,
        "network": network_summary(records),
        "data_quality": quality,
    }
