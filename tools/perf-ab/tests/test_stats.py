# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

"""Unit tests for the paired statistics (synthetic data, no browser)."""

import random

import pytest
from perfab import stats


def _pairs(rng, n, base, rel_effect, noise):
    out = []
    for _ in range(n):
        off = base * (1 + rng.gauss(0, noise))
        on = off * (1 + rel_effect) * (1 + rng.gauss(0, noise / 2))
        out.append((on, off))
    return out


def test_percentile_interpolates():
    assert stats.percentile([1, 2, 3, 4], 0.0) == 1
    assert stats.percentile([1, 2, 3, 4], 1.0) == 4
    assert stats.percentile([1, 2, 3, 4], 0.5) == pytest.approx(2.5)
    assert stats.percentile([7], 0.3) == 7
    with pytest.raises(ValueError):
        stats.percentile([], 0.5)


def test_pair_statistic_units():
    pairs = [(90, 100), (95, 100), (110, 100)]
    assert stats.pair_statistic(pairs, "abs") == -5
    assert stats.pair_statistic(pairs, "pct") == pytest.approx(-5.0)
    # Relative change is undefined on a zero baseline (typical CLS).
    assert stats.pair_statistic([(0.1, 0.0), (0.0, 0.0)], "pct") is None
    assert stats.pair_statistic([], "abs") is None
    with pytest.raises(ValueError):
        stats.pair_statistic(pairs, "bogus")


def test_page_bootstrap_detects_known_shift():
    rng = random.Random(7)
    pairs = _pairs(rng, 15, 2000, -0.10, 0.05)
    ci = stats.page_bootstrap(pairs, "pct", 2000, random.Random(1))
    assert ci is not None
    lo, hi = ci
    assert lo < -10 < hi
    assert hi < 0  # excludes 0: a real improvement


def test_page_bootstrap_null_effect_covers_zero():
    rng = random.Random(11)
    pairs = _pairs(rng, 15, 1500, 0.0, 0.05)
    lo, hi = stats.page_bootstrap(pairs, "pct", 2000, random.Random(1))
    assert lo < 0 < hi


def test_page_bootstrap_needs_two_pairs():
    assert stats.page_bootstrap([(1.0, 2.0)], "abs", 100, random.Random(1)) is None


def test_bootstrap_is_deterministic_for_a_seed():
    rng = random.Random(3)
    pages = {f"p{i}": _pairs(rng, 15, 1000 + 100 * i, -0.03, 0.05) for i in range(5)}
    a = stats.pooled_bootstrap(pages, "pct", 500, random.Random(42))
    b = stats.pooled_bootstrap(pages, "pct", 500, random.Random(42))
    assert a == b


def test_pooled_bootstrap_uniform_effect():
    rng = random.Random(5)
    pages = {f"p{i}": _pairs(rng, 15, 800 + 300 * i, -0.05, 0.04) for i in range(8)}
    est = stats.pooled_statistic(pages, "pct")
    lo, hi = stats.pooled_bootstrap(pages, "pct", 2000, random.Random(1))
    assert est == pytest.approx(-5, abs=1.5)
    assert lo < est < hi
    assert hi < 0


def test_pooled_bootstrap_resamples_pages():
    # Big between-page spread (-20%, 0, +20%) with almost no run noise: a
    # runs-only bootstrap would give a tight CI around 0; resampling pages
    # must make it wide and keep 0 inside.
    rng = random.Random(9)
    pages = {
        "neg": _pairs(rng, 15, 1000, -0.20, 0.001),
        "zero": _pairs(rng, 15, 1000, 0.0, 0.001),
        "pos": _pairs(rng, 15, 1000, 0.20, 0.001),
    }
    lo, hi = stats.pooled_bootstrap(pages, "pct", 2000, random.Random(1))
    assert lo < -5 and hi > 5


def test_pooled_statistic_weighs_pages_equally():
    pages = {
        "a": [(90.0, 100.0)] * 3,  # -10%
        "b": [(1100.0, 1000.0)] * 3,  # +10%
    }
    assert stats.pooled_statistic(pages, "pct") == pytest.approx(0.0)
    assert stats.pooled_statistic(pages, "abs") == pytest.approx((-10 + 100) / 2)


def _rec(profile, page, arm, run, lcp=None, fcp=None, cls=None, **kw):
    r = {
        "profile": profile,
        "page": page,
        "arm": arm,
        "run": run,
        "metrics": {"lcp": lcp, "fcp": fcp, "cls": cls},
    }
    r.update(kw)
    return r


def test_build_pairs_pairs_by_run_and_drops_missing():
    recs = [
        _rec("m", "/a", "on", 0, 100, 50, 0.0),
        _rec("m", "/a", "off", 0, 120, 60, 0.1),
        _rec("m", "/a", "on", 1, 110, None, 0.0),
        _rec("m", "/a", "off", 1, 130, 70, 0.0),
        _rec("m", "/a", "on", 2, 1, 1, 0),  # no OFF partner: dropped
        {"profile": "m", "page": "/a", "arm": "off", "run": 3, "metrics": None},
    ]
    p = stats.build_pairs(recs)["m"]["/a"]
    assert p["lcp"] == [(100, 120), (110, 130)]
    assert p["fcp"] == [(50, 60)]
    assert p["cls"] == [(0.0, 0.1), (0.0, 0.0)]


def test_network_summary():
    recs = [
        _rec(
            "m",
            "/a",
            "on",
            0,
            network={"double_fetched": {"/f.woff2": 2}},
            unused_preload_warnings=["w1"],
        ),
        _rec(
            "m",
            "/a",
            "on",
            1,
            network={"double_fetched": {"/f.woff2": 3}},
            unused_preload_warnings=["w1"],
        ),
        _rec("m", "/a", "off", 0, network={"double_fetched": {}}),
    ]
    n = stats.network_summary(recs)["m"]
    assert n["on"]["runs"] == 2
    assert n["on"]["runs_with_double_fetch"] == 2
    assert n["on"]["unused_preload_warnings"] == 2
    assert n["on"]["pages"]["/a"]["double_fetched"] == {"/f.woff2": 3}
    assert n["on"]["pages"]["/a"]["unused_preload_warnings"] == ["w1"]
    assert n["off"]["runs_with_double_fetch"] == 0


def test_analyze_shape_and_min_pairs():
    rng = random.Random(2)
    recs = []
    for run in range(10):
        for page in ("/a", "/b"):
            off = 1000 * (1 + rng.gauss(0, 0.03))
            recs.append(_rec("mobile", page, "off", run, off, off / 2, 0.0))
            recs.append(_rec("mobile", page, "on", run, off * 0.9, off / 2 * 0.9, 0.0))
    # A page with only two valid pairs is excluded from the stats.
    for run in range(2):
        recs.append(_rec("mobile", "/c", "off", run, 900, 400, 0))
        recs.append(_rec("mobile", "/c", "on", run, 800, 300, 0))
    a = stats.analyze(recs, iterations=500, seed=1, min_pairs=3)
    prof = a["profiles"]["mobile"]
    assert set(prof["pages"]) == {"/a", "/b"}
    assert prof["excluded_pages"]["/c"] == {"lcp": 2, "fcp": 2, "cls": 2}
    lcp = prof["pooled"]["lcp"]
    assert lcp["pages"] == 2
    assert lcp["pct"]["estimate"] == pytest.approx(-10, abs=0.5)
    assert lcp["pct"]["ci"][1] < 0
    # CLS baseline 0 -> no relative change, absolute change is exactly 0.
    assert prof["pooled"]["cls"]["pct"]["estimate"] is None
    assert prof["pooled"]["cls"]["abs"]["estimate"] == 0
    assert prof["pages"]["/a"]["lcp"]["pairs"] == 10
    assert a["network"]["mobile"]["on"]["runs"] == 22  # 2 pages x 10 + 2


def test_analyze_counts_pairs_errors_and_suspect_runs():
    recs = [
        _rec("m", "/a", "on", 0, 100, 50, 0.0),
        _rec("m", "/a", "off", 0, 120, 60, 0.0, throttle_suspect=True),
        # /b only ever errored: no pairs, but it must still be reported.
        {
            "profile": "m",
            "page": "/b",
            "arm": "on",
            "run": 0,
            "metrics": None,
            "error": "TimeoutError: page load",
        },
        {
            "profile": "m",
            "page": "/b",
            "arm": "off",
            "run": 0,
            "metrics": None,
            "error": "TimeoutError: page load",
        },
    ]
    a = stats.analyze(recs, iterations=50, min_pairs=1)
    prof = a["profiles"]["m"]
    assert prof["pair_counts"] == {"/a": 1, "/b": 0}
    assert prof["excluded_pages"] == {"/b": {"lcp": 0, "fcp": 0, "cls": 0}}
    q = a["data_quality"]["m"]
    assert q["pages_seen"] == ["/a", "/b"]
    assert [e["page"] for e in q["errors"]] == ["/b", "/b"]
    assert q["throttle_suspect"] == [{"page": "/a", "arm": "off", "run": 0}]
